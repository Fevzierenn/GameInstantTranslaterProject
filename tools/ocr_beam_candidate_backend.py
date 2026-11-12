"""Opt-in fixed width-ten CTC decoding with unchanged PP-OCRv5 model and detector; no native integration or downloads.

Freeze source/configuration before exposed inference, then run reference-free
prepared bundles. All text-bearing artifacts remain under ignored build/.
"""

import argparse
import base64
from contextlib import redirect_stderr, redirect_stdout
import hashlib
import json
import math
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

import subtitle_quality as q
import text_detector_probe as probe
import ocr_axis_crop as axis_crop
import ocr_context_crop as context_crop
import ocr_ctc_prefix_beam as beam
from ocr_candidate_supervisor import RESULT_BYTES, run_contained

SUPPLY = q.BUILD / "ocr-candidates/ppocrv5"
MODEL_HASHES = {"ch_PP-OCRv5_det_mobile.onnx": "4d97c44a20d30a81aad087d6a396b08f786c4635742afc391f6621f5c6ae78ae",
                "en_PP-OCRv5_rec_mobile.onnx": "c3461add59bb4323ecba96a492ab75e06dda42467c9e3d0c18db5d1d21924be8"}
RECOGNIZER = SUPPLY / "models/en_PP-OCRv5_rec_mobile.onnx"
BASELINE_FREEZE = q.BUILD / "context-candidate-20261109/development-freeze.json"
MAX_CANDIDATES = 16
MAX_NORMALIZED_WIDTH = 1920
THREAD_ENVIRONMENT = {key: "2" for key in
                      ("OMP_NUM_THREADS", "OMP_THREAD_LIMIT", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS", "NUMEXPR_NUM_THREADS")}


class CandidateFailure(Exception):
    def __init__(self, status):
        self.status = status


def check_budget(deadline):
    if time.monotonic() >= deadline:
        raise CandidateFailure("timeout")


def configure_thread_environment(policy):
    q.require(policy.get("thread_environment") == THREAD_ENVIRONMENT, "thread_configuration")
    for key, value in THREAD_ENVIRONMENT.items():
        os.environ[key] = value


def source_inventory():
    return {str(path.relative_to(q.ROOT)).replace("\\", "/"): q.sha256(path)
            for path in (Path(__file__).resolve(), Path(__file__).with_name("ocr_candidate_supervisor.py"),
                         Path(__file__).with_name("ocr_beam_candidate_bootstrap.py"), Path(beam.__file__).resolve(),
                         Path(q.__file__).resolve(), Path(probe.__file__).resolve(), Path(axis_crop.__file__).resolve(), Path(context_crop.__file__).resolve())}


def verify_preprocess_evidence(path):
    details = probe.read_json(path)
    q.require(details.get("approved_normalization") == "rapidocr_v3_10_0_bgr_half"
              and details.get("recognizer_character_sha256"), "unverified_preprocess_evidence")
    q.require(details.get("supply_inventory_sha256") == q.sha256(SUPPLY / "locks/supply-inventory.json"),
              "preprocess_supply_mismatch")
    records = details.get("source_files")
    q.require(isinstance(records, dict) and len(records) >= 13, "preprocess_sources")
    installed = SUPPLY / "venv/Lib/site-packages"
    for relative, record in records.items():
        source, member = Path(relative), Path(record["wheel_member"])
        q.require(not source.is_absolute() and source.parts[0] == "source"
                  and ".." not in source.parts and not member.is_absolute()
                  and member.parts[0] == "rapidocr" and ".." not in member.parts,
                  "preprocess_source_path")
        q.require(q.sha256(SUPPLY / source) == record["sha256"]
                  and q.sha256(installed / member) == record["sha256"], "preprocess_source_changed")
    return details


def verify_host_inventory(path, check_signature=False):
    host = json.loads(q.bounded_bytes(q.local_path(path), 64 * 1024).decode("utf-8-sig"))
    from ocr_beam_candidate_bootstrap import checked_host_records, OriginFailure
    try:
        records = checked_host_records(host)
    except (OriginFailure, KeyError, TypeError, OSError):
        raise q.QualityError("host_native_identity") from None
    if check_signature:
        _verify_host_signatures(records)
        # The expected identities remain pinned across metadata inspection.
        try:
            checked_host_records(host)
        except (OriginFailure, KeyError, TypeError, OSError):
            raise q.QualityError("host_native_identity_after_signature") from None
    return host


def verify_host_import_exclusions(host, files):
    from ocr_beam_candidate_bootstrap import verify_host_exclusions, OriginFailure
    try:
        verify_host_exclusions(host, files)
    except OriginFailure:
        raise q.QualityError("excluded_host_in_import_inventory") from None


def _verify_host_signatures(records):
    for record in records:
        origin = Path(record["path"]).resolve()
        literal = str(origin).replace("'", "''")
        command = ("$s=Get-AuthenticodeSignature -LiteralPath '" + literal + "';"
                   "$f=Get-Item -LiteralPath '" + literal + "';"
                   "$j=[ordered]@{status=[string]$s.Status;subject=$s.SignerCertificate.Subject;"
                   "issuer=$s.SignerCertificate.Issuer;type=[string]$s.SignatureType;"
                   "company=$f.VersionInfo.CompanyName;product=$f.VersionInfo.ProductName;description=$f.VersionInfo.FileDescription;"
                   "thumbprint=$s.SignerCertificate.Thumbprint;version=$f.VersionInfo.FileVersion}|ConvertTo-Json -Compress;"
                   "[Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($j))")
        result = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", command],
                                stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                timeout=10, creationflags=0x08000000, check=True)
        status = json.loads(base64.b64decode(result.stdout.strip(), validate=True).decode("utf-8"))
        q.require(status == {"status": "Valid", "subject": record["signer_subject"],
                             "issuer": record["signer_issuer"], "type": record["signature_type"],
                             "company": record["company"], "product": record["product"],
                             "description": record["description"],
                             "thumbprint": record["signer_thumbprint"], "version": record["file_version"]},
                  "host_signature_changed")


def create_host_subset_manifest(output, prerequisite_report):
    """Narrow one previously approved trust set; no sessions or image calls."""
    from datetime import datetime, timezone
    import ocr_beam_candidate_bootstrap as bootstrap
    output, prerequisite_report = q.local_path(output), q.local_path(prerequisite_report)
    parent_path = q.local_path(bootstrap.PARENT_HOST_PATH)
    q.require(q.sha256(parent_path) == bootstrap.PARENT_HOST_SHA256, "host_subset_parent_identity")
    q.require(q.sha256(prerequisite_report) == bootstrap.HOST_PREREQUISITE_SHA256, "host_subset_prerequisite_identity")
    parent = json.loads(q.bounded_bytes(parent_path, 65536).decode("utf-8-sig"))
    records = {Path(record["path"]).name: record for record in parent["files"]}
    now = datetime.now(timezone.utc).isoformat()
    excluded = [records[name] for name in ("com_antivirus.dll", "product_info.dll")]
    host = {"schema_version": 4, "policy": "beam_existing_mpoav_subset_v1",
            "parent_inventory_path": bootstrap.PARENT_HOST_PATH,
            "parent_inventory_sha256": bootstrap.PARENT_HOST_SHA256,
            "files": [records["MpOAV.dll"]], "excluded_files": excluded,
            "absence_evidence": {"prerequisite_report_path": prerequisite_report.relative_to(q.ROOT).as_posix(),
                                 "prerequisite_report_sha256": bootstrap.HOST_PREREQUISITE_SHA256,
                                 "checked_utc": now, "fresh_signature_verified_utc": now,
                                 "excluded_paths": [{"path": record["path"], "errno": 2} for record in excluded]}}
    approved = bootstrap.checked_host_records(host)
    _verify_host_signatures(approved)
    host["absence_evidence"]["fresh_signature_verified_utc"] = datetime.now(timezone.utc).isoformat()
    bootstrap.checked_host_records(host)
    with output.open("x", encoding="utf-8") as stream:
        json.dump(host, stream, indent=2)
    return {"host_subset_manifest_sha256": q.sha256(output), "approved_records": 1,
            "absent_records": 2, "model_sessions": 0, "image_calls": 0}


def create_revalidated_host_manifest(output):
    """Enroll only the user-approved comparison's exact three host identities."""
    from datetime import datetime, timezone
    import ocr_beam_candidate_bootstrap as bootstrap
    output = q.local_path(output)
    try:
        records, _ = bootstrap.expected_revalidated_host_records()
        host = {"schema_version": 5, "policy": bootstrap.REVALIDATED_HOST_POLICY,
                **bootstrap.revalidated_host_provenance(), "files": records,
                "fresh_signature_verified_utc": datetime.now(timezone.utc).isoformat()}
        approved = bootstrap.checked_host_records(host)
        _verify_host_signatures(approved)
        bootstrap.checked_host_records(host)
    except (bootstrap.OriginFailure, KeyError, TypeError, ValueError, OSError):
        raise q.QualityError("host_revalidation_identity") from None
    host["fresh_signature_verified_utc"] = datetime.now(timezone.utc).isoformat()
    with output.open("x", encoding="utf-8") as stream:
        json.dump(host, stream, indent=2)
    return {"host_revalidated_manifest_sha256": q.sha256(output), "approved_records": 3,
            "identity_comparison_sha256": host["identity_comparison_sha256"],
            "model_sessions": 0, "image_calls": 0}


def require_active_host_policy(host):
    from ocr_beam_candidate_bootstrap import REVALIDATED_HOST_POLICY
    q.require(host.get("schema_version") == 5 and host.get("policy") == REVALIDATED_HOST_POLICY,
              "active_exact_three_host_policy_required")


def freeze(output, evidence, host_native_inventory=None, recognizer_evidence=None):
    """No imports of ML dependencies and no inference. Never open validation."""
    output, evidence = q.local_path(output), q.local_path(evidence)
    details = verify_preprocess_evidence(evidence)
    inventory_path = SUPPLY / "locks/import-origin-inventory.json"
    inventory = probe.read_json(inventory_path)
    q.require(inventory.get("base_executable") and inventory.get("files"), "missing_import_inventory")
    host = None
    if host_native_inventory:
        host_native_inventory = q.local_path(host_native_inventory)
        host = verify_host_inventory(host_native_inventory, check_signature=True)
        require_active_host_policy(host)
        verify_host_import_exclusions(host, inventory["files"])
    q.require(host is not None, "active_host_inventory_required")
    for name, digest in MODEL_HASHES.items():
        q.require(q.sha256(model_path(name)) == digest, "model_hash")
    static_contract = static_recognizer_contract()
    baseline_bundles = baseline_inventory()
    result_preflight = preflight_result_bytes(baseline_bundles)
    config = {"schema_version": 1, "source_hashes": source_inventory(), "model_hashes": MODEL_HASHES,
              "static_recognizer_contract": static_contract,
              "result_size_preflight": result_preflight,
              "supply_inventory_sha256": q.sha256(SUPPLY / "locks/supply-inventory.json"),
              "preprocess_evidence_sha256": q.sha256(evidence),
              "preprocess_evidence_path": str(evidence.relative_to(q.ROOT)).replace("\\", "/"),
              "recognizer_character_sha256": None if recognizer_evidence is None else verify_recognizer_evidence(recognizer_evidence)["recognizer_character_sha256"],
              "setup_only": recognizer_evidence is None,
              "recognizer_evidence_path": None if recognizer_evidence is None else str(q.local_path(recognizer_evidence).relative_to(q.ROOT)).replace("\\", "/"),
              "recognizer_evidence_sha256": None if recognizer_evidence is None else q.sha256(q.local_path(recognizer_evidence)),
              "baseline_bundles": baseline_bundles,
              "import_inventory_path": str(inventory_path.relative_to(q.ROOT)).replace("\\", "/"),
              "import_inventory_sha256": q.sha256(inventory_path),
              "interpreter_executable": inventory["base_executable"],
              "interpreter_flags": ["-I", "-S"],
              "bootstrap": "tools/ocr_beam_candidate_bootstrap.py",
              "host_native_inventory_path": None if host_native_inventory is None else
                  str(host_native_inventory.relative_to(q.ROOT)).replace("\\", "/"),
              "host_native_inventory_sha256": None if host_native_inventory is None else q.sha256(host_native_inventory),
              "host_parent_inventory_path": None if host is None else host.get("parent_inventory_path"),
              "host_parent_inventory_sha256": None if host is None else host.get("parent_inventory_sha256"),
              "host_revalidation_provenance": {key: value for key, value in host.items() if key.endswith(("_path", "_sha256"))},
              "detector": {"channel_order": "BGR_replicated_integer_gray", "limit_type": "max", "limit_side_len": 960,
                           "mean": [.5, .5, .5], "std": [.5, .5, .5], "thresh": .3,
                           "box_thresh": .5, "max_candidates": 1000, "unclip_ratio": 1.6,
                           "use_dilation": True, "score_mode": "fast"},
              "recognizer": {"shape": [3, 48, 320], "normalization": "BGR_div255_minus0.5_div0.5",
                             "batch_size": 1, "max_normalized_width": MAX_NORMALIZED_WIDTH,
                             "decoder": "CTC_prefix_beam10_token_ids_no_language_model",
                             "beam_width": beam.BEAM_WIDTH, "maximum_timesteps": beam.MAX_TIMESTEPS,
                             "maximum_classes": beam.MAX_CLASSES, "row_sum_tolerance": beam.ROW_SUM_TOLERANCE},
              "policy": {"maximum_candidates": MAX_CANDIDATES, "wrapper_score_filter": None,
                         "raw_candidates": "all_pinned_DBPostProcess_survivors_before_wrapper_order",
                         "reading_order": "polygon_min_y_then_min_x_then_raw_index",
                         "axis_box": "floor_min_ceil_max_plus_one_clipped_to_ROI",
                         "crop": "original_ROI_axis_valid_base_plus_fixed2_context_clamp_added_only_owned_gray_no_resampling",
                         "detector_resize": "upstream_int_scaled_then_python_round_multiple32_no_padding",
                         "detector_inverse": "upstream_DBPostProcess_round_map_to_original_extent_clip_width_height_minus1",
                         "network": False, "orientation": False, "unwarping": False,
                         "threads": 2, "intra_op_threads": 1, "inter_op_threads": 1, "cpu_only": True,
                         "thread_environment": THREAD_ENVIRONMENT,
                         "job_memory_bytes": 512 * 1024 * 1024, "job_process_limit": 2,
                         "job_deadline_seconds": 30, "result_bytes": RESULT_BYTES}}
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("x", encoding="utf-8") as stream:
        json.dump(config, stream, indent=2)
    return {"frozen_config_sha256": q.sha256(output), "source_files": len(config["source_hashes"])}


def model_path(name):
    q.require(name in MODEL_HASHES, "unknown_model")
    path = RECOGNIZER if name == "en_PP-OCRv5_rec_mobile.onnx" else SUPPLY / "models" / name
    q.require(path.stat().st_size == (7872351 if name == "en_PP-OCRv5_rec_mobile.onnx" else 4819576), "model_size")
    return path


def _proto_fields(data):
    """Read only protobuf wire primitives, without importing a model runtime."""
    data = memoryview(data)
    position = 0
    def integer():
        nonlocal position
        result = 0
        for shift in range(0, 70, 7):
            q.require(position < len(data), "static_truncated_protobuf")
            value = data[position]
            position += 1
            result |= (value & 127) << shift
            if value < 128:
                return result
        raise q.QualityError("static_invalid_varint")
    while position < len(data):
        key = integer()
        number, wire = key >> 3, key & 7
        q.require(number > 0, "static_invalid_field")
        if wire == 0:
            value = integer()
        elif wire in (1, 2, 5):
            size = integer() if wire == 2 else 8 if wire == 1 else 4
            q.require(position + size <= len(data), "static_truncated_field")
            value = data[position:position + size]
            position += size
        else:
            raise q.QualityError("static_unsupported_wire")
        yield number, wire, value


def _proto_values(data, number, wire=2):
    return [value for field, actual_wire, value in _proto_fields(data) if field == number and actual_wire == wire]


def _proto_one(data, number, wire=2):
    values = _proto_values(data, number, wire)
    q.require(len(values) == 1, "static_field_count")
    return values[0]


def _proto_text(data):
    return bytes(data).decode("utf-8", errors="strict")


def static_recognizer_contract():
    """Prove direct standard ONNX Softmax(axis=2) at the exact FLOAT output.

    This deliberately supports only the pinned graph form. It does not infer
    probability semantics from runtime values or silently apply a softmax.
    Names remain private: only name hashes enter the frozen contract.
    """
    data = q.bounded_bytes(model_path("en_PP-OCRv5_rec_mobile.onnx"), 8 * 1024 * 1024)
    q.require(hashlib.sha256(data).hexdigest() == MODEL_HASHES["en_PP-OCRv5_rec_mobile.onnx"], "static_model_hash")
    graph = _proto_one(data, 7)
    output = _proto_one(graph, 12)
    output_name = bytes(_proto_one(output, 1))
    tensor_type = _proto_one(_proto_one(output, 2), 1)
    q.require(_proto_one(tensor_type, 1, 0) == 1, "static_output_float32")
    dimensions = _proto_values(_proto_one(tensor_type, 2), 1)
    q.require(len(dimensions) == 3, "static_output_rank")
    classes = _proto_one(dimensions[2], 1, 0)
    q.require(classes == beam.MAX_CLASSES == 438, "static_output_class_bound")
    producers = [node for node in _proto_values(graph, 1)
                 if output_name in [bytes(value) for value in _proto_values(node, 2)]]
    q.require(len(producers) == 1, "static_output_producer")
    node = producers[0]
    q.require(_proto_text(_proto_one(node, 4)) == "Softmax"
              and [bytes(value) for value in _proto_values(node, 2)] == [output_name]
              and len(_proto_values(node, 1)) == 1
              and all(bytes(value) == b"" for value in _proto_values(node, 7)), "static_direct_softmax")
    attributes = _proto_values(node, 5)
    q.require(len(attributes) == 1 and _proto_text(_proto_one(attributes[0], 1)) == "axis"
              and _proto_one(attributes[0], 3, 0) == 2
              and _proto_one(attributes[0], 20, 0) == 2, "static_softmax_class_axis")
    standard_opsets = [entry for entry in _proto_values(data, 8)
                       if not _proto_values(entry, 1) or bytes(_proto_one(entry, 1)) == b""]
    q.require(len(standard_opsets) == 1, "static_standard_opset")
    opset = _proto_one(standard_opsets[0], 2, 0)
    q.require(opset >= 13, "static_softmax_opset")
    metadata = {}
    for entry in _proto_values(data, 14):
        key = _proto_text(_proto_one(entry, 1))
        q.require(key not in metadata, "static_duplicate_metadata")
        metadata[key] = _proto_text(_proto_one(entry, 2))
    character = metadata.get("character")
    q.require(isinstance(character, str) and 0 < len(character.encode("utf-8")) <= 16384, "static_dictionary")
    tokens = ["blank", *character.splitlines(), " "]
    q.require(len(tokens) == classes and all(len(token) == 1 for token in tokens[1:]), "static_dictionary_classes")
    # With no ASCII controls, JSON needs at most two bytes per source UTF-8 byte
    # (quote/backslash). This makes the prospective text envelope valid.
    q.require(all(ord(token) >= 32 for token in tokens[1:]), "static_dictionary_control_character")
    return {"recognizer_artifact_sha256": MODEL_HASHES["en_PP-OCRv5_rec_mobile.onnx"],
            "output_name_sha256": hashlib.sha256(output_name).hexdigest(),
            "output_rank": 3, "output_dtype": "float32", "output_classes": classes,
            "producer": "standard_ONNX_Softmax", "softmax_axis": 2, "standard_opset": opset,
            "recognizer_character_sha256": hashlib.sha256(character.encode("utf-8")).hexdigest(),
            "decoder_tokens_sha256": text_tokens_sha256(tokens)}


def text_tokens_sha256(tokens):
    return hashlib.sha256(json.dumps(tokens, ensure_ascii=False, separators=(",", ":")).encode("utf-8")).hexdigest()


def baseline_inventory():
    frozen = probe.read_json(BASELINE_FREEZE)
    q.require(q.sha256(BASELINE_FREEZE) == "8bf6d7091f1fabfe6b2891ca6477d0f99dd7ecb4f9a1dd4f9080d3619bacdef4", "baseline_freeze")
    numeric_path = q.BUILD / "context-candidate-20261109/numeric-report.json"
    q.require(q.sha256(numeric_path) == "e7fc19dd21b4f47930d0105d15e847e3a761bd51e7cc708528e366767b63ddae", "baseline_numeric_hash")
    expected = probe.read_json(numeric_path)["prediction_sha256"]
    audit_path = q.BUILD / "recognizer-preprocess-review-20261109/pixel-audit-result-v3.json"
    q.require(q.sha256(audit_path) == "17bc1e1074102ec12e3774a553d57ae0f59cb13015b0e53d9791cdecf2852e31", "baseline_input_audit")
    audited_inputs = {(row["i"], row["l"]): {"shape": row["t"], "dtype": "float32", "c_order_sha256": row["n"]}
                      for row in probe.read_json(audit_path)["payload"]["rows"] if row["a"] == 1}
    q.require(len(audited_inputs) == 64, "baseline_input_count")
    result = {}
    for position, binding in enumerate(frozen["bundles"]):
        path = q.local_path(binding["path"])
        q.require(q.sha256(path) == binding["sha256"], "baseline_bundle_hash")
        prediction_path = q.local_path(binding["predictions_path"])
        q.require(q.sha256(prediction_path) == expected[position], "baseline_prediction_hash")
        prediction = probe.read_json(prediction_path)
        q.require(prediction["bundle_sha256"] == binding["sha256"], "baseline_prediction_bundle")
        expected_provenance = frozen["provenance"]
        q.require(prediction["provenance"] == expected_provenance, "baseline_provenance")
        q.require(len(prediction["cases"]) == len(probe.read_json(path)["jobs"])
                  and all(row.get("index") == i and row.get("status") == "ok" for i, row in enumerate(prediction["cases"])), "baseline_rows")
        controls = []
        for job_index, old in enumerate(prediction["cases"]):
            unique = binding["unique_indices"][job_index]
            controls.append({**{key: old[key] for key in (
                "input_sha256", "raw_polygons", "raw_detector_scores", "selected_candidate_indices", "crop_transforms")},
                "model_inputs": [audited_inputs[unique, line] for line in range(len(old["crop_transforms"]))],
                "greedy_control": greedy_control_hashes(old["detected_recognizer"])})
        result[binding["sha256"]] = {"path": binding["predictions_path"], "sha256": expected[position],
                                     "provenance": expected_provenance, "jobs": controls,
                                     "model_input_audit_sha256": q.sha256(audit_path)}
    return result


def verify_recognizer_evidence(path):
    evidence = probe.read_json(q.local_path(path))
    q.require(evidence.get("recognizer_artifact_sha256") == MODEL_HASHES["en_PP-OCRv5_rec_mobile.onnx"], "recognizer_evidence_model")
    character = evidence.get("character")
    q.require(isinstance(character, str) and character and len(character.encode("utf-8")) <= 16384, "recognizer_evidence_character")
    q.require(hashlib.sha256(character.encode("utf-8")).hexdigest() == evidence.get("recognizer_character_sha256"), "recognizer_evidence_hash")
    q.require(valid_rec_input(evidence.get("rec_input_shape")), "recognizer_evidence_shape")
    tokens = character.splitlines()
    q.require(all(len(token) == 1 for token in tokens)
              and "blank" not in tokens, "recognizer_evidence_tokens")
    q.require(evidence.get("output_classes") == len(tokens) + 2, "recognizer_evidence_classes")
    q.require(evidence.get("input_type") == "tensor(float)" and evidence.get("output_type") == "tensor(float)", "recognizer_evidence_types")
    output = evidence.get("output_shape")
    q.require(valid_rec_output(output) and output[-1] == evidence["output_classes"], "recognizer_evidence_output")
    expected_tokens = ["blank", *tokens, " "]
    q.require(evidence.get("decoder_tokens") == expected_tokens and evidence.get("decoder_tokens_sha256")
              == hashlib.sha256(json.dumps(expected_tokens, ensure_ascii=False, separators=(",", ":")).encode("utf-8")).hexdigest(), "recognizer_evidence_token_order")
    return evidence


def valid_rec_input(shape):
    return (isinstance(shape, list) and len(shape) == 4 and type(shape[1]) is int and shape[1] == 3
            and (type(shape[2]) is int and shape[2] == 48 or shape[2] == "?")
            and (type(shape[0]) is int and shape[0] == 1 or isinstance(shape[0], str) and bool(shape[0]))
            and isinstance(shape[3], str) and bool(shape[3]))


def valid_rec_output(shape):
    def dynamic_or_positive(value):
        return type(value) is int and value > 0 or isinstance(value, str) and bool(value)
    return (isinstance(shape, list) and len(shape) == 3
            and all(dynamic_or_positive(value) for value in shape[:2])
            and type(shape[2]) is int and 2 <= shape[2] <= beam.MAX_CLASSES)


class RecognitionSessionGuard:
    """Worker-owned guard forwards the unchanged feed exactly once per crop.

    Only the image branch installs it, after metadata checks. It retains scalar
    metadata, not input tensors, and delegates all engine attributes unchanged.
    """
    def __init__(self, session, np, expected_records=None):
        self.original, self.np, self.records = session, np, []
        self.expected_records, self.call_count = expected_records, 0

    def __getattr__(self, name):
        return getattr(self.original, name)

    def __call__(self, feed):
        np = self.np
        q.require(isinstance(feed, np.ndarray) and feed.dtype == np.float32
                  and feed.ndim == 4 and tuple(feed.shape[:3]) == (1, 3, 48)
                  and 320 <= feed.shape[3] <= MAX_NORMALIZED_WIDTH
                  and feed.flags["C_CONTIGUOUS"], "recognizer_actual_feed")
        record = {"shape": list(feed.shape), "dtype": "float32",
                  "c_order_sha256": hashlib.sha256(feed.tobytes(order="C")).hexdigest()}
        if self.expected_records is not None:
            q.require(self.call_count < len(self.expected_records)
                      and record == self.expected_records[self.call_count], "recognizer_frozen_feed_mismatch")
        self.call_count += 1
        self.records.append(record)
        return self.original(feed)


class BeamPostprocessor:
    """Replace only decoding; one matrix supplies beam and pinned greedy.

    This object is owned and used by the sequential worker thread. Distributions
    and token paths never become output records. Word boxes are unsupported.
    """
    def __init__(self, original, np, deadline):
        self.original, self.np, self.deadline = original, np, deadline
        self.character = list(original.character)
        self.greedy_texts = []

    def __call__(self, predictions, return_word_box=False, **kwargs):
        check_budget(self.deadline)
        np = self.np
        q.require(return_word_box is False, "beam_word_boxes_unsupported")
        q.require(isinstance(predictions, np.ndarray) and predictions.dtype == np.float32
                  and predictions.ndim == 3 and predictions.shape[0] == 1
                  and 1 <= predictions.shape[1] <= beam.MAX_TIMESTEPS
                  and predictions.shape[2] == len(self.character)
                  and 2 <= len(self.character) <= beam.MAX_CLASSES, "beam_actual_output")
        try:
            prefix = beam.decode_prefix(predictions[0], len(self.character), self.deadline)
        except beam.DecodeFailure as error:
            raise CandidateFailure(error.status) from None
        text = beam.render(prefix, self.character)
        q.require(len(text.encode("utf-8")) <= q.MAX_TEXT, "beam_crop_text_limit")
        # Invoke the unchanged installed greedy decoder on the identical object.
        greedy, _ = self.original(predictions, False, **kwargs)
        q.require(isinstance(greedy, list) and len(greedy) == 1
                  and isinstance(greedy[0][0], str), "greedy_control_output")
        self.greedy_texts.append(greedy[0][0])
        q.require(len("\n".join(self.greedy_texts).encode("utf-8")) <= q.MAX_TEXT, "greedy_observation_limit")
        check_budget(self.deadline)
        return [(text, None)], []


def greedy_control_hashes(texts):
    """Raw pinned per-crop UTF-8 hashes; normalized joined observation hash."""
    q.require(all(isinstance(text, str) for text in texts), "greedy_control_texts")
    joined = "\n".join(texts)
    q.require(len(joined.encode("utf-8")) <= q.MAX_TEXT, "greedy_observation_limit")
    return {"crop_sha256": [hashlib.sha256(text.encode("utf-8")).hexdigest() for text in texts],
            "normalized_observation_sha256": hashlib.sha256(q.normalize(joined).encode("utf-8")).hexdigest(),
            "normalization": q.NORMALIZATION}


def preflight_result_bytes(bindings):
    """Prospective worst-case candidate text over every frozen job's geometry.

    Parent-only: saved baseline strings are replaced before serialization. The
    bound includes sixteen KiB joined candidate text with maximal JSON escaping,
    input hashes, greedy controls and conservative finite timing spellings.
    """
    maximum, jobs = 0, 0
    for binding in bindings.values():
        baseline = probe.read_json(q.local_path(binding["path"]))
        for old, control in zip(baseline["cases"], binding["jobs"]):
            count = len(control["model_inputs"])
            row = dict(old)
            for route in probe.ROUTES:
                row[route] = []
            row["detected_recognizer"] = ["\\" * (q.MAX_TEXT - max(0, count - 1)), *([""] * (count - 1))] if count else []
            row["detected_recognizer_scores"] = [None] * count
            row["oracle_recognizer_scores"] = []
            row["detected_model_inputs"] = control["model_inputs"]
            row["same_feed_greedy_control"] = control["greedy_control"]
            row["timing"] = {key: 1.7976931348623157e308 for key in (
                "import_and_configuration_seconds", "model_load_seconds", "detection_seconds", "all_crop_stages_seconds")}
            size = len(json.dumps(row, ensure_ascii=False).encode("utf-8"))
            maximum = max(maximum, size)
            jobs += 1
    q.require(jobs == 67 and maximum <= RESULT_BYTES, "prospective_result_size_limit")
    return {"jobs": jobs, "maximum_serialized_worker_bytes": maximum,
            "candidate_utf8_text_bytes": q.MAX_TEXT, "maximum_json_text_expansion": 2,
            "serialized_result_limit": RESULT_BYTES}


def verify_config(path, verify_baselines=True):
    cfg = probe.read_json(path)
    q.require(cfg.get("source_hashes") == source_inventory(), "source_changed_since_freeze")
    q.require(cfg.get("model_hashes") == MODEL_HASHES, "configuration_models")
    q.require(cfg.get("static_recognizer_contract") == static_recognizer_contract(), "static_recognizer_contract_changed")
    q.require(cfg.get("recognizer") == {
        "shape": [3, 48, 320], "normalization": "BGR_div255_minus0.5_div0.5",
        "batch_size": 1, "max_normalized_width": MAX_NORMALIZED_WIDTH,
        "decoder": "CTC_prefix_beam10_token_ids_no_language_model",
        "beam_width": beam.BEAM_WIDTH, "maximum_timesteps": beam.MAX_TIMESTEPS,
        "maximum_classes": beam.MAX_CLASSES, "row_sum_tolerance": beam.ROW_SUM_TOLERANCE}, "fixed_beam_configuration")
    q.require(q.sha256(SUPPLY / "locks/supply-inventory.json") == cfg.get("supply_inventory_sha256"), "supply_changed_since_freeze")
    evidence = q.local_path(cfg["preprocess_evidence_path"])
    q.require(q.sha256(evidence) == cfg["preprocess_evidence_sha256"], "preprocess_evidence_changed")
    verify_preprocess_evidence(evidence)
    inventory = q.local_path(cfg["import_inventory_path"])
    q.require(q.sha256(inventory) == cfg["import_inventory_sha256"], "import_inventory_changed")
    if cfg.get("host_native_inventory_path"):
        host_path = q.local_path(cfg["host_native_inventory_path"])
        q.require(q.sha256(host_path) == cfg["host_native_inventory_sha256"], "host_native_inventory_changed")
        host = verify_host_inventory(host_path)
        require_active_host_policy(host)
        verify_host_import_exclusions(host, probe.read_json(inventory)["files"])
        q.require(cfg.get("host_parent_inventory_path") == host.get("parent_inventory_path")
                  and cfg.get("host_parent_inventory_sha256") == host.get("parent_inventory_sha256"), "host_parent_configuration")
        q.require(cfg.get("host_revalidation_provenance") == {
            key: value for key, value in host.items() if key.endswith(("_path", "_sha256"))}, "host_revalidation_configuration")
    else:
        raise q.QualityError("active_host_inventory_required")
    for name, digest in MODEL_HASHES.items():
        q.require(q.sha256(model_path(name)) == digest, "model_changed_since_freeze")
    q.require(type(cfg.get("setup_only")) is bool, "setup_only_policy")
    if verify_baselines:
        q.require(cfg.get("baseline_bundles") == baseline_inventory(), "baseline_evidence_changed")
        q.require(cfg.get("result_size_preflight") == preflight_result_bytes(cfg["baseline_bundles"]), "result_preflight_changed")
    else:
        preflight = cfg.get("result_size_preflight", {})
        q.require(preflight.get("jobs") == 67 and 0 < preflight.get("maximum_serialized_worker_bytes", 0) <= RESULT_BYTES
                  and preflight.get("serialized_result_limit") == RESULT_BYTES
                  and preflight.get("maximum_json_text_expansion") == 2
                  and preflight.get("candidate_utf8_text_bytes") == q.MAX_TEXT, "result_preflight_configuration")
    if cfg["setup_only"]:
        q.require(cfg.get("recognizer_character_sha256") is None and cfg.get("recognizer_evidence_path") is None
                  and cfg.get("recognizer_evidence_sha256") is None, "discovery_configuration")
    else:
        path = q.local_path(cfg["recognizer_evidence_path"])
        q.require(q.sha256(path) == cfg["recognizer_evidence_sha256"], "recognizer_evidence_changed")
        q.require(verify_recognizer_evidence(path)["recognizer_character_sha256"] == cfg["recognizer_character_sha256"], "recognizer_dictionary_configuration")
    return cfg


def read_pgm(path, digest, np):
    data = q.bounded_bytes(path, 1920 * 1080 + 100)
    q.require(hashlib.sha256(data).hexdigest() == digest, "input_hash")
    header = data.split(b"\n", 3)
    q.require(len(header) == 4 and header[0] == b"P5" and header[2] == b"255", "pgm_header")
    width, height = (int(v) for v in header[1].split())
    q.require(0 < width <= 1920 and 0 < height <= 1080 and len(header[3]) == width * height, "pgm_extent")
    return np.frombuffer(header[3], dtype=np.uint8).reshape(height, width)


def normalized_width(width, height):
    if width <= 0 or height <= 0:
        raise CandidateFailure("unsupported")
    result = int(48 * max(320 / 48, width / height))
    if result > MAX_NORMALIZED_WIDTH:
        raise CandidateFailure("unsupported")
    return result


def polygon_box(polygon, width, height):
    q.require(len(polygon) == 4 and all(len(point) == 2 for point in polygon), "polygon")
    q.require(all(math.isfinite(float(v)) for point in polygon for v in point), "polygon_finite")
    left = max(0, math.floor(min(point[0] for point in polygon)))
    top = max(0, math.floor(min(point[1] for point in polygon)))
    right = min(width, math.ceil(max(point[0] for point in polygon)) + 1)
    bottom = min(height, math.ceil(max(point[1] for point in polygon)) + 1)
    q.require(left < right and top < bottom, "polygon_bounds")
    return [left, top, right - left, bottom - top]


def assemble(index, polygons, detector_scores, width, height, oracle, recognize, crop, tesseract, deadline):
    """One sequential composite stage; injection points support non-ML tests."""
    if len(polygons) > MAX_CANDIDATES or len(oracle) > MAX_CANDIDATES:
        raise CandidateFailure("unsupported")
    boxes = [polygon_box(p, width, height) for p in polygons]
    raw_scores = None if detector_scores is None else [None if v is None else float(v) for v in detector_scores]
    probe.scores(raw_scores, len(polygons))
    selected = sorted(range(len(boxes)), key=lambda i: (min(p[1] for p in polygons[i]), min(p[0] for p in polygons[i]), i))
    result = {"index": index, "status": "ok", "raw_candidate_count": len(polygons),
              "filtered_candidate_count": 0, "raw_detected_boxes": boxes,
              "raw_detector_scores": raw_scores, "raw_polygons": polygons,
              "selected_candidate_indices": selected, "detected_boxes": [boxes[i] for i in selected],
              "detector_scores": None if raw_scores is None else [raw_scores[i] for i in selected],
              "oracle_recognizer": [], "detected_tesseract": [], "detected_recognizer": [],
              "oracle_recognizer_scores": [], "detected_recognizer_scores": [], "crop_transforms": []}
    for image in oracle:
        check_budget(deadline)
        normalized_width(image.shape[1], image.shape[0])
        text, score = recognize(image)
        result["oracle_recognizer"].append(text); result["oracle_recognizer_scores"].append(score)
    for raw_index in selected:
        check_budget(deadline)
        image, transform = crop(polygons[raw_index])
        normalized_width(image.shape[1], image.shape[0])
        text, score = recognize(image)
        result["detected_recognizer"].append(text); result["detected_recognizer_scores"].append(score)
        check_budget(deadline)
        if tesseract is not None:
            result["detected_tesseract"].append(tesseract(image, deadline))
        result["crop_transforms"].append(transform)
        del image
    for route in probe.ROUTES:
        q.require(len("\n".join(result[route]).encode("utf-8")) <= q.MAX_TEXT, "joined_text_limit")
    return result


def no_network(*_args, **_kwargs):
    raise CandidateFailure("unsupported")


def verify_import_origins():
    # Only the isolated bootstrap may install the verified-origin callback.
    raise CandidateFailure("unsupported")


def begin_child(_command):
    pass  # Controlled dependency-free fixtures do not install the bootstrap guard.


def end_child():
    pass


def blocked_launch_count():
    return 0


def blocked_launch_details():
    return [0, 0]


def detached_child(command, deadline):
    """One direct, sequential child with the original deadline and bounded pipes."""
    import threading
    check_budget(deadline)
    process, started_readers = None, []
    begin_child(command)
    try:
        process = subprocess.Popen(command, executable=str(command[0]), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, creationflags=0x8)
        chunks, exceeded = [], threading.Event()
        def drain(pipe, keep):
            count = 0
            try:
                while block := pipe.read(4096):
                    count += len(block)
                    if count > q.MAX_TEXT:
                        exceeded.set(); process.kill(); break
                    if keep:
                        chunks.append(block)
            finally:
                pipe.close()
        readers = [threading.Thread(target=drain, args=(process.stdout, True)),
                   threading.Thread(target=drain, args=(process.stderr, False))]
        for reader in readers:
            try:
                reader.start()
            except BaseException:
                if reader.ident is not None:
                    started_readers.append(reader)
                raise
            started_readers.append(reader)
        try:
            process.wait(timeout=max(.001, deadline - time.monotonic()))
        except subprocess.TimeoutExpired:
            raise CandidateFailure("timeout") from None
        for reader in started_readers:
            reader.join()
        if exceeded.is_set():
            raise CandidateFailure("resource_limit")
        if process.returncode:
            raise CandidateFailure("backend_error")
        return b"".join(chunks)
    finally:
        try:
            try:
                if process is not None and process.poll() is None:
                    try:
                        process.kill()
                    finally:
                        process.wait()
            finally:
                try:
                    for reader in started_readers:
                        reader.join()
                finally:
                    if process is not None:
                        try:
                            process.stdout.close()
                        finally:
                            process.stderr.close()
        finally:
            # Covers launch/setup/wait/reader and cleanup exceptions. A failed
            # launch or reader allocation must never leave reusable authority.
            end_child()


def worker(bundle_path, index, config_path, deadline, progress=None, setup_only=False, version_only=False):
    def checkpoint(code):
        if progress is not None:
            q.local_path(progress).write_text(str(code), encoding="ascii")
    checkpoint(1)
    worker_started = time.monotonic()
    cfg = verify_config(config_path, verify_baselines=False)
    checkpoint(2)
    q.require(not cfg["setup_only"] or setup_only and bundle_path is None and index == 0, "discovery_images_forbidden")
    bundle = None
    expected_job = None
    if not setup_only:
        bundle_path = q.local_path(bundle_path)
        bundle_bytes = q.bounded_bytes(bundle_path, 256 * 1024)
        binding = cfg["baseline_bundles"].get(hashlib.sha256(bundle_bytes).hexdigest())
        q.require(binding is not None, "unfrozen_worker_bundle")
        bundle = json.loads(bundle_bytes.decode("utf-8"))
        q.require(type(index) is int and 0 <= index < len(bundle["jobs"]), "worker_job_index")
        q.require(len(binding["jobs"]) == len(bundle["jobs"]), "frozen_worker_job_count")
        expected_job = binding["jobs"][index]
    if version_only:
        verify_import_origins()
        directory, _ = q.pinned_engine()
        checkpoint(3)
        detached_child([str(directory / "tesseract.exe"), "--version"], deadline)
        checkpoint(4)
        return {"index": index, "status": "ok", "completed_phase": 4,
                "blocked_launch_count": blocked_launch_count()}
    check_budget(deadline)
    # These precede all NumPy/OpenCV/ORT imports. No second inference runtime.
    configure_thread_environment(cfg["policy"])
    socket.socket.connect = no_network
    socket.socket.connect_ex = no_network
    socket.create_connection = no_network
    socket.getaddrinfo = no_network
    checkpoint(10)
    import cv2
    checkpoint(11)
    import numpy as np
    checkpoint(12)
    import onnxruntime as ort
    checkpoint(13)
    import rapidocr
    checkpoint(14)
    from rapidocr.ch_ppocr_det import TextDetector
    from rapidocr.ch_ppocr_rec import TextRecognizer, TextRecInput
    from rapidocr.utils.parse_parameters import ParseParams
    from rapidocr.utils.typings import OCRVersion, ModelType, LangRec
    from rapidocr.utils.download_file import DownloadFile
    DownloadFile.run = no_network
    cv2.setNumThreads(2)
    q.require(ort.__version__ == "1.31.1", "runtime_version")
    check_budget(deadline)
    parsed = ParseParams.load(Path(rapidocr.__file__).parent / "config.yaml")
    # Two simultaneously loaded sessions must not create independent two-thread
    # inference pools. A single caller executes each session sequentially.
    parsed.EngineConfig.onnxruntime.intra_op_num_threads = 1
    parsed.EngineConfig.onnxruntime.inter_op_num_threads = 1
    for section, model, version in ((parsed.Det, "ch_PP-OCRv5_det_mobile.onnx", OCRVersion.PPOCRV5), (parsed.Rec, "en_PP-OCRv5_rec_mobile.onnx", OCRVersion.PPOCRV5)):
        section.model_path = str(model_path(model))
        section.ocr_version = version
        section.model_type = ModelType.MOBILE
        section.engine_cfg = parsed.EngineConfig.onnxruntime
    for key, value in cfg["detector"].items():
        if key != "channel_order":
            parsed.Det[key] = value
    parsed.Rec.lang_type = LangRec.EN
    parsed.Rec.rec_batch_num = 1
    parsed.Rec.rec_img_shape = cfg["recognizer"]["shape"]
    parsed.Rec.font_path = None
    verify_import_origins()
    checkpoint(15)
    loaded = time.monotonic()
    checkpoint(20)
    detector = TextDetector(parsed.Det)
    checkpoint(21)
    recognizer = TextRecognizer(parsed.Rec)
    checkpoint(22)
    for component in (detector, recognizer):
        q.require(component.session.session.get_providers() == ["CPUExecutionProvider"], "cpu_only")
    metadata = recognizer.session.session.get_modelmeta().custom_metadata_map
    q.require("character" in metadata and isinstance(metadata["character"], str)
              and 0 < len(metadata["character"].encode("utf-8")) <= 16384, "embedded_dictionary")
    dictionary_sha256 = hashlib.sha256(metadata["character"].encode("utf-8")).hexdigest()
    q.require(cfg["setup_only"] and setup_only or dictionary_sha256 == cfg["recognizer_character_sha256"], "embedded_dictionary_identity")
    q.require(len(recognizer.session.session.get_inputs()) == 1 and len(recognizer.session.session.get_outputs()) == 1, "recognizer_schema_node_count")
    rec_shape = recognizer.session.session.get_inputs()[0].shape
    q.require(valid_rec_input(rec_shape), "recognizer_tensor_shape")
    rec_output = recognizer.session.session.get_outputs()[0]
    q.require(recognizer.session.session.get_inputs()[0].type == "tensor(float)"
              and rec_output.type == "tensor(float)" and valid_rec_output(rec_output.shape)
              and rec_output.shape[-1] == len(metadata["character"].splitlines()) + 2,
              "recognizer_dictionary_output_shape")
    characters = metadata["character"].splitlines()
    q.require(all(len(token) == 1 for token in characters)
              and "blank" not in characters, "dictionary_tokens")
    q.require(recognizer.postprocess_op.character == ["blank", *characters, " "], "ctc_token_order")
    actual_recognizer_evidence = {"recognizer_artifact_sha256": MODEL_HASHES["en_PP-OCRv5_rec_mobile.onnx"],
                                  "character": metadata["character"], "recognizer_character_sha256": dictionary_sha256,
                                  "rec_input_shape": rec_shape, "output_classes": rec_output.shape[-1],
                                  "input_type": recognizer.session.session.get_inputs()[0].type,
                                  "output_shape": rec_output.shape, "output_type": rec_output.type,
                                  "decoder_tokens": list(recognizer.postprocess_op.character),
                                  "decoder_tokens_sha256": hashlib.sha256(json.dumps(recognizer.postprocess_op.character, ensure_ascii=False, separators=(",", ":")).encode("utf-8")).hexdigest()}
    if not cfg["setup_only"]:
        q.require(actual_recognizer_evidence == verify_recognizer_evidence(cfg["recognizer_evidence_path"]), "recognizer_actual_schema_changed")
    q.require(actual_recognizer_evidence["decoder_tokens_sha256"] == cfg["static_recognizer_contract"]["decoder_tokens_sha256"], "static_runtime_table_parity")
    load_seconds = time.monotonic() - loaded
    verify_import_origins()
    checkpoint(23)
    if setup_only:
        directory, _ = q.pinned_engine()
        checkpoint(24)
        detached_child([str(directory / "tesseract.exe"), "--version"], deadline)
        checkpoint(25)
        return {"index": index, "status": "ok", "completed_phase": 25,
                "blocked_launch_count": blocked_launch_count(),
                "recognizer_evidence": actual_recognizer_evidence,
                "timing": {"import_and_configuration_seconds": loaded - worker_started,
                           "model_load_seconds": load_seconds}}
    job = bundle["jobs"][index]
    q.require(job.get("oracle_images") == [], "axis_candidate_no_oracle")
    q.require(job["index"] == index and bundle["normalization"] == q.NORMALIZATION, "bundle_identity")
    def image(record):
        path = q.local_path(record["path"], bundle_path.parent)
        q.require(path.parent == bundle_path.parent, "bundle_image_path")
        return read_pgm(path, record["sha256"], np)
    gray = image(job["roi"])
    q.require(job["roi"]["sha256"] == expected_job["input_sha256"], "frozen_worker_roi")
    height, width = gray.shape
    q.require([width, height] == bundle["roi_size"], "bundle_dimensions")
    original = cv2.cvtColor(gray, cv2.COLOR_GRAY2BGR)
    check_budget(deadline)
    detect_start = time.monotonic()
    tensor = detector.get_preprocess()(original)
    if tensor is None:
        raise CandidateFailure("unsupported")
    tensor_shape = list(tensor.shape)
    predictions = detector.session(tensor)
    # Pinned DBPostProcess truncates >1000 contours. Reject instead of silently
    # ignoring contours before candidate accounting.
    mask = predictions[0, 0] > cfg["detector"]["thresh"]
    if cfg["detector"]["use_dilation"]:
        mask = cv2.dilate(mask.astype(np.uint8), np.array([[1, 1], [1, 1]]))
    contours = cv2.findContours((mask * 255).astype(np.uint8), cv2.RETR_LIST, cv2.CHAIN_APPROX_SIMPLE)[-2]
    if len(contours) > cfg["detector"]["max_candidates"]:
        raise CandidateFailure("unsupported")
    polygons, scores = detector.postprocess_op(predictions, (height, width))
    polygons = polygons.tolist()
    selected = sorted(range(len(polygons)), key=lambda i: (min(p[1] for p in polygons[i]), min(p[0] for p in polygons[i]), i))
    raw_scores = None if scores is None else [None if value is None else float(value) for value in scores]
    q.require(polygons == expected_job["raw_polygons"] and raw_scores == expected_job["raw_detector_scores"]
              and selected == expected_job["selected_candidate_indices"], "frozen_detector_selection_mismatch")
    detection_seconds = time.monotonic() - detect_start
    del tensor, predictions, mask, contours
    guarded_recognition_session = RecognitionSessionGuard(recognizer.session, np, expected_job["model_inputs"])
    recognizer.session = guarded_recognition_session
    postprocessor = BeamPostprocessor(recognizer.postprocess_op, np, deadline)
    recognizer.postprocess_op = postprocessor
    actual_model_inputs = []
    def recognize(gray_or_bgr):
        check_budget(deadline)
        bgr = cv2.cvtColor(gray_or_bgr, cv2.COLOR_GRAY2BGR) if gray_or_bgr.ndim == 2 else gray_or_bgr
        guarded_recognition_session.records.clear()
        value = recognizer(TextRecInput(bgr))
        q.require(len(guarded_recognition_session.records) == 1, "recognizer_actual_feed_count")
        actual_model_inputs.append(guarded_recognition_session.records.pop())
        q.require(value.txts is not None and len(value.txts) == 1, "recognizer_output")
        q.require(value.scores is not None and tuple(value.scores) == (None,), "beam_absent_confidence")
        return value.txts[0], None
    # The helper owns unchanged source-gray bytes, with no crop-stage resampling.
    gray_bytes = gray.tobytes()
    def crop(polygon):
        check_budget(deadline)
        try:
            owned = context_crop.crop_gray(gray_bytes, width, height, polygon)
        except ValueError:
            raise CandidateFailure("unsupported") from None
        crop_gray = np.frombuffer(owned.pixels, dtype=np.uint8).reshape(owned.height, owned.width)
        transform = {
            "original_to_crop": [list(row) for row in owned.original_to_crop],
            "crop_size": [owned.width, owned.height],
            "bounds_xyxy_half_open": list(owned.bounds),
            "pixel_sha256": owned.sha256,
            "base_bounds_xyxy_half_open": list(owned.base_bounds),
            "requested_margin": owned.requested_margin,
            "effective_margins_ltrb": list(owned.effective_margins_ltrb),
            "boundary_limited_ltrb": list(owned.boundary_limited_ltrb)}
        line_index = len(actual_model_inputs)
        q.require(line_index < len(expected_job["crop_transforms"])
                  and transform == expected_job["crop_transforms"][line_index], "frozen_worker_crop_mismatch")
        return cv2.cvtColor(crop_gray, cv2.COLOR_GRAY2BGR), transform
    stages_start = time.monotonic()
    oracle = [image(record) for record in job["oracle_images"]]
    result = assemble(index, polygons, scores, width, height, oracle, recognize, crop, None, deadline)
    control_hashes = greedy_control_hashes(postprocessor.greedy_texts)
    postprocessor.greedy_texts.clear()
    q.require(control_hashes == expected_job["greedy_control"], "same_feed_greedy_mismatch")
    q.require(guarded_recognition_session.call_count == len(expected_job["model_inputs"]), "frozen_recognition_count")
    result.update({"input_sha256": job["roi"]["sha256"], "detected_model_inputs": actual_model_inputs, "original_dimensions": [width, height],
                   "same_feed_greedy_control": control_hashes,
                   "detector_transform": {"tensor_shape": tensor_shape, "padding": [0, 0, 0, 0],
                                          "scale_xy": [tensor_shape[3] / width, tensor_shape[2] / height]},
                   "timing": {"import_and_configuration_seconds": loaded - worker_started,
                              "model_load_seconds": load_seconds, "detection_seconds": detection_seconds,
                              "all_crop_stages_seconds": time.monotonic() - stages_start}})
    return result


def run_bundle(bundle_path, config_path, output):
    config_path, bundle_path, output = q.local_path(config_path), q.local_path(bundle_path), q.local_path(output)
    cfg = verify_config(config_path)
    q.require(not output.exists(), "output_exists")
    q.require(not cfg["setup_only"], "discovery_images_forbidden")
    bundle = probe.read_json(bundle_path)
    baseline_binding = cfg["baseline_bundles"].get(q.sha256(bundle_path))
    q.require(baseline_binding is not None, "unfrozen_baseline_bundle")
    baseline = probe.read_json(q.local_path(baseline_binding["path"]))
    q.require(q.sha256(q.local_path(baseline_binding["path"])) == baseline_binding["sha256"], "baseline_changed")
    _, control = q.pinned_engine()
    rows, telemetry = [], []
    # An exclusive, durable marker consumes this bundle attempt before launch.
    # A crash or protocol error must never make an already consumed job retryable.
    journal_path = config_path.parent / ("attempt-" + q.sha256(bundle_path) + ".jsonl")
    q.require(journal_path.is_relative_to(q.BUILD), "attempt_artifact_outside_build")
    with journal_path.open("x", encoding="utf-8") as stream:
        stream.write(json.dumps({"event": "attempt_started", "bundle_sha256": q.sha256(bundle_path),
                                 "frozen_config_sha256": q.sha256(config_path), "expected_jobs": len(bundle["jobs"])}) + "\n")
        stream.flush()
        os.fsync(stream.fileno())
    def journal(record):
        with journal_path.open("a", encoding="utf-8") as stream:
            stream.write(json.dumps(record, ensure_ascii=False) + "\n")
            stream.flush()
            os.fsync(stream.fileno())
    for index in range(len(bundle["jobs"])):
        # Deadline starts in supervisor before CreateProcess, including startup.
        # Child receives an earlier conservative deadline, never a fresh crop budget.
        deadline = time.monotonic() + 30
        journal({"event": "job_started", "index": index})
        result = run_contained([cfg["interpreter_executable"], "-I", "-S", q.ROOT / cfg["bootstrap"],
                                "--config", config_path, "worker",
                                "--bundle", bundle_path, "--config", config_path, "--index", index,
                                "--deadline", repr(deadline)])
        if result["status"] == "ok":
            try:
                row = json.loads(result["payload"].decode("utf-8"))
                q.require(row.get("index") == index and row.get("status") in probe.STATUSES, "worker_result")
            except (ValueError, TypeError, q.QualityError):
                row = {"index": index, "status": "backend_error"}
        else:
            row = {"index": index, "status": result["status"]}
        job_telemetry = {"index": index, **{key: value for key, value in result.items() if key != "payload"}}
        journal({"event": "job_completed", "index": index, "row": row, "telemetry": job_telemetry})
        if row.get("status") == "ok":
            old = baseline["cases"][index]
            q.require(old.get("index") == index and old.get("status") == "ok"
                      and len(old["detected_tesseract"]) == len(row["crop_transforms"]), "baseline_row_identity")
            if any(row.get(key) != old.get(key) for key in ("input_sha256", "raw_polygons", "raw_detector_scores", "selected_candidate_indices", "detected_boxes", "crop_transforms")):
                journal({"event": "protocol_failure", "index": index, "reason": "detector_crop_mismatch"})
                raise q.QualityError("baseline_detector_crop_mismatch_stop")
            else:
                q.require(row.get("same_feed_greedy_control") == greedy_control_hashes(old["detected_recognizer"]), "parent_greedy_control_mismatch")
                q.require(row.get("detected_model_inputs") == baseline_binding["jobs"][index]["model_inputs"], "parent_input_control_mismatch")
                row["detected_tesseract"] = old["detected_tesseract"]
        rows.append(row)
        telemetry.append(job_telemetry)
        if row.get("status") != "ok":
            journal({"event": "candidate_stopped", "index": index, "reason": "failed_job"})
            break
    artifact = {"schema_version": 1, "bundle_sha256": q.sha256(bundle_path),
                "provenance": {"detector_artifact_sha256": MODEL_HASHES["ch_PP-OCRv5_det_mobile.onnx"],
                               "recognizer_artifact_sha256": MODEL_HASHES["en_PP-OCRv5_rec_mobile.onnx"],
                               "adapter_sha256": q.sha256(Path(__file__)), "frozen_config_sha256": q.sha256(config_path),
                               "tesseract_engine_sha256": control["engine_sha256"], "tesseract_model_sha256": control["model_sha256"]},
                "saved_tesseract_evidence": baseline_binding,
                "attempt_ledger_sha256": q.sha256(journal_path),
                "expected_jobs": len(bundle["jobs"]), "unexecuted_jobs": len(bundle["jobs"]) - len(rows),
                "cases": rows, "job_telemetry": telemetry}
    with output.open("x", encoding="utf-8") as stream:
        json.dump(artifact, stream, indent=2)
    return {"jobs": len(rows), "statuses": {status: sum(row["status"] == status for row in rows) for status in probe.STATUSES}}


def diagnose(config_path, output, version_only=False):
    config_path, output = q.local_path(config_path), q.local_path(output)
    cfg = verify_config(config_path)
    q.require(not output.exists(), "output_exists")
    progress = output.with_suffix(".phase")
    q.require(not progress.exists(), "progress_exists")
    progress.write_text("0", encoding="ascii")
    command = [cfg["interpreter_executable"], "-I", "-S", q.ROOT / cfg["bootstrap"],
                            "--config", config_path, "diagnostic", "--config", config_path,
                            "--index", "0", "--deadline", repr(time.monotonic() + 30), "--progress", progress]
    if version_only:
        command.append("--version-only")
    result = run_contained(command)
    payload = result.pop("payload")
    artifact = {"evidence": "import/session/version-only; no image inference",
                "frozen_config_sha256": q.sha256(config_path), "completed_phase": int(progress.read_text()),
                "telemetry": result}
    if result["status"] == "ok":
        artifact["worker"] = json.loads(payload)
    with output.open("x", encoding="utf-8") as stream:
        json.dump(artifact, stream, indent=2)
    return artifact


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    revalidated = commands.add_parser("host-revalidated")
    revalidated.add_argument("--output", type=Path, required=True)
    subset = commands.add_parser("host-subset")
    subset.add_argument("--output", type=Path, required=True)
    subset.add_argument("--prerequisite-report", type=Path, required=True)
    frozen = commands.add_parser("freeze")
    frozen.add_argument("--output", type=Path, required=True)
    frozen.add_argument("--evidence", type=Path, required=True)
    frozen.add_argument("--host-native-inventory", type=Path)
    frozen.add_argument("--recognizer-evidence", type=Path)
    for name in ("run", "worker", "diagnose", "diagnostic"):
        command = commands.add_parser(name)
        if name in ("run", "worker"):
            command.add_argument("--bundle", type=Path, required=True)
        command.add_argument("--config", type=Path, required=True)
        if name in ("run", "diagnose"):
            command.add_argument("--output", type=Path, required=True)
            if name == "diagnose":
                command.add_argument("--version-only", action="store_true")
        else:
            command.add_argument("--index", type=int, required=True)
            command.add_argument("--deadline", type=float, required=True)
            command.add_argument("--progress", type=Path)
            if name == "diagnostic":
                command.add_argument("--version-only", action="store_true")
    args = parser.parse_args()
    try:
        if args.command in ("worker", "diagnostic"):
            with open(os.devnull, "w") as null, redirect_stdout(null), redirect_stderr(null):
                try:
                    result = worker(getattr(args, "bundle", None), args.index, args.config, args.deadline,
                                    args.progress, setup_only=args.command == "diagnostic",
                                    version_only=getattr(args, "version_only", False))
                except CandidateFailure as error:
                    result = {"index": args.index, "status": error.status}
                except MemoryError:
                    result = {"index": args.index, "status": "resource_limit"}
                except Exception as error:
                    result = {"index": args.index, "status": "backend_error"}
                    if args.command == "diagnostic":
                        result["blocked_launch_count"] = blocked_launch_count()
                        result["blocked_launch_details"] = blocked_launch_details()
                        result["failure_origin_sha256"] = getattr(error, "origin_token", None)
                        result["failure_origin_basename_sha256"] = getattr(error, "origin_basename_token", None)
                        result["failure_origin_kind"] = getattr(error, "origin_kind", None)
                        if args.progress and getattr(error, "origin_path", None):
                            details = q.local_path(args.progress).with_suffix(".origin.json")
                            origins = getattr(error, "origin_paths", [error.origin_path])
                            encoded = json.dumps({"origin_path": error.origin_path, "origin_paths": origins},
                                                 ensure_ascii=False).encode("utf-8")
                            if len(encoded) > RESULT_BYTES:
                                encoded = json.dumps({"origin_count": len(origins), "details_overflow": True}).encode("ascii")
                            details.write_bytes(encoded)
                        result["failure_code"] = getattr(error, "code", {
                            "ImportError": 201, "AttributeError": 202, "TypeError": 203,
                            "ValueError": 204, "QualityError": 205,
                        }.get(type(error).__name__, 299))
            serialized = json.dumps(result, ensure_ascii=False).encode("utf-8")
            if len(serialized) > RESULT_BYTES:
                serialized = json.dumps({"index": args.index, "status": "resource_limit"}).encode("ascii")
            sys.stdout.buffer.write(serialized)
            return 0
        if args.command == "host-revalidated":
            result = create_revalidated_host_manifest(args.output)
        elif args.command == "host-subset":
            result = create_host_subset_manifest(args.output, args.prerequisite_report)
        elif args.command == "freeze":
            result = freeze(args.output, args.evidence, args.host_native_inventory, args.recognizer_evidence)
        elif args.command == "diagnose":
            result = diagnose(args.config, args.output, args.version_only)
        else:
            result = run_bundle(args.bundle, args.config, args.output)
        print(json.dumps(result))
        return 0
    except (q.QualityError, OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError):
        print(json.dumps({"error": "invalid_or_unavailable_candidate_artifact"}))
        return 1


if __name__ == "__main__":
    sys.exit(main())
