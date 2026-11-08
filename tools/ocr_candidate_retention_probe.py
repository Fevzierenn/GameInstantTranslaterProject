"""Prepare/score exposed retained stills as text-only offline diagnostics.

No inference, subprocess, installs, capture, reference repair or geometry labels.
Actual case identities/references stay in ignored build/; stdout is aggregate.
"""

import argparse
from datetime import datetime, timezone
import hashlib
import json
import math
from pathlib import Path
import sys

import subtitle_quality as q
import text_detector_probe as stage

FINAL_CONFIG_SHA256 = "a7e061f0ad0b35e9db1d712a313ffd20a100ba6d2fd512a21e96a9d45e81a3ee"
MAX_CASES = 64
MAX_JSON = 4 * 1024 * 1024
RESULT_BYTES = 64 * 1024
ROUTES = ("detected_recognizer", "detected_tesseract")
DEDUPLICATION = "roi_pgm_sha256_plus_original_reference_sha256"
SOURCE_FILES = ("tools/ocr_candidate_backend.py", "tools/ocr_candidate_bootstrap.py",
                "tools/ocr_candidate_supervisor.py", "tools/subtitle_quality.py", "tools/text_detector_probe.py")
DEFAULT_GROUPS = (
    {"label": "prior_natural", "category": "natural", "kind": "manifest",
     "path": "build/source-fidelity/prior-regressions/manifest.json",
     "sha256": "898385b552bdd49a1d750b1b7dcdfca240207b71cad9a8734d4bb61119ef2889",
     "historical_metrics": "build/source-fidelity/prior-regressions/v3-halo-final/metrics.json"},
    {"label": "subsequent_natural", "category": "natural", "kind": "manifest",
     "path": "build/quality-corpus/manifest-v2.json",
     "sha256": "1ef72431ee702d559fe383e892fcf0ddaeab3043cf3a6bc62462568a71a03162",
     "historical_metrics": "build/source-fidelity/coordinator-final-old11/metrics.json"},
    {"label": "synthetic_development", "category": "synthetic", "kind": "manifest",
     "path": "build/source-fidelity/fixtures/development-manifest.json",
     "sha256": "fcdca6cb15ce0accb5beb6bc6938e08e7c2569d6ddcff5f87db5b1aa9ba1d48a",
     "historical_metrics": "build/source-fidelity/final-halo-native-dev8/metrics.json"},
    {"label": "formerly_sealed_synthetic", "category": "synthetic", "kind": "manifest",
     "path": "build/source-fidelity/fixtures/sealed-holdout-manifest.json",
     "sha256": "99660ee8c104ecf50e58fdd1dec9b3ffe5ab9051b6845e08f0116f1abb4e8eec",
     "historical_metrics": "build/source-fidelity/sealed-v3-final/metrics.json"},
    {"label": "generated_win32_ui", "category": "generated_win32_ui", "kind": "frozen_pgm",
     "path": "build/source-fidelity/unchanged-ui-freeze.json",
     "image": "build/source-fidelity/unchanged-ui.raw.pgm", "reference": "build/source-fidelity/unchanged-ui.txt"},
)


def read_json(path):
    return json.loads(q.bounded_bytes(q.local_path(path), MAX_JSON).decode("utf-8"))


def relative(path):
    return str(Path(path).resolve().relative_to(q.ROOT)).replace("\\", "/")


def write_json(path, value):
    data = json.dumps(value, indent=2).encode("utf-8")
    q.require(len(data) <= MAX_JSON, "retention_json_limit")
    with path.open("xb") as stream:
        stream.write(data)


def validate_backend_config(path):
    path = q.local_path(path)
    q.require(q.sha256(path) == FINAL_CONFIG_SHA256, "different_backend_candidate")
    config = read_json(path)
    q.require(set(config["source_hashes"]) == set(SOURCE_FILES), "backend_source_set")
    for name, digest in config["source_hashes"].items():
        q.require(q.sha256(q.ROOT / name) == digest, "frozen_backend_source_changed")
    return config


def pgm_size(data):
    header = data.split(b"\n", 3)
    q.require(len(header) == 4 and header[0] == b"P5" and header[2] == b"255", "retained_pgm_header")
    width, height = map(int, header[1].split())
    q.require(0 < width <= 1920 and 0 < height <= 1080 and len(header[3]) == width * height, "retained_pgm_size")
    return [width, height]


