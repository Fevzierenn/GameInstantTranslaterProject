"""Contracts and real Windows process containment; never load translation models."""
import copy
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
import threading
import time
import types
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import local_translation_worker as worker
import local_translation_provider as provider


def request(fp="a" * 64):
    value = {"schema_version": 1, "source_language": "en", "target_language": "tr",
             "source_text": "Keep the two keys.", "source_provenance": {"confirmation": "explicit_user"},
             "manifest_sha256": "b" * 64, "media_sha256": "c" * 64, "frame_sha256": "d" * 64,
             "sample_id": "sample-1", "scene_id": 1, "request_id": "123456781234123412341234567890ab", "generation": 1,
             "source_revision": 1, "session_id": "fixture-session",
             "provider_fingerprint": fp, "context": [], "context_sha256": worker.digest([])}
    value["binding"] = worker.digest(value)
    return value


def config(root):
    files = {"metadata.json": b'{"from_code":"en","to_code":"tr"}', "sentencepiece.model": b"fake",
             "model/model.bin": b"fake-model", "model/shared_vocabulary.txt": b"fake-vocab"}
    for name, data in files.items():
        target = root / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    return {"schema_version": 1, "model_identity": "fake", "model_directory": str(root),
            "python_executable": sys.executable,
            "files": {name: hashlib.sha256(data).hexdigest() for name, data in files.items()}}


class Contracts(unittest.TestCase):
    def test_binding_rejects_all_identity_changes(self):
        original = request()
        self.assertEqual(worker.validate_request(original), original["source_text"])
        for key in original:
            changed = copy.deepcopy(original)
            changed[key] = None
            with self.subTest(key=key), self.assertRaises((ValueError, TypeError, AttributeError)):
                worker.validate_request(changed)

    def test_source_and_fingerprint(self):
        with tempfile.TemporaryDirectory() as tmp:
            cfg = config(Path(tmp))
            first = worker.fingerprint(cfg)
            cfg["files"]["sentencepiece.model"] = "0" * 64
            self.assertNotEqual(worker.fingerprint(cfg), first)
            for source in ("", " ", "a" * 8193, " padded ", "bad\x00text", "bad\rtext"):
                value = request(); value["source_text"] = source
                value["binding"] = worker.digest({k: v for k, v in value.items() if k != "binding"})
                with self.subTest(source_len=len(source)), self.assertRaises(ValueError):
                    worker.validate_request(value)

    def test_fake_inference_exact_decoding_and_bounds(self):
        with tempfile.TemporaryDirectory() as tmp:
            cfg = config(Path(tmp)); value = request(worker.fingerprint(cfg))
            captured = {}
            token_count, output_count = [10], [10]
            class Tokenizer:
                def __init__(self, **kwargs): pass
                def encode(self, source, **kwargs): return ["x"] * token_count[0]
                def decode(self, tokens): return "Ä°ki anahtarÄ± sakla."
            class Translator:
                def __init__(self, path, **kwargs): captured["translator"] = kwargs
                def translate_batch(self, inputs, **kwargs):
                    captured["decode"] = kwargs
                    return [types.SimpleNamespace(hypotheses=[["x"] * output_count[0]])]
            modules = {"ctranslate2": types.SimpleNamespace(__version__="4.9.0", Translator=Translator),
                       "sentencepiece": types.SimpleNamespace(__version__="0.2.3", SentencePieceProcessor=Tokenizer)}
            with patch.dict(sys.modules, modules), patch("importlib.metadata.version", side_effect=lambda n: worker.VERSIONS[n]):
                self.assertEqual(worker.infer(cfg, value)["status"], "ok")
                self.assertEqual(captured["decode"], worker.DECODING)
                self.assertEqual(captured["translator"]["intra_threads"], 2)
                self.assertEqual(captured["translator"]["inter_threads"], 1)
                token_count[0] = 257
                self.assertEqual(worker.infer(cfg, value)["status"], "input_too_long")
                token_count[0] = 10; output_count[0] = 512
                self.assertEqual(worker.infer(cfg, value)["status"], "output_truncated")

    def test_async_freeze_one_active_and_cancel(self):
        with tempfile.TemporaryDirectory() as tmp:
            cfg = config(Path(tmp)); path = Path(tmp) / "config.json"
            path.write_text(json.dumps(cfg), encoding="utf-8")
            instance = provider.ProviderSupervisor(path)
            entered, release = threading.Event(), threading.Event()
            value = request(instance.fingerprint)
            def fake(command, raw, cancel):
                self.assertEqual(json.loads(raw)["source_text"], "Keep the two keys.")
                entered.set(); release.wait(2)
                return {"status": "cancelled", "latency_ms": 1, "assigned_before_resume": True, "cleanup_verified": True}
            with patch.object(provider, "run_contained", side_effect=fake):
                self.assertTrue(instance.start(value)); self.assertTrue(entered.wait(2))
                value["source_text"] = "changed"
                self.assertFalse(instance.start(value))
                instance.cancel(); release.set(); instance._thread.join(3)
                self.assertEqual(instance.poll()["status"], "cancelled")
                instance.close(); self.assertFalse(instance.start(request(instance.fingerprint)))

    def test_mismatched_response_fails_closed(self):
        with tempfile.TemporaryDirectory() as tmp:
            cfg = config(Path(tmp)); path = Path(tmp) / "config.json"; path.write_text(json.dumps(cfg), encoding="utf-8")
            instance = provider.ProviderSupervisor(path)
            response = {"binding": "wrong", "translation_text": "private"}
            result = {"status": "ok", "payload": json.dumps(response).encode(), "latency_ms": 1,
                      "assigned_before_resume": True, "cleanup_verified": True}
            with patch.object(provider, "run_contained", return_value=result):
                instance.start(request(instance.fingerprint)); instance._thread.join(3)
                completion = instance.poll()
                self.assertEqual(completion["status"], "backend_error")
                self.assertNotIn("translation_text", completion)


