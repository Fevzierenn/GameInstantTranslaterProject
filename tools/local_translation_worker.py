"""Isolated, one-request English-to-Turkish CTranslate2 worker.

Only JSON data and pinned model files are consumed. Nothing from the downloaded
model package is imported as executable Python code. Stdout is protocol only.
"""

import hashlib
import json
import os
from pathlib import Path
import re
import sys
import time


def digest(value):
    return hashlib.sha256(json.dumps(value, ensure_ascii=False, sort_keys=True,
                                    separators=(",", ":"), allow_nan=False).encode("utf-8")).hexdigest()


def pairs(items):
    result = {}
    for key, value in items:
        if key in result:
            raise ValueError("duplicate_key")
        result[key] = value
    return result


def load_config(path):
    path = Path(path)
    if not path.is_absolute():
        raise ValueError("absolute_config_required")
    with path.open("rb") as stream:
        raw = stream.read(65537)
    if len(raw) > 65536:
        raise ValueError("config_too_large")
    config = json.loads(raw, object_pairs_hook=pairs)
    if set(config) != {"schema_version", "python_executable", "model_directory", "model_identity", "files"} or config["schema_version"] != 1:
        raise ValueError("config_schema")
    root = Path(config["model_directory"])
    python = Path(config["python_executable"])
    if not root.is_absolute() or not python.is_absolute() or not python.is_file() or not root.is_dir():
        raise ValueError("config_paths")
    if not isinstance(config["model_identity"], str) or not re.fullmatch(r"[A-Za-z0-9_.-]{1,80}", config["model_identity"]):
        raise ValueError("model_identity")
    files = config["files"]
    if not isinstance(files, dict) or not 4 <= len(files) <= 16:
        raise ValueError("model_files")
    for name, sha in files.items():
        relative = Path(name)
        if relative.is_absolute() or ".." in relative.parts or not re.fullmatch(r"[A-Za-z0-9_./-]{1,128}", name) or not re.fullmatch(r"[0-9a-f]{64}", sha):
            raise ValueError("model_file_binding")
        target = (root / relative).resolve()
        if not target.is_relative_to(root.resolve()) or not target.is_file():
            raise ValueError("model_file_path")
    return config


def verify_files(config):
    root = Path(config["model_directory"])
    for name, expected in config["files"].items():
        hasher = hashlib.sha256()
        with (root / name).open("rb") as stream:
            while chunk := stream.read(1024 * 1024):
                hasher.update(chunk)
        if hasher.hexdigest() != expected:
            raise ValueError("model_hash_changed")


def validate_request(request):
    if not isinstance(request, dict) or request.get("schema_version") != 1 or request.get("source_language") != "en" or request.get("target_language") != "tr":
        raise ValueError("request_schema")
    source = request.get("source_text")
    if not isinstance(source, str) or not source.strip() or len(source.encode("utf-8")) > 8192 or any(ord(c) < 32 and c not in "\n\t" or ord(c) == 127 for c in source):
        raise ValueError("source_bound")
    if request.get("source_provenance", {}).get("confirmation") != "explicit_user":
        raise ValueError("confirmation_required")
    unbound = {key: value for key, value in request.items() if key != "binding"}
    if request.get("binding") != digest(unbound) or request.get("context_sha256") != digest(request.get("context")):
        raise ValueError("request_binding")
    return source


def infer(config, request):
    source = validate_request(request)
    verify_files(config)
    # Set limits before native libraries are imported. CT2 has its own explicit
    # thread count as well; no subprocess or sentence segmentation dependency.
    for key in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS", "NUMEXPR_NUM_THREADS"):
        os.environ[key] = "2"
    import ctranslate2
    import sentencepiece
    if ctranslate2.__version__ != "4.9.0" or sentencepiece.__version__ != "0.2.3":
        raise ValueError("dependency_version")
    root = Path(config["model_directory"])
    tokenizer_path = "sentencepiece.model"
    if tokenizer_path not in config["files"]:
        raise ValueError("tokenizer_binding")
    required = {"model/config.json", "model/model.bin", "model/shared_vocabulary.json"}
    if not required.issubset(config["files"]):
        raise ValueError("model_binding")
    tokenizer = sentencepiece.SentencePieceProcessor(model_file=str(root / tokenizer_path))
    tokens = tokenizer.encode(source, out_type=str)
    if not 1 <= len(tokens) <= 256:
        return {"status": "input_too_long"}
    translator = ctranslate2.Translator(str(root / "model"), device="cpu", compute_type="int8",
                                       inter_threads=1, intra_threads=2)
    result = translator.translate_batch([tokens], beam_size=2, max_input_length=0,
                                        max_decoding_length=512)[0]
    hypothesis = result.hypotheses[0]
    if len(hypothesis) >= 512:
        return {"status": "output_truncated"}
    translation = tokenizer.decode(hypothesis).strip()
    if not translation or len(translation.encode("utf-8")) > 16384 or any(ord(c) < 32 and c not in "\n\t" or ord(c) == 127 for c in translation):
        return {"status": "invalid_output"}
    return {"status": "ok", "translation_text": translation}


def main():
    started = time.monotonic()
    response = {"status": "backend_error"}
    try:
        config = load_config(sys.argv[1])
        if Path(sys.executable).resolve() != Path(config["python_executable"]).resolve():
            raise ValueError("interpreter_binding")
        raw = sys.stdin.buffer.read(32769)
        if len(raw) > 32768:
            raise ValueError("request_bound")
        request = json.loads(raw, object_pairs_hook=pairs)
        validate_request(request)
        response = {"schema_version": 1, "binding": request["binding"], "provider": "local_ctranslate2",
                    "model_identity": config["model_identity"], "model_binding": digest(config["files"]),
                    "context_used": False, **infer(config, request)}
    except Exception:
        # Native error text may contain source/path data. Do not forward it.
        pass
    response["latency_ms"] = round((time.monotonic() - started) * 1000)
    sys.stdout.buffer.write(json.dumps(response, ensure_ascii=False).encode("utf-8"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