def load_group(spec):
    path = q.local_path(spec["path"])
    source_hash = q.sha256(path)
    if spec.get("sha256"):
        q.require(source_hash == spec["sha256"], "retained_source_changed")
    metadata = {"label": spec["label"], "category": spec["category"], "kind": spec["kind"],
                "path": relative(path), "sha256": source_hash, "exposure": "previously_exposed_retention"}
    if spec["kind"] == "manifest":
        manifest, digest = q.load_manifest(path)
        historical = None
        if spec.get("historical_metrics"):
            metrics_path = q.local_path(spec["historical_metrics"])
            metrics = read_json(metrics_path)
            q.require(metrics["provenance"]["manifest_sha256"] == digest, "historical_manifest_mismatch")
            historical = metrics["numeric_rows"]["prepared"]
            q.require(len(historical) == len(manifest["cases"]), "historical_case_count")
            metadata.update({"historical_metrics": relative(metrics_path), "historical_metrics_sha256": q.sha256(metrics_path)})
        rows = []
        for index, case in enumerate(manifest["cases"]):
            q.require(case["annotation"] in ("visible", "negative"), "ambiguous_retention_case")
            prior_exact = None
            if historical is not None:
                prior = historical[index]
                original_roi_hash = hashlib.sha256(q.raw_pgm(case["_image"], manifest["roi"], case["image_sha256"])).hexdigest()
                q.require(prior["index"] == index and prior["input_sha256"] == original_roi_hash, "historical_case_identity")
                if not prior.get("failed"):
                    q.require(type(prior.get("exact")) is bool, "historical_exactness")
                    prior_exact = prior["exact"]
            reference_path = q.local_path(case["reference_path"], path.parent)
            rows.append({"case_id": case["id"], "annotation": case["annotation"],
                         "original_split": case["split"], "original_exposure": case["exposure"],
                         "image_path": relative(case["_image"]), "image_sha256": case["image_sha256"],
                         "reference_path": relative(reference_path), "reference_sha256": case["reference_sha256"],
                         "roi": manifest["roi"], "prior_exact": prior_exact,
                         "_reference": case["_reference"], "_image": case["_image"]})
        return metadata, rows
    q.require(spec["kind"] == "frozen_pgm", "retention_group_kind")
    frozen = read_json(path)
    image, reference = q.local_path(spec["image"]), q.local_path(spec["reference"])
    q.require(q.sha256(image) == frozen["image_sha256"], "retained_ui_image_changed")
    text = q.read_text(reference, frozen["reference_sha256"])
    q.require(bool(q.normalize(text)), "retained_ui_reference_empty")
    data = q.bounded_bytes(image, 1920 * 1080 + 100)
    width, height = pgm_size(data)
    metadata.update({"image": relative(image), "reference": relative(reference)})
    return metadata, [{"case_id": "generated_ui", "annotation": "visible", "original_split": None,
                       "original_exposure": "historically_exposed_generated_ui", "image_path": relative(image),
                       "image_sha256": frozen["image_sha256"], "reference_path": relative(reference),
                       "reference_sha256": frozen["reference_sha256"], "roi": [0, 0, width, height],
                       "prior_exact": None, "_reference": text, "_pgm": data}]


def roi_bytes(row):
    return row["_pgm"] if "_pgm" in row else q.raw_pgm(row["_image"], row["roi"], row["image_sha256"])