@unittest.skipUnless(os.name == "nt", "Windows Job fixtures")
class Containment(unittest.TestCase):
    def run_code(self, code, **kwargs):
        result = provider.run_contained([sys.executable, "-I", "-c", code], **kwargs)
        self.assertTrue(result["assigned_before_resume"])
        self.assertTrue(result["cleanup_verified"])
        return result

    def test_success_and_stdin(self):
        result = self.run_code("import sys; sys.stdout.buffer.write(sys.stdin.buffer.read())", payload=b"fixture")
        self.assertEqual(result["status"], "ok"); self.assertEqual(result["payload"], b"fixture")

    def test_both_pipes_drained(self):
        result = self.run_code("import sys; sys.stderr.buffer.write(b'e'*60000); sys.stderr.flush(); sys.stdout.buffer.write(b'o'*60000)")
        self.assertEqual(result["status"], "ok"); self.assertEqual(len(result["payload"]), 60000)
        self.assertEqual(result["stderr_bytes"], 60000)

    def test_stdout_and_stderr_overflow(self):
        for stream in ("stdout", "stderr"):
            with self.subTest(stream=stream):
                result = self.run_code("import sys,time; sys." + stream + ".buffer.write(b'x'*1000000); time.sleep(10)")
                self.assertEqual(result["status"], "output_overflow"); self.assertFalse(result["payload"])

    def test_deadline(self):
        result = self.run_code("import time; time.sleep(30)", timeout=.2)
        self.assertEqual(result["status"], "timeout"); self.assertLess(result["latency_ms"], 5000)

    def test_cancel_and_descendant_cleanup(self):
        cancel = threading.Event()
        timer = threading.Timer(.4, cancel.set); timer.start()
        try:
            result = self.run_code("import subprocess,sys,time; subprocess.Popen([sys.executable,'-I','-c','import time;time.sleep(30)']); time.sleep(30)", cancel=cancel)
            self.assertEqual(result["status"], "cancelled"); self.assertLess(result["latency_ms"], 5000)
            self.assertGreaterEqual(result["total_job_processes"], 2)
        finally:
            timer.cancel()

    def test_precancel_before_resume(self):
        cancel = threading.Event(); cancel.set()
        result = self.run_code("raise RuntimeError('must not run')", cancel=cancel)
        self.assertEqual(result["status"], "cancelled"); self.assertEqual(result["stdout_bytes"], 0)


if __name__ == "__main__":
    unittest.main()
