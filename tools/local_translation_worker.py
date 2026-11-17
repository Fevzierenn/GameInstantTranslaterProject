"""One-request local English-to-Turkish worker; stdout is bounded protocol only."""
import hashlib
import json
import os
from pathlib import Path
import re
import sys
import time
import uuid

VERSIONS = {"ctranslate2": "4.9.0", "sentencepiece": "0.2.3"}
DECODING = {"beam_size": 2, "replace_unknowns": True, "length_penalty": 0.2,
            "max_input_length": 0, "max_decoding_length": 512, "num_hypotheses": 1}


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
    required = {"schema_version", "python_executable", "model_directory", "model_identity", "files"}
    if not required.issubset(config) or set(config) - required - {"dependency_versions", "dependency_wheels"} or config["schema_version"] != 1:
        raise ValueError("config_schema")
    root, python = Path(config["model_directory"]), Path(config["python_executable"])
    if not root.is_absolute() or not python.is_absolute() or not python.is_file() or not root.is_dir():
        raise ValueError("config_paths")
    if not isinstance(config["model_identity"], str) or not re.fullmatch(r"[A-Za-z0-9_.-]{1,80}", config["model_identity"]):
        raise ValueError("model_identity")
    files = config["files"]
    if not isinstance(files, dict) or not 4 <= len(files) <= 128:
        raise ValueError("model_files")
    for name, sha in files.items():
        relative = Path(name)
        if relative.is_absolute() or ".." in relative.parts or not re.fullmatch(r"[A-Za-z0-9_./-]{1,128}", name) or not re.fullmatch(r"[0-9a-f]{64}", sha):
            raise ValueError("model_file_binding")
        target = (root / relative).resolve()
        if not target.is_relative_to(root.resolve()) or not target.is_file():
            raise ValueError("model_file_path")
    if not {"metadata.json", "sentencepiece.model", "model/model.bin", "model/shared_vocabulary.txt"}.issubset(files):
        raise ValueError("legacy_model_binding")
    versions = config.get("dependency_versions", VERSIONS)
    if not isinstance(versions, dict) or any(versions.get(k) != v for k, v in VERSIONS.items()):
        raise ValueError("dependency_versions")
    wheels = config.get("dependency_wheels", {})
    if not isinstance(wheels, dict) or any(not isinstance(k, str) or not re.fullmatch(r"[0-9a-f]{64}", v) for k, v in wheels.items()):
        raise ValueError("dependency_wheels")
    return config


def fingerprint(config):
    return digest({"adapter": "local_ctranslate2_v1", "model_identity": config["model_identity"],
                   "files": config["files"], "dependencies": config.get("dependency_versions", VERSIONS),
                   "dependency_wheels": config.get("dependency_wheels", {}), "decoding": DECODING,
                   "device": "cpu", "compute_type": "int8", "intra_threads": 2, "inter_threads": 1})


def verify_files(config):
    root = Path(config["model_directory"])
    for name, expected in config["files"].items():
        hasher = hashlib.sha256()
        with (root / name).open("rb") as stream:
            while chunk := stream.read(1024 * 1024):
                hasher.update(chunk)
        if hasher.hexdigest() != expected:
            raise ValueError("model_hash_changed")
    with (root / "metadata.json").open("rb") as stream:
        metadata = json.loads(stream.read(65537), object_pairs_hook=pairs)
    if metadata.get("from_code") != "en" or metadata.get("to_code") != "tr" or metadata.get("target_prefix"):
        raise ValueError("metadata_contract")


def validate_request(request):
    if not isinstance(request, dict) or request.get("schema_version") != 1 or request.get("source_language") != "en" or request.get("target_language") != "tr":
        raise ValueError("request_schema")
    source = request.get("source_text")
    if not isinstance(source, str) or not source.strip(" \t\n\r\v\f") or source != source.replace("\r\n", "\n").replace("\r", "\n").strip(" \t\n\r\v\f") or len(source.encode("utf-8")) > 8192 or any(ord(c) < 32 and c not in "\n\t" or ord(c) == 127 for c in source):
        raise ValueError("source_bound")
    if request.get("source_provenance", {}).get("confirmation") != "explicit_user":
        raise ValueError("confirmation_required")
    for field in ("manifest_sha256", "media_sha256", "frame_sha256", "context_sha256", "provider_fingerprint"):
        if not isinstance(request.get(field), str) or not re.fullmatch(r"[0-9a-f]{64}", request[field]):
            raise ValueError("identity_required")
    for field in ("sample_id", "scene_id", "session_id"):
        if not isinstance(request.get(field), (str, int)) or isinstance(request[field], bool) or not str(request[field]) or len(str(request[field])) > 128:
            raise ValueError("identity_required")
    for field in ("generation", "source_revision"):
        if type(request.get(field)) is not int or request[field] < 0:
            raise ValueError("revision_required")
    if not isinstance(request.get("request_id"), str):
        raise ValueError("request_uuid_required")
    uuid.UUID(request["request_id"])
    unbound = {key: value for key, value in request.items() if key != "binding"}
    if request.get("binding") != digest(unbound) or request.get("context_sha256") != digest(request.get("context")):
        raise ValueError("request_binding")
    return source


def infer(config, request):
    source = validate_request(request)
    if request["provider_fingerprint"] != fingerprint(config):
        raise ValueError("provider_changed")
    verify_files(config)
    for key in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS", "NUMEXPR_NUM_THREADS"):
        os.environ[key] = "2"
    import ctranslate2
    import sentencepiece
    if ctranslate2.__version__ != VERSIONS["ctranslate2"] or sentencepiece.__version__ != VERSIONS["sentencepiece"]:
        raise ValueError("dependency_version")
    # Verify optional transitive pins without executing downloaded package scripts.
    import importlib.metadata
    for name, version in config.get("dependency_versions", VERSIONS).items():
        if importlib.metadata.version(name) != version:
            raise ValueError("dependency_version")
    root = Path(config["model_directory"])
    tokenizer = sentencepiece.SentencePieceProcessor(model_file=str(root / "sentencepiece.model"))
    tokens = tokenizer.encode(source, out_type=str)
    if not 1 <= len(tokens) <= 256:
        return {"status": "input_too_long"}
    setup_done = time.monotonic()
    translator = ctranslate2.Translator(str(root / "model"), device="cpu", compute_type="int8", inter_threads=1, intra_threads=2)
    inference_started = time.monotonic()
    results = translator.translate_batch([tokens], **DECODING)
    if len(results) != 1 or len(results[0].hypotheses) != 1:
        return {"status": "invalid_output"}
    hypothesis = results[0].hypotheses[0]
    if len(hypothesis) >= 512:
        return {"status": "output_truncated"}
    translation = tokenizer.decode(hypothesis).strip()
    if not translation or len(translation.encode("utf-8")) > 16384 or any(ord(c) < 32 and c not in "\n\t" or ord(c) == 127 for c in translation):
        return {"status": "invalid_output"}
    return {"status": "ok", "translation_text": translation,
            "model_load_ms": round((inference_started - setup_done) * 1000),
            "inference_ms": round((time.monotonic() - inference_started) * 1000)}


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
        response = {"schema_version": 1, "binding": request["binding"], "provider": "local_model",
                    "provider_fingerprint": fingerprint(config), "context_used": False, **infer(config, request)}
    except Exception:
        pass  # Never return native diagnostics or dialogue.
    response["latency_ms"] = round((time.monotonic() - started) * 1000)
    sys.stdout.buffer.write(json.dumps(response, ensure_ascii=False).encode("utf-8"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