def prepare(specs, config_path, output):
    validate_backend_config(config_path)
    output = q.local_path(output)
    q.require(not output.exists(), "retention_output_exists")
    groups, occurrences = [], []
    for spec in specs:
        metadata, rows = load_group(spec)
        q.require(metadata["label"] not in {group["label"] for group in groups}, "duplicate_retention_group")
        metadata["occurrence_indices"] = []
        for row in rows:
            row["normalized_reference_sha256"] = hashlib.sha256(q.normalize(row["_reference"]).encode("utf-8")).hexdigest()
            metadata["occurrence_indices"].append(len(occurrences))
            occurrences.append({**row, "group": metadata["label"], "category": metadata["category"]})
        groups.append(metadata)
    q.require(0 < len(occurrences) <= MAX_CASES, "retention_case_limit")
    output.mkdir(parents=True, exist_ok=False)
    unique, keys, images, bundles = [], {}, {}, {}
    for row in occurrences:
        data = roi_bytes(row)
        roi_hash = hashlib.sha256(data).hexdigest()
        q.require(roi_hash not in images or images[roi_hash] == row["normalized_reference_sha256"], "conflicting_retained_reference")
        images[roi_hash] = row["normalized_reference_sha256"]
        key = (roi_hash, row["reference_sha256"])
        if key not in keys:
            size = tuple(pgm_size(data))
            if size not in bundles:
                directory = output / "bundles" / f"{len(bundles):03d}"
                directory.mkdir(parents=True)
                bundles[size] = {"directory": directory, "jobs": [], "unique_indices": []}
            bundle = bundles[size]
            index = len(bundle["jobs"])
            image = bundle["directory"] / f"{index:04d}.roi.pgm"
            image.write_bytes(data)
            keys[key] = len(unique)
            unique.append({"index": len(unique), "annotation": row["annotation"], "roi_sha256": roi_hash,
                           "reference_sha256": row["reference_sha256"], "reference_path": row["reference_path"],
                           "normalized_reference_sha256": row["normalized_reference_sha256"],
                           "bundle_path": relative(bundle["directory"] / "jobs.json"), "bundle_index": index})
            bundle["unique_indices"].append(keys[key])
            bundle["jobs"].append({"index": index, "roi": {"path": image.name, "sha256": roi_hash}, "oracle_images": []})
        row["unique_index"] = keys[key]
        row["roi_sha256"] = roi_hash
    frozen_bundles = []
    for size, bundle in bundles.items():
        path = bundle["directory"] / "jobs.json"
        write_json(path, {"schema_version": 1, "normalization": q.NORMALIZATION, "roi_size": list(size),
                          "diagnostic_kind": "exposed_retention_text_only", "geometry_evaluation": None,
                          "oracle_evaluation": None, "jobs": bundle["jobs"]})
        frozen_bundles.append({"path": relative(path), "sha256": q.sha256(path), "roi_size": list(size),
                               "unique_indices": bundle["unique_indices"]})
    for group in groups:
        group["unique_indices"] = sorted({occurrences[index]["unique_index"] for index in group["occurrence_indices"]})
    artifact = {"schema_version": 1, "diagnostic_kind": "exposed_retention_text_only",
                "frozen_at": datetime.now(timezone.utc).isoformat(), "fresh_validation": False,
                "normalization": q.NORMALIZATION, "geometry_evaluation": None, "oracle_evaluation": None,
                "deduplication": DEDUPLICATION,
                "tool_sha256": q.sha256(Path(__file__)), "quality_helper_sha256": q.sha256(Path(q.__file__)),
                "stage_helper_sha256": q.sha256(Path(stage.__file__)), "backend_config_path": relative(q.local_path(config_path)),
                "backend_config_sha256": q.sha256(q.local_path(config_path)), "groups": groups, "unique_cases": unique,
                "occurrences": [{key: value for key, value in row.items() if not key.startswith("_")} for row in occurrences],
                "bundles": frozen_bundles}
    write_json(output / "preparation.json", artifact)
    return {"groups": [{"label": group["label"], "occurrences": len(group["occurrence_indices"]),
                         "unique_cases": len(group["unique_indices"])} for group in groups],
            "occurrences": len(occurrences), "unique_cases": len(unique), "duplicate_occurrences": len(occurrences) - len(unique),
            "bundles": len(frozen_bundles), "oracle_images": 0, "geometry_evaluation": None, "fresh_validation": False}


