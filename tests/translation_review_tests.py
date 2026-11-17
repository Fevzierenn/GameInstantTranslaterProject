"""Synthetic-only local review contracts; no real media or recognition calls."""

import copy
import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock
import contextlib
import io

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("translation_review", ROOT / "tools/translation_review.py")
review = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(review)


def fixture():
    return {"schema_version": 1, "status": "complete", "media": {"sha256": "a" * 64},
            "samples": [{"id": f"sample_{i}", "frame_file": f"sample_{i}.ppm",
                         "roi": {"x": 0, "y": 0, "width": 2, "height": 1},
                         "frame_sha256": hashlib.sha256(b"P6\n2 1\n255\n" + b"\x10\x20\x30" * 2).hexdigest(),
                         "ocr": {"raw_text": text, "status": "ok", "profile": "synthetic"}}
                        for i, text in enumerate(["Wait here.", "Do not move.", "Bring 2 maps."])]}


class ReviewTests(unittest.TestCase):
    def test_deepl_key_setup_is_separate_bounded_and_silent(self):
        spec = importlib.util.spec_from_file_location("deepl_key_setup", ROOT / "tools/setup-deepl-api.py")
        setup = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(setup)
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as temporary:
            private = Path(temporary)
            keyfile = private / "credentials" / "deepl-api-key.local.txt"
            config = private / "deepl.json"
            config.write_text(json.dumps({"provider_kind": "deepl", "model_type": "quality_optimized"}))
            with mock.patch.object(setup, "PRIVATE", private), mock.patch.object(setup, "KEY", keyfile):
                for key, confirmation in (("SyntheticTrialKey12345", False), ("short", True),
                                          ("x" * 257, True), ("contains whitespace here", True)):
                    with self.assertRaises(ValueError):
                        setup.save_key(config, key, confirmation)
                with self.assertRaises(ValueError):
                    setup.save_key(ROOT / "tracked.json", "SyntheticTrialKey12345", True)
                output = io.StringIO()
                original_read = Path.read_text
                def no_credential_read(path, *args, **kwargs):
                    self.assertNotEqual(path, keyfile)
                    return original_read(path, *args, **kwargs)
                with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output), mock.patch.object(Path, "read_text", no_credential_read):
                    setup.save_key(config, "SyntheticTrialKey12345", True)
                    with self.assertRaises(FileExistsError):
                        setup.save_key(config, "SyntheticReplacement12345", True)
                    setup.save_key(config, "SyntheticReplacement12345", True, replace=True)
                self.assertEqual(output.getvalue(), "")
                saved = json.loads(config.read_text())
                self.assertTrue(saved["developer_trial_confirmed"])
                self.assertEqual(saved["model_type"], "quality_optimized")
                self.assertNotIn("Synthetic", config.read_text())
                self.assertEqual(keyfile.read_text().strip(), "SyntheticReplacement12345")

    def test_safe_provider_failure_messages_and_recovered_request(self):
        class Provider:
            provider_kind = "gemini"
            context_capable = True
        provider = Provider()
        for code, phrase in (("quota_exhausted", "kotası"), ("auth_failed", "erişimi"),
                             ("safety_blocked", "güvenlik filtresi"),
                             ("provider_unavailable", "yanıt veremiyor"),
                             ("network_error", "Ağ bağlantısı"),
                             ("request_timeout", "zamanında")):
            label = review.provider_failure_status(provider, {"status": code, "diagnostic": "private"})
            self.assertIn("Gemini API", label)
            self.assertIn(phrase, label)
            self.assertIn("sonraki kaynağı onaylayabilirsiniz", label)
            self.assertNotIn("private", label)
        self.assertNotIn("private_unknown", review.provider_failure_status(provider, {"status": "private_unknown"}))
        self.assertIn("ikinci denemede", review.provider_label(provider,
            {"context_used": False, "attempt_count": 2, "elapsed_ms": 1200}))
        provider.provider_kind = "deepl"
        for code in ("quota_exhausted", "auth_failed", "provider_unavailable", "request_timeout", "rate_limited"):
            self.assertIn("DeepL API", review.provider_failure_status(provider, {"status": code}))
        label = review.provider_label(provider, {"context_used": False, "elapsed_ms": 810,
                                                "model_type_used": "quality_optimized"})
        self.assertIn("810 ms", label)
        self.assertIn("quality_optimized", label)
        self.assertNotIn("private_model", review.provider_label(provider,
            {"context_used": False, "model_type_used": "private_model"}))

    def test_context_provider_exact_sent_history_and_kind_gate(self):
        class Fake:
            fingerprint = "f" * 64
            provider_kind = "gemini"
            context_capable = True
            def prepare_request(inner, request):
                request = copy.deepcopy(request)
                sent = [row["source_text"] for row in request["context"]]
                request.update(sent_context=sent, sent_context_sha256=review.digest(sent),
                               sent_context_count=len(sent))
                request["request_fingerprint"] = review.digest({key: request[key] for key in
                    ("binding", "provider_fingerprint", "sent_context_sha256", "sent_context_count")})
                return request
            def start(inner, request):
                inner.request = request
                return True
            def poll(inner):
                return inner.result
        self.state.confirm()
        self.state.navigate(1)
        fake = Fake()
        controller = review.ModelController(self.state, fake)
        for changed in (None, "provider_kind", "sent_context_sha256", "sent_context_count", "request_fingerprint", "context_used"):
            self.assertTrue(controller.start())
            fake.result = {key: fake.request[key] for key in ("binding", "provider_fingerprint", "sent_context_sha256", "sent_context_count", "request_fingerprint")}
            fake.result.update(status="ok", translation_text="Kıpırdama.", context_used=True, provider_kind="gemini", elapsed_ms=321)
            if changed:
                fake.result[changed] = "wrong"
            completion = controller.poll()
            self.assertEqual(self.state.turkish, "" if changed else "Kıpırdama.")
            if not changed:
                self.assertIn("Gemini API", review.provider_label(fake, completion))
                self.assertIn("(1)", review.provider_label(fake, completion))
                self.assertIn("321 ms", review.provider_label(fake, completion))
            else:
                self.assertIsNone(completion)
        fake.provider_kind = "ollama"
        self.assertIn("Yerel Qwen", review.provider_label(fake))

    def test_key_setup_bounds_confirmation_exclusive_and_no_output(self):
        spec = importlib.util.spec_from_file_location("key_setup", ROOT / "tools/setup-translation-api.py")
        setup = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(setup)
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as temporary:
            private = Path(temporary)
            keyfile = private / "credentials" / "gemini-api-key.local.txt"
            config = private / "gemini.json"
            config.write_text(json.dumps({"provider_kind": "gemini", "unchanged": "retained"}))
            secret = "SyntheticOnlyCredential12345"
            with mock.patch.object(setup, "PRIVATE", private), mock.patch.object(setup, "KEY", keyfile):
                with self.assertRaises(ValueError):
                    setup.save_key(config, secret, False)
                with self.assertRaises(ValueError):
                    setup.save_key(ROOT / "tracked.json", secret, True)
                output = io.StringIO()
                with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
                    setup.save_key(config, secret, True)
                self.assertEqual(output.getvalue(), "")
                self.assertEqual(keyfile.read_text().strip(), secret)
                saved = json.loads(config.read_text())
                self.assertTrue(saved["free_project_confirmed"])
                self.assertEqual(saved["unchanged"], "retained")
                self.assertNotIn(secret, config.read_text())
                with self.assertRaises(FileExistsError):
                    setup.save_key(config, "ReplacementSynthetic12345", True)
                setup.save_key(config, "ReplacementSynthetic12345", True, replace=True)
                self.assertEqual(keyfile.read_text().strip(), "ReplacementSynthetic12345")

    def setUp(self):
        self.manifest = fixture()
        self.state = review.ReviewSession(self.manifest)
        self.temp = tempfile.TemporaryDirectory()
        self.directory = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def write(self, value, name="test.json"):
        path = self.directory / name
        path.write_text(json.dumps(value), encoding="utf-8")
        return path

    def prepared(self, request):
        self.state.translations[request["binding"]] = {"translation_text": "Burada bekle.", "provenance": "Synthetic author"}

    def test_provisional_is_not_confirmed(self):
        self.assertIsNone(self.state.confirmed_request)
        with self.assertRaises(review.ReviewError):
            self.state.translate()

    def test_model_identity_cancellation_and_late_completion(self):
        class FakeSupervisor:
            fingerprint = "f" * 64
            result = None
            def start(inner, request):
                inner.request = copy.deepcopy(request)
                return True
            def poll(inner):
                result, inner.result = inner.result, None
                return result
            def cancel(inner):
                inner.cancelled = True
        fake = FakeSupervisor()
        controller = review.ModelController(self.state, fake)
        self.assertTrue(controller.start())
        self.assertFalse(controller.start())
        original = copy.deepcopy(fake.request)
        self.assertEqual(original["source_provenance"]["confirmation"], "explicit_user")
        self.state.edit("Arbitrary source absent from prepared examples.")
        controller.cancel()
        fake.result = dict(binding=original["binding"], provider_fingerprint=fake.fingerprint,
                           status="ok", translation_text="Stale", context_used=False)
        self.assertIsNone(controller.poll())
        self.assertEqual(self.state.turkish, "")
        self.assertTrue(fake.cancelled)
        self.assertTrue(controller.start())
        fake.result = dict(binding=fake.request["binding"], provider_fingerprint=fake.fingerprint,
                           status="ok", translation_text="Yeni kaynak.", context_used=False)
        self.assertEqual(controller.poll()["status"], "ok")
        self.assertEqual(self.state.turkish, "Yeni kaynak.")
        controller.start()
        fake.result = dict(binding=fake.request["binding"], provider_fingerprint=fake.fingerprint,
                           status="timeout", context_used=False)
        controller.poll()
        self.assertEqual(self.state.turkish, "")

    def test_model_navigation_scene_and_provider_changes_reject_success(self):
        class FakeSupervisor:
            fingerprint = "f" * 64
            def start(inner, request):
                inner.request = request
                return True
            def poll(inner):
                return dict(binding=inner.request["binding"], provider_fingerprint="f" * 64,
                            status="ok", translation_text="Stale", context_used=False)
            def cancel(inner):
                pass
        for mutation in (lambda state, fake: state.navigate(1),
                         lambda state, fake: state.reset_scene(),
                         lambda state, fake: setattr(fake, "fingerprint", "e" * 64)):
            state = review.ReviewSession(fixture())
            fake = FakeSupervisor()
            controller = review.ModelController(state, fake)
            controller.start()
            mutation(state, fake)
            self.assertIsNone(controller.poll())
            self.assertEqual(state.turkish, "")

    def test_growing_session_bounds_stable_selection_and_provisional_arrivals(self):
        document = fixture()
        document["sampling"] = {"mode": "continuous"}
        document["samples"] = document["samples"][:1]
        state = review.ReviewSession(document)
        state.received = {s["id"]: copy.deepcopy(s) for s in document["samples"]}
        state.edit("My selected edit")
        request = state.confirm()
        for index in range(1, 30):
            row = copy.deepcopy(document["samples"][0])
            row["id"] = f"growing_{index}"
            row["ocr"]["raw_text"] = "" if index % 2 else "Unconfirmed"
            row["ocr"]["status"] = "timeout" if index % 2 else "success"
            document["samples"].append(row)
            state.ingest(document)
            self.assertLessEqual(len(state.sources) - 1, 12)
            self.assertEqual(state.sample["id"], "sample_0")
            self.assertEqual(state.source, "My selected edit")
            self.assertEqual(state.confirmed_request, request)
        self.assertEqual(state.evicted, 17)
        self.assertEqual(len(state.received), 30)
        state.navigate(1)
        self.assertIsNone(state.confirmed_request)
        document["samples"][0]["ocr"]["raw_text"] = "Changed history"
        with self.assertRaises(review.ReviewError):
            state.ingest(document)

    def test_exact_confirmed_lookup_and_turkish(self):
        request = self.state.confirm()
        self.prepared(request)
        self.assertEqual(self.state.translate()["translation_text"], "Burada bekle.")

    def test_edit_clears_result_and_requires_reconfirmation(self):
        request = self.state.confirm()
        self.prepared(request)
        self.state.translate()
        self.state.edit("Wait here!")
        self.assertEqual(self.state.turkish, "")
        self.assertIsNone(self.state.confirmed_request)
        self.state.confirm()
        self.assertIsNone(self.state.translate())

    def test_invalid_edit_invalidates(self):
        self.state.confirm()
        with self.assertRaises(review.ReviewError):
            self.state.edit("x" * 8193)
        self.assertIsNone(self.state.confirmed_request)

    def test_return_to_exact_text_needs_confirmation(self):
        self.prepared(self.state.confirm())
        self.state.edit("Different")
        self.state.edit("Wait here.")
        with self.assertRaises(review.ReviewError):
            self.state.translate()
        self.state.confirm()
        self.assertIsNotNone(self.state.translate())

    def test_navigation_clears_and_context_is_chronological(self):
        self.prepared(self.state.confirm())
        self.state.translate()
        self.state.navigate(1)
        self.assertEqual(self.state.turkish, "")
        request = self.state.confirm()
        self.assertEqual(request["context"][0]["source_text"], "Wait here.")
        self.state.navigate(0)
        self.assertEqual(self.state.history, [])

    def test_context_change_invalidates_prepared_match(self):
        self.state.confirm()
        self.state.navigate(1)
        first = self.state.confirm()
        self.prepared(first)
        self.state.navigate(0)
        self.state.edit("Stay here.")
        self.state.confirm()
        self.state.navigate(1)
        second = self.state.confirm()
        self.assertNotEqual(first["binding"], second["binding"])
        self.assertIsNone(self.state.translate())

    def test_reset_invalidates_same_source_and_history(self):
        original = self.state.confirm()
        self.prepared(original)
        self.state.reset_scene()
        self.assertEqual(self.state.history, [])
        self.assertIsNone(self.state.confirmed_request)
        self.assertNotEqual(original["binding"], self.state.confirm()["binding"])
        self.assertIsNone(self.state.translate())

    def test_bound_context(self):
        manifest = fixture()
        manifest["samples"] *= 4
        state = review.ReviewSession(manifest)
        for i in range(12):
            state.navigate(i)
            state.edit("a" * 8000)
            request = state.confirm()
            self.assertLessEqual(len(request["context"]), 8)
            self.assertLessEqual(len(json.dumps(request["context"], ensure_ascii=False).encode()), review.MAX_CONTEXT)
            self.assertEqual(request, state.confirm())

    def test_source_image_media_and_provenance_all_bind(self):
        original = self.state.confirm()["binding"]
        for change in ["frame", "media", "profile"]:
            manifest = fixture()
            if change == "frame":
                manifest["samples"][0]["frame_sha256"] = "b" * 64
            elif change == "media":
                manifest["media"]["sha256"] = "b" * 64
            else:
                manifest["samples"][0]["ocr"]["profile"] = "different"
            self.assertNotEqual(original, review.ReviewSession(manifest).confirm()["binding"])

    def test_only_outer_ascii_whitespace_normalized(self):
        self.assertEqual(review.normalized(" \r\nHello  there.\r\n "), "Hello  there.")
        self.assertEqual(review.normalized("\u00a0Hello\u00a0"), "\u00a0Hello\u00a0")
        for text in ["a\x00b", "a\x7fb", "\ud800"]:
            with self.assertRaises(review.ReviewError):
                review.normalized(text)

    def test_empty_source_cannot_confirm(self):
        self.state.edit(" \r\n")
        with self.assertRaises(review.ReviewError):
            self.state.confirm()

    def test_duplicate_keys_nonfinite_and_malformed_json(self):
        for text in ['{"a":1,"a":2}', '{"a":NaN}', '{']:
            path = self.directory / "bad.json"
            path.write_text(text)
            with self.assertRaises(review.ReviewError):
                review.read_json(path)

    def test_bounded_bytes(self):
        path = self.directory / "big"
        path.write_bytes(b"a" * 33)
        with self.assertRaises(review.ReviewError):
            review.bounded_bytes(path, 32)

    def test_oversize_json(self):
        path = self.directory / "big.json"
        path.write_bytes(b" " * (review.MAX_JSON + 1))
        with self.assertRaises(review.ReviewError):
            review.read_json(path)

    def test_manifest_real_hash_and_ppm(self):
        for sample in self.manifest["samples"]:
            (self.directory / sample["frame_file"]).write_bytes(b"P6\n2 1\n255\n" + b"\x10\x20\x30" * 2)
        path = self.write(self.manifest)
        self.assertEqual(review.load_manifest(path), self.manifest)
        (self.directory / "sample_0.ppm").write_bytes(b"changed")
        with self.assertRaises(review.ReviewError):
            review.load_manifest(path)

    def test_manifest_rejects_partial_duplicate_escape_and_count(self):
        for mutate in [lambda d: d.update(status="partial"),
                       lambda d: d["samples"][1].update(id="sample_0"),
                       lambda d: d["samples"][0].update(frame_file="../outside.ppm"),
                       lambda d: d.update(samples=d["samples"] * 5)]:
            manifest = fixture()
            mutate(manifest)
            with self.assertRaises((review.ReviewError, OSError)):
                review.load_manifest(self.write(manifest))

    def test_ppm_bounds_and_raster(self):
        for data in [b"P3\n1 1\n255\n\x00\x00\x00", b"P6\n99999 1\n255\n", b"P6\n1 1\n255\n\x00", b"P6\n1 1\n65535\n"]:
            with self.assertRaises(review.ReviewError):
                review.ppm_dimensions(data)
        self.assertEqual(review.ppm_dimensions(b"P6\n# generated\n1 1\n255\n\x20\x20\x20"), (1, 1))

    def test_roi_rejects_missing_bool_and_escape(self):
        for roi in [None, {}, {"x": False, "y": 0, "width": 1, "height": 1},
                    {"x": -1, "y": 0, "width": 1, "height": 1},
                    {"x": 0, "y": 0, "width": 3, "height": 1}]:
            with self.assertRaises(review.ReviewError):
                review.validate_roi(roi, (2, 1))

    def bundle(self):
        request = self.state.confirm()
        return {"schema_version": 1, "manifest_sha256": review.digest(self.manifest),
                "translations": [{"binding": request["binding"], "translation_text": "Burada bekle.", "provenance": "Synthetic author"}]}

    def test_bundle_import_exact_and_cross_session_reject(self):
        bundle = self.bundle()
        self.state.import_translations(self.write(bundle))
        self.assertIsNotNone(self.state.translate())
        bundle["manifest_sha256"] = "b" * 64
        with self.assertRaises(review.ReviewError):
            self.state.import_translations(self.write(bundle))

    def test_bad_import_is_atomic_and_clears_no_valid_state(self):
        bundle = self.bundle()
        self.state.import_translations(self.write(bundle))
        existing = copy.deepcopy(self.state.translations)
        bundle["translations"][0]["translation_text"] = "\ud800"
        with self.assertRaises(review.ReviewError):
            self.state.import_translations(self.write(bundle))
        self.assertEqual(self.state.translations, existing)

    def test_correction_seed_is_distinct_unconfirmed(self):
        sample = self.manifest["samples"][0]
        bundle = self.bundle()
        bundle["corrections"] = [{"sample_id": sample["id"], "frame_sha256": sample["frame_sha256"],
            "raw_ocr_sha256": hashlib.sha256(sample["ocr"]["raw_text"].encode()).hexdigest(),
            "source_text": "Wait right here.", "provenance": "Synthetic image review"}]
        path = self.write(bundle)
        corrections = review.load_corrections(path, self.manifest)
        state = review.ReviewSession(self.manifest, corrections=corrections)
        self.assertEqual(state.source, "Wait right here.")
        self.assertEqual(state.sample["ocr"]["raw_text"], "Wait here.")
        self.assertIsNone(state.confirmed_request)
        request = state.confirm()
        self.assertFalse(request["source_provenance"]["user_edited"])
        self.assertEqual(request["source_provenance"]["assistant_correction_provenance"], "Synthetic image review")
        bundle["corrections"][0]["frame_sha256"] = "b" * 64
        with self.assertRaises(review.ReviewError):
            review.load_corrections(self.write(bundle), self.manifest)

    def test_request_export_rejects_tracked_or_existing_paths(self):
        self.state.confirm()
        with self.assertRaises(review.ReviewError):
            self.state.export_request(ROOT / "private.request.json")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=build) as directory:
            state = review.ReviewSession(self.manifest, session_directory=directory)
            with self.assertRaises(review.ReviewError):
                state.export_request(Path(directory) / "sample.request.json")
            request = state.confirm()
            path = Path(directory) / "sample.request.json"
            state.export_request(path)
            self.assertEqual(review.read_json(path), request)
            with self.assertRaises(FileExistsError):
                state.export_request(path)
            with self.assertRaises(review.ReviewError):
                state.export_request(Path(directory) / "manifest.json")


if __name__ == "__main__":
    unittest.main()