def validate_preparation(path):
    prepared = read_json(path)
    q.require(prepared.get("schema_version") == 1 and prepared.get("diagnostic_kind") == "exposed_retention_text_only"
              and prepared.get("normalization") == q.NORMALIZATION and prepared.get("fresh_validation") is False
              and prepared.get("geometry_evaluation") is None and prepared.get("oracle_evaluation") is None, "retention_preparation_schema")
    q.require(prepared.get("deduplication") == DEDUPLICATION, "retention_deduplication_policy")
    q.require(prepared["tool_sha256"] == q.sha256(Path(__file__))
              and prepared["quality_helper_sha256"] == q.sha256(Path(q.__file__))
              and prepared["stage_helper_sha256"] == q.sha256(Path(stage.__file__)), "retention_source_changed")
    config = validate_backend_config(prepared["backend_config_path"])
    q.require(prepared["backend_config_sha256"] == FINAL_CONFIG_SHA256, "retention_config_changed")
    refreshed = []
    for group in prepared["groups"]:
        metadata, rows = load_group(group)
        q.require(metadata["sha256"] == group["sha256"], "retained_manifest_changed")
        if group.get("historical_metrics_sha256"):
            q.require(metadata["historical_metrics_sha256"] == group["historical_metrics_sha256"], "historical_metrics_changed")
        refreshed.extend({**row, "group": group["label"], "category": group["category"]} for row in rows)
    q.require(len(refreshed) == len(prepared["occurrences"]), "retention_occurrence_count")
    references, keys = {}, {}
    q.require(0 < len(prepared["unique_cases"]) <= len(refreshed) <= MAX_CASES, "retention_unique_count")
    for expected, actual in zip(prepared["occurrences"], refreshed):
        for key in ("case_id", "annotation", "group", "category", "image_path", "image_sha256", "reference_path", "reference_sha256", "roi", "prior_exact", "original_split", "original_exposure"):
            q.require(expected[key] == actual[key], "retained_case_changed")
        roi_hash = hashlib.sha256(roi_bytes(actual)).hexdigest()
        q.require(roi_hash == expected["roi_sha256"], "retained_roi_changed")
        normalized_hash = hashlib.sha256(q.normalize(actual["_reference"]).encode("utf-8")).hexdigest()
        q.require(expected["normalized_reference_sha256"] == normalized_hash, "retention_normalized_reference_changed")
        key = (roi_hash, actual["reference_sha256"])
        first_seen = key not in keys
        if key not in keys:
            keys[key] = len(keys)
        q.require(expected["unique_index"] == keys[key], "retention_dedup_changed")
        target = prepared["unique_cases"][expected["unique_index"]]
        q.require(target["index"] == expected["unique_index"] and target["roi_sha256"] == roi_hash
                  and target["normalized_reference_sha256"] == normalized_hash
                  and target["annotation"] == actual["annotation"], "retention_unique_case_changed")
        if first_seen:
            q.require(target["reference_sha256"] == actual["reference_sha256"]
                      and target["reference_path"] == actual["reference_path"], "retention_first_reference_changed")
        references[expected["unique_index"]] = actual["_reference"]
    q.require(len(keys) == len(prepared["unique_cases"]), "retention_unique_count")
    offset = 0
    for group in prepared["groups"]:
        indices = [index for index, row in enumerate(prepared["occurrences"]) if row["group"] == group["label"]]
        q.require(group["occurrence_indices"] == indices and indices == list(range(offset, offset + len(indices)))
                  and group["unique_indices"] == sorted({prepared["occurrences"][index]["unique_index"] for index in indices}),
                  "retention_group_membership")
        offset += len(indices)
    validate_bundles(prepared)
    return prepared, config, references


def validate_bundles(prepared):
    """Review every reference-free job and binding before any provider invocation."""
    seen = []
    for binding in prepared["bundles"]:
        path = q.local_path(binding["path"])
        q.require(q.sha256(path) == binding["sha256"], "retention_bundle_changed")
        bundle = read_json(path)
        q.require(set(bundle) == {"schema_version", "normalization", "roi_size", "diagnostic_kind",
                                 "geometry_evaluation", "oracle_evaluation", "jobs"}
                  and bundle["schema_version"] == 1 and bundle["normalization"] == q.NORMALIZATION
                  and bundle["diagnostic_kind"] == "exposed_retention_text_only"
                  and bundle["geometry_evaluation"] is None and bundle["oracle_evaluation"] is None
                  and bundle["roi_size"] == binding["roi_size"]
                  and len(bundle["jobs"]) == len(binding["unique_indices"]), "retention_bundle_schema")
        for index, (job, unique_index) in enumerate(zip(bundle["jobs"], binding["unique_indices"], strict=True)):
            q.require(set(job) == {"index", "roi", "oracle_images"} and job["index"] == index
                      and job["oracle_images"] == [] and set(job["roi"]) == {"path", "sha256"}, "retention_reference_free_jobs")
            q.require(type(unique_index) is int and 0 <= unique_index < len(prepared["unique_cases"]), "retention_unique_binding")
            target = prepared["unique_cases"][unique_index]
            q.require(target["bundle_path"] == binding["path"] and target["bundle_index"] == index
                      and target["roi_sha256"] == job["roi"]["sha256"], "retention_job_binding")
            image = q.local_path(job["roi"]["path"], path.parent)
            q.require(image.parent == path.parent and q.sha256(image) == job["roi"]["sha256"]
                      and pgm_size(q.bounded_bytes(image, 1920 * 1080 + 100)) == binding["roi_size"], "retention_job_image_changed")
            seen.append(unique_index)
    q.require(sorted(seen) == list(range(len(prepared["unique_cases"]))), "retention_bundle_coverage")


def validate_text_row(row, job, size):
    q.require(row.get("status") in stage.STATUSES and row.get("index") == job["index"], "retention_row_identity")
    q.require(len(json.dumps(row, ensure_ascii=False).encode("utf-8")) <= RESULT_BYTES, "retention_result_limit")
    if row["status"] != "ok":
        return
    q.require(row.get("input_sha256") == job["roi"]["sha256"], "retention_prediction_input")
    raw, detected = row.get("raw_detected_boxes"), row.get("detected_boxes")
    count, filtered, selected = row.get("raw_candidate_count"), row.get("filtered_candidate_count"), row.get("selected_candidate_indices")
    q.require(type(count) is int and type(filtered) is int and 0 <= filtered <= count <= 16
              and isinstance(raw, list) and len(raw) == count and isinstance(detected, list)
              and len(detected) == count - filtered, "retention_candidates")
    for box in [*raw, *detected]:
        stage.box(box, *size)
    q.require(isinstance(selected, list) and len(selected) == len(detected)
              and all(type(index) is int and 0 <= index < count for index in selected)
              and len(set(selected)) == len(selected) and [raw[index] for index in selected] == detected, "retention_candidate_order")
    raw_scores, scores = stage.scores(row.get("raw_detector_scores"), count), stage.scores(row.get("detector_scores"), len(detected))
    q.require((raw_scores is None and scores is None) or
              (raw_scores is not None and [raw_scores[index] for index in selected] == scores), "retention_score_order")
    q.require(row.get("oracle_recognizer") == [], "unexpected_oracle_inference")
    for route in ROUTES:
        text = "\n".join(stage.texts(row.get(route), len(detected)))
        q.require(len(text.encode("utf-8")) <= q.MAX_TEXT, "retention_joined_text_limit")


def validate_telemetry(resource, index, row):
    """Validate artifact claims; this does not attest actual process containment."""
    q.require(isinstance(resource, dict) and type(resource.get("index")) is int
              and resource["index"] == index and resource.get("active_process_limit") == 2
              and resource.get("memory_limit_bytes") == 512 * 1024 * 1024
              and resource.get("status") in stage.STATUSES
              and type(resource.get("elapsed_seconds")) in (int, float)
              and math.isfinite(resource["elapsed_seconds"]) and resource["elapsed_seconds"] >= 0
              and type(resource.get("peak_job_committed_bytes")) is int
              and resource["peak_job_committed_bytes"] >= 0, "retention_resource_telemetry")
    if not row.get("missing_observation"):
        # The adapter may turn a malformed successful worker payload into backend_error.
        q.require(resource["status"] == row["status"] or
                  (resource["status"] == "ok" and row["status"] == "backend_error"),
                  "retention_status_mismatch")
    if row["status"] == "ok":
        q.require(resource["status"] == "ok" and resource.get("cleanup_verified") is True
                  and resource.get("assigned_before_resume") is True
                  and resource.get("limit_notification_codes") == []
                  and resource.get("active_process_observation_overflow") is False
                  and resource.get("worker_exit_code") == 0
                  and resource.get("worker_exited_before_cleanup") is True
                  and all(type(resource.get(key)) is int and 1 <= resource[key] <= 2
                          for key in ("peak_private_job_pid_count", "peak_observed_active_processes"))
                  and type(resource.get("total_job_processes")) is int
                  and resource["total_job_processes"] >= 1
                  and resource["peak_job_committed_bytes"] <= 512 * 1024 * 1024,
                  "retention_success_containment")


def summarize(cases, rows):
    summary = q.aggregate(cases, rows)
    summary.pop("candidate"); summary.pop("fallback")
    summary["cer_on_successful_positives"] = summary.pop("cer")
    summary["wer_on_successful_positives"] = summary.pop("wer")
    summary["failure_statuses"] = {status: sum(row.get("failed") and row["status"] == status for row in rows) for status in stage.STATUSES if status != "ok"}
    summary["unscored_reference_chars"] = sum(row["unscored_reference_chars"] for row in rows if row.get("failed"))
    summary["unscored_reference_words"] = sum(row["unscored_reference_words"] for row in rows if row.get("failed"))
    summary["total_reference_chars"] = summary["reference_chars"] + summary["unscored_reference_chars"]
    summary["total_reference_words"] = summary["reference_words"] + summary["unscored_reference_words"]
    summary["missing_observations"] = sum(row.get("missing_observation", False) for row in rows)
    return summary


def score(preparation_path, prediction_paths, output):
    prepared, config, references = validate_preparation(preparation_path)
    _, control = q.pinned_engine()
    by_hash = {}
    expected_provenance = {"detector_artifact_sha256": config["model_hashes"]["ch_PP-OCRv5_det_mobile.onnx"],
                           "recognizer_artifact_sha256": config["model_hashes"]["en_PP-OCRv5_rec_mobile.onnx"],
                           "adapter_sha256": config["source_hashes"]["tools/ocr_candidate_backend.py"],
                           "frozen_config_sha256": FINAL_CONFIG_SHA256,
                           "tesseract_engine_sha256": control["engine_sha256"], "tesseract_model_sha256": control["model_sha256"]}
    for path in prediction_paths:
        prediction = read_json(path)
        q.require(prediction.get("schema_version") == 1 and prediction.get("provenance") == expected_provenance, "retention_backend_provenance")
        digest = prediction.get("bundle_sha256")
        q.require(digest not in by_hash, "duplicate_retention_predictions")
        by_hash[digest] = prediction
    q.require(set(by_hash) == {bundle["sha256"] for bundle in prepared["bundles"]}, "retention_prediction_bundles")
    outputs, telemetry_rows = {}, []
    for binding in prepared["bundles"]:
        path = q.local_path(binding["path"])
        q.require(q.sha256(path) == binding["sha256"], "retention_bundle_changed")
        bundle, prediction = read_json(path), by_hash[binding["sha256"]]
        q.require(bundle.get("geometry_evaluation") is None and bundle.get("oracle_evaluation") is None
                  and bundle.get("roi_size") == binding["roi_size"], "retention_bundle_schema")
        telemetry = prediction.get("job_telemetry")
        q.require(isinstance(telemetry, list) and isinstance(prediction["cases"], list)
                  and len(bundle["jobs"]) == len(binding["unique_indices"]) == len(telemetry), "retention_output_count")
        indexed = {}
        for row in prediction["cases"]:
            q.require(isinstance(row, dict) and "missing_observation" not in row, "retention_backend_row_schema")
            index = row.get("index")
            q.require(type(index) is int and 0 <= index < len(bundle["jobs"]) and index not in indexed, "retention_row_identity")
            indexed[index] = row
        for index, (job, unique_index, resource) in enumerate(zip(bundle["jobs"], binding["unique_indices"], telemetry)):
            q.require(isinstance(resource, dict), "retention_resource_telemetry")
            missing_status = resource.get("status") if resource.get("status") != "ok" else "backend_error"
            row = indexed.get(index, {"index": index, "status": missing_status, "missing_observation": True})
            q.require(job["index"] == index and job["oracle_images"] == [] and "expected_boxes" not in job, "retention_reference_free_jobs")
            image = q.local_path(job["roi"]["path"], path.parent)
            q.require(image.parent == path.parent and q.sha256(image) == job["roi"]["sha256"]
                      and pgm_size(q.bounded_bytes(image, 1920 * 1080 + 100)) == binding["roi_size"], "retention_job_image_changed")
            target = prepared["unique_cases"][unique_index]
            q.require(target["index"] == unique_index and target["bundle_index"] == index
                      and target["bundle_path"] == binding["path"] and target["roi_sha256"] == job["roi"]["sha256"], "retention_job_binding")
            validate_text_row(row, job, binding["roi_size"])
            validate_telemetry(resource, index, row)
            telemetry_rows.append(resource)
            outputs[unique_index] = row
    cases = prepared["unique_cases"]
    route_rows = {}
    for route in ROUTES:
        rows = []
        for index, case in enumerate(cases):
            row, reference = outputs[index], references[index]
            if row["status"] != "ok":
                rows.append({"failed": True, "status": row["status"], "missing_observation": row.get("missing_observation", False),
                             "unscored_reference_chars": len(q.normalize(reference)),
                             "unscored_reference_words": len(q.normalize(reference).split())})
            else:
                rows.append({"failed": False, "status": "ok", **q.measure(reference, "\n".join(row[route]))})
        route_rows[route] = rows
    summary = {"unique_cases": len(cases), "occurrences": len(prepared["occurrences"]),
               "duplicate_occurrences": len(prepared["occurrences"]) - len(cases), "fresh_validation": False,
               "geometry_evaluation": None, "oracle_evaluation": None,
               "routes": {route: summarize(cases, route_rows[route]) for route in ROUTES}, "groups": {}, "categories": {}}
    summary["resources"] = {"elapsed_total_seconds": sum(row["elapsed_seconds"] for row in telemetry_rows),
                             "elapsed_max_seconds": max(row["elapsed_seconds"] for row in telemetry_rows),
                             "peak_job_committed_max_bytes": max(row["peak_job_committed_bytes"] for row in telemetry_rows),
                             "all_cleanup_verified": all(row.get("cleanup_verified") is True for row in telemetry_rows)}
    prior_rows = []
    for index, occurrence in enumerate(prepared["occurrences"]):
        unique_index = occurrence["unique_index"]
        prior = occurrence["prior_exact"]
        prior_rows.append({"occurrence_index": index, "unique_index": unique_index,
                           "group": occurrence["group"], "prior_exact": prior,
                           "routes": {route: {"status": route_rows[route][unique_index]["status"],
                                              "exact": route_rows[route][unique_index].get("exact"),
                                              "previously_exact_regression": prior is True and
                                              not route_rows[route][unique_index].get("exact", False)} for route in ROUTES}})
    summary["prior_status"] = {"occurrences_known": sum(row["prior_exact"] is not None for row in prior_rows),
                               "occurrences_unavailable": sum(row["prior_exact"] is None for row in prior_rows),
                               "previously_exact_occurrences": sum(row["prior_exact"] is True for row in prior_rows),
                               "regressed_occurrences": {route: sum(row["routes"][route]["previously_exact_regression"] for row in prior_rows) for route in ROUTES},
                               "regressed_unique_cases": {route: len({row["unique_index"] for row in prior_rows if row["routes"][route]["previously_exact_regression"]}) for route in ROUTES}}
    for section, memberships in (("groups", {g["label"]: g["unique_indices"] for g in prepared["groups"]}),
                                  ("categories", {name: sorted({row["unique_index"] for row in prepared["occurrences"] if row["category"] == name})
                                                  for name in sorted({row["category"] for row in prepared["occurrences"]})})):
        for name, indices in memberships.items():
            summary[section][name] = {route: summarize([cases[index] for index in indices], [route_rows[route][index] for index in indices]) for route in ROUTES}
    report = {"schema_version": 1, "diagnostic_kind": "exposed_retention_text_only", "preparation_sha256": q.sha256(q.local_path(preparation_path)),
              "prediction_sha256": [q.sha256(q.local_path(path)) for path in prediction_paths], "provenance": expected_provenance,
              "provenance_evidence": "artifact_claims_not_execution_attestation",
              "prior_comparison": prior_rows, "summary": summary}
    write_json(q.local_path(output), report)
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    prepare_parser = commands.add_parser("prepare")
    prepare_parser.add_argument("--config", type=Path, default=q.BUILD / "ocr-candidates/ppocrv5/runs/final-20261031/config.json")
    prepare_parser.add_argument("--output", type=Path, required=True)
    score_parser = commands.add_parser("score")
    score_parser.add_argument("--preparation", type=Path, required=True)
    score_parser.add_argument("--predictions", type=Path, action="append", required=True)
    score_parser.add_argument("--output", type=Path, required=True)
    inspect_parser = commands.add_parser("inspect")
    inspect_parser.add_argument("--preparation", type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.command == "prepare":
            result = prepare(DEFAULT_GROUPS, args.config, args.output)
        elif args.command == "inspect":
            prepared, _, _ = validate_preparation(args.preparation)
            result = {"validated_unique_cases": len(prepared["unique_cases"]), "validated_bundles": len(prepared["bundles"]), "oracle_images": 0}
        else:
            result = score(args.preparation, args.predictions, args.output)
        print(json.dumps(result))
        return 0
    except (q.QualityError, OSError, ValueError, KeyError, TypeError):
        print('{"error":"invalid_or_unavailable_retention_artifact"}')
        return 1


if __name__ == "__main__":
    sys.exit(main())
