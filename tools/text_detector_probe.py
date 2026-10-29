"""Offline stage-comparison scaffold, not a runtime text detector.

Prepare immutable local grayscale jobs, then score independently produced backend
artifacts. No ML dependency, network, subprocess, model install or live capture.
All corpus, geometry annotations, jobs and prediction artifacts stay in build/.
"""

import argparse
import json
from pathlib import Path
import sys

import subtitle_quality as quality


IOU_THRESHOLD = 0.5
MAX_LINES = 64
ROUTES = ("oracle_recognizer", "detected_tesseract", "detected_recognizer")
STATUSES = ("ok", "timeout", "resource_limit", "unsupported", "cancelled", "backend_error")
PROVENANCE_KEYS = ("detector_artifact_sha256", "recognizer_artifact_sha256", "adapter_sha256",
                   "tesseract_engine_sha256", "tesseract_model_sha256", "frozen_config_sha256")


def read_json(path):
    return json.loads(quality.bounded_bytes(quality.local_path(path), 4 * 1024 * 1024).decode("utf-8"))


def box(value, width, height):
    quality.require(isinstance(value, list) and len(value) == 4
                    and all(type(v) is int for v in value), "line_box")
    x, y, w, h = value
    quality.require(x >= 0 and y >= 0 and w > 0 and h > 0
                    and x + w <= width and y + h <= height, "line_box_bounds")
    return value


def iou(left, right):
    x = max(left[0], right[0])
    y = max(left[1], right[1])
    width = max(0, min(left[0] + left[2], right[0] + right[2]) - x)
    height = max(0, min(left[1] + left[3], right[1] + right[3]) - y)
    intersection = width * height
    return intersection / (left[2] * left[3] + right[2] * right[3] - intersection)


def line_matches(expected, detected):
    """Maximum-cardinality one-to-one matching at the predeclared IoU threshold.

    This scores already emitted line boxes; it is not a confidence filter or a
    production rejection rule. Polygon-to-box conversion belongs to the adapter
    and must be frozen in its provenance before evaluating a corpus.
    """
    owners = {}

    def augment(reference_index, seen):
        for detection_index, candidate in enumerate(detected):
            if detection_index in seen or iou(expected[reference_index], candidate) < IOU_THRESHOLD:
                continue
            seen.add(detection_index)
            if detection_index not in owners or augment(owners[detection_index], seen):
                owners[detection_index] = reference_index
                return True
        return False

    return sum(augment(index, set()) for index in range(len(expected)))


def texts(value, count):
    quality.require(isinstance(value, list) and len(value) == count
                    and all(isinstance(v, str) and len(v.encode("utf-8")) <= quality.MAX_TEXT
                            and "\x00" not in v for v in value), "prediction_texts")
    return value


def scores(value, count):
    quality.require(value is None or (isinstance(value, list) and len(value) == count
                    and all(v is None or (type(v) in (int, float) and 0 <= v <= 1) for v in value)), "detector_scores")
    return value


def score_case(reference, annotation, expected, prediction, width, height):
    quality.require(isinstance(prediction, dict) and prediction.get("status") in STATUSES, "prediction_status")
    if prediction["status"] != "ok":
        # Failed jobs remain in corpus case denominators and retain their full
        # reference sizes. No failure is scored as an observed empty/negative.
        return {"failed": True, "status": prediction["status"], "reference_lines": len(expected),
                "unscored_reference_chars": len(quality.normalize(reference)),
                "unscored_reference_words": len(quality.normalize(reference).split())}
    detected = prediction.get("detected_boxes")
    quality.require(isinstance(detected, list) and len(detected) <= MAX_LINES, "detected_boxes")
    detected = [box(v, width, height) for v in detected]
    detected_scores = scores(prediction.get("detector_scores"), len(detected))
    raw_count = prediction.get("raw_candidate_count")
    filtered_count = prediction.get("filtered_candidate_count")
    quality.require(type(raw_count) is int and type(filtered_count) is int
                    and 0 <= filtered_count <= raw_count <= MAX_LINES
                    and raw_count - filtered_count == len(detected), "candidate_counts")
    raw_boxes = prediction.get("raw_detected_boxes")
    raw_scores = scores(prediction.get("raw_detector_scores"), raw_count)
    selected = prediction.get("selected_candidate_indices")
    quality.require(isinstance(raw_boxes, list) and len(raw_boxes) == raw_count, "raw_candidates")
    raw_boxes = [box(v, width, height) for v in raw_boxes]
    quality.require(isinstance(selected, list) and len(selected) == len(detected)
                    and all(type(v) is int and 0 <= v < raw_count for v in selected)
                    and len(set(selected)) == len(selected)
                    and [raw_boxes[v] for v in selected] == detected, "selected_candidate_indices")
    quality.require((raw_scores is None and detected_scores is None)
                    or (raw_scores is not None and [raw_scores[v] for v in selected] == detected_scores), "selected_candidate_scores")
    matches = line_matches(expected, detected)
    contained = sum(any(candidate[0] <= target[0] and candidate[1] <= target[1]
                        and candidate[0] + candidate[2] >= target[0] + target[2]
                        and candidate[1] + candidate[3] >= target[1] + target[3]
                        for candidate in detected) for target in expected)
    result = {"failed": False, "status": "ok", "reference_lines": len(expected), "detected_lines": len(detected),
              "matched_lines": matches, "missed_lines": len(expected) - matches,
              "unmatched_detections": len(detected) - matches,
              "fully_contained_reference_lines": contained,
              "raw_candidate_count": raw_count, "filtered_candidate_count": filtered_count,
              "raw_detected_boxes": raw_boxes, "raw_detector_scores_uncalibrated": raw_scores,
              "selected_candidate_indices": selected,
              "detected_boxes": detected, "detector_scores_uncalibrated": detected_scores,
              "raw_negative_detection": annotation == "negative" and bool(raw_count),
              "negative_detection": annotation == "negative" and bool(detected)}
    for route in ROUTES:
        count = len(expected) if route == "oracle_recognizer" else len(detected)
        observations = texts(prediction.get(route), count)
        if route == "oracle_recognizer" and annotation == "negative":
            result[route] = {"evaluated": False, "reason_code": "no_oracle_crop_on_negative"}
            continue
        # Oracle order is frozen annotation order. Detection order is the
        # adapter's predeclared reading order, never corrected using references.
        actual = "\n".join(observations)
        quality.require(len(actual.encode("utf-8")) <= quality.MAX_TEXT, "joined_text_limit")
        result[route] = quality.measure(reference, actual)
        result[route]["evaluated"] = True
        result[route]["negative_false_positive"] = annotation == "negative" and bool(quality.normalize(actual))
    return result


def annotation_rows(manifest, annotations):
    quality.require(annotations.get("schema_version") == 1
                    and isinstance(annotations.get("frozen_at"), str)
                    and bool(annotations["frozen_at"])
                    and annotations.get("coordinate_space") == "roi_xywh"
                    and annotations.get("source") == "independent_geometry", "annotations_header")
    rows = annotations.get("cases")
    quality.require(isinstance(rows, list) and len(rows) == len(manifest["cases"]), "annotation_cases")
    width, height = manifest["roi"][2:]
    seen = set()
    by_id = {}
    for row in rows:
        quality.require(isinstance(row, dict), "annotation_case")
        identifier = row.get("id")
        quality.require(identifier not in seen, "duplicate_annotation")
        seen.add(identifier)
        boxes = row.get("line_boxes")
        quality.require(isinstance(boxes, list) and len(boxes) <= MAX_LINES, "annotation_lines")
        by_id[identifier] = [box(v, width, height) for v in boxes]
    for case in manifest["cases"]:
        quality.require(case["annotation"] in ("visible", "negative"), "ambiguous_requires_adjudication")
        quality.require(case["id"] in by_id, "missing_annotation")
        expected_count = len(quality.normalize(case["_reference"]).splitlines()) if case["annotation"] == "visible" else 0
        quality.require(len(by_id[case["id"]]) == expected_count, "reference_line_count")
    return by_id


def prepare(manifest_path, annotations_path, output):
    manifest, manifest_hash = quality.load_manifest(manifest_path)
    annotations = read_json(annotations_path)
    quality.require(annotations.get("manifest_sha256") == manifest_hash, "annotation_manifest_hash")
    rows = annotation_rows(manifest, annotations)
    output = quality.local_path(output)
    output.mkdir(parents=True, exist_ok=False)
    jobs = []
    roi = manifest["roi"]
    for index, case in enumerate(manifest["cases"]):
        pgm = output / f"{index:04d}.roi.pgm"
        pgm.write_bytes(quality.raw_pgm(case["_image"], roi, case["image_sha256"]))
        oracle_images = []
        for line_index, bounds in enumerate(rows[case["id"]]):
            x, y, w, h = bounds
            line = output / f"{index:04d}.oracle.{line_index:02d}.pgm"
            line.write_bytes(quality.raw_pgm(case["_image"], [roi[0] + x, roi[1] + y, w, h], case["image_sha256"]))
            oracle_images.append({"path": line.name, "sha256": quality.sha256(line)})
        jobs.append({"index": index, "roi": {"path": pgm.name, "sha256": quality.sha256(pgm)},
                     "oracle_images": oracle_images, "expected_boxes": rows[case["id"]]})
    bundle = {"schema_version": 1, "manifest_sha256": manifest_hash,
              "annotations_sha256": quality.sha256(quality.local_path(annotations_path)),
              "tool_sha256": quality.sha256(Path(__file__)),
              "quality_helper_sha256": quality.sha256(Path(quality.__file__)), "roi_size": roi[2:],
              "normalization": quality.NORMALIZATION, "iou_threshold": IOU_THRESHOLD, "jobs": jobs}
    (output / "jobs.json").write_text(json.dumps(bundle, indent=2), encoding="utf-8")
    return {"prepared_cases": len(jobs), "prepared_oracle_lines": sum(len(j["oracle_images"]) for j in jobs)}


def score(manifest_path, annotations_path, bundle_path, predictions_path, output):
    manifest, manifest_hash = quality.load_manifest(manifest_path)
    bundle_path = quality.local_path(bundle_path)
    bundle, predictions = read_json(bundle_path), read_json(predictions_path)
    quality.require(bundle.get("manifest_sha256") == manifest_hash, "bundle_manifest_hash")
    quality.require(bundle.get("tool_sha256") == quality.sha256(Path(__file__)), "bundle_tool_hash")
    quality.require(bundle.get("quality_helper_sha256") == quality.sha256(Path(quality.__file__)), "bundle_helper_hash")
    quality.require(bundle.get("annotations_sha256") == quality.sha256(quality.local_path(annotations_path)), "bundle_annotations_hash")
    annotations = read_json(annotations_path)
    quality.require(annotations.get("manifest_sha256") == manifest_hash, "annotation_manifest_hash")
    expected_rows = annotation_rows(manifest, annotations)
    quality.require(bundle.get("schema_version") == 1 and bundle.get("normalization") == quality.NORMALIZATION
                    and bundle.get("iou_threshold") == IOU_THRESHOLD
                    and bundle.get("roi_size") == manifest["roi"][2:], "bundle_schema")
    quality.require(predictions.get("schema_version") == 1
                    and predictions.get("bundle_sha256") == quality.sha256(bundle_path), "predictions_bundle_hash")
    provenance = predictions.get("provenance")
    quality.require(isinstance(provenance, dict) and set(provenance) == set(PROVENANCE_KEYS)
                    and all(isinstance(provenance.get(k), str) and bool(provenance[k])
                    for k in PROVENANCE_KEYS), "backend_provenance")
    for key, value in provenance.items():
        if key.endswith("sha256"):
            quality.require(len(value) == 64 and all(c in "0123456789abcdef" for c in value), "provenance_hash")
    _, pinned = quality.pinned_engine()
    quality.require(provenance["tesseract_engine_sha256"] == pinned["engine_sha256"]
                    and provenance["tesseract_model_sha256"] == pinned["model_sha256"], "control_engine_hash")
    jobs, outputs = bundle.get("jobs"), predictions.get("cases")
    quality.require(isinstance(jobs, list) and isinstance(outputs, list)
                    and len(jobs) == len(outputs) == len(manifest["cases"]), "prediction_case_count")
    rows = []
    for index, (case, job, prediction) in enumerate(zip(manifest["cases"], jobs, outputs)):
        quality.require(isinstance(job, dict) and isinstance(prediction, dict), "prediction_case")
        quality.require(job.get("index") == prediction.get("index") == index, "prediction_case_order")
        for image in [job["roi"], *job["oracle_images"]]:
            path = quality.local_path(image["path"], bundle_path.parent)
            quality.require(path.parent == bundle_path.parent and quality.sha256(path) == image["sha256"], "job_image_hash")
        expected = [box(v, *manifest["roi"][2:]) for v in job["expected_boxes"]]
        quality.require(expected == expected_rows[case["id"]], "bundle_annotation_geometry")
        quality.require(len(job["oracle_images"]) == len(expected), "bundle_oracle_count")
        rows.append({"index": index, "annotation": case["annotation"], **score_case(case["_reference"], case["annotation"], expected,
                                                 prediction, *manifest["roi"][2:])})
    report = {"schema_version": 1, "evidence": "offline_exposed_still_stage_comparison",
              "manifest_sha256": manifest_hash, "bundle_sha256": quality.sha256(bundle_path),
              "predictions_sha256": quality.sha256(quality.local_path(predictions_path)),
              "backend_provenance_verification": "adapter_claims_only_not_execution_attestation",
              "provenance": provenance, "iou_threshold": IOU_THRESHOLD, "numeric_rows": rows}
    successful = [row for row in rows if not row["failed"]]
    summary = {key: sum(row[key] for row in successful) for key in
               ("detected_lines", "matched_lines", "missed_lines", "unmatched_detections",
                "fully_contained_reference_lines", "raw_candidate_count", "filtered_candidate_count", "negative_detection", "raw_negative_detection")}
    summary["cases"] = len(rows)
    summary["reference_lines"] = sum(row["reference_lines"] for row in rows)
    summary["failed_cases"] = sum(row["failed"] for row in rows)
    summary["scored_cases"] = len(successful)
    summary["failure_statuses"] = {status: sum(row["status"] == status for row in rows) for status in STATUSES[1:]}
    summary["unscored_reference_chars"] = sum(row.get("unscored_reference_chars", 0) for row in rows)
    summary["unscored_reference_words"] = sum(row.get("unscored_reference_words", 0) for row in rows)
    summary["positive_cases"] = sum(row["annotation"] == "visible" for row in rows)
    summary["negative_cases"] = sum(row["annotation"] == "negative" for row in rows)
    summary["failed_positive_cases"] = sum(row["failed"] and row["annotation"] == "visible" for row in rows)
    summary["failed_negative_cases"] = sum(row["failed"] and row["annotation"] == "negative" for row in rows)
    for route in ROUTES:
        summary[route] = {key: sum(row[route][key] for row in successful if row["annotation"] == "visible")
                          for key in ("char_errors", "reference_chars", "word_errors", "reference_words")}
        summary[route]["exact_positives"] = sum(row[route]["exact"] for row in successful if row["annotation"] == "visible")
        summary[route]["negative_evaluated_cases"] = 0 if route == "oracle_recognizer" else sum(row["annotation"] == "negative" for row in successful)
        summary[route]["negative_false_positives"] = None if route == "oracle_recognizer" else sum(row[route]["negative_false_positive"] for row in successful)
    report["summary"] = summary
    output = quality.local_path(output)
    with output.open("x", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    prepare_parser = commands.add_parser("prepare", help="Freeze local ROI/oracle image jobs; no backend calls.")
    prepare_parser.add_argument("--manifest", type=Path, required=True)
    prepare_parser.add_argument("--annotations", type=Path, required=True)
    prepare_parser.add_argument("--output", type=Path, required=True)
    score_parser = commands.add_parser("score", help="Score offline backend artifacts; numeric output only.")
    score_parser.add_argument("--manifest", type=Path, required=True)
    score_parser.add_argument("--annotations", type=Path, required=True)
    score_parser.add_argument("--bundle", type=Path, required=True)
    score_parser.add_argument("--predictions", type=Path, required=True)
    score_parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        result = prepare(args.manifest, args.annotations, args.output) if args.command == "prepare" else score(args.manifest, args.annotations, args.bundle, args.predictions, args.output)
        print(json.dumps(result))
    except (quality.QualityError, OSError, ValueError, KeyError, TypeError):
        print(json.dumps({"error": "invalid_or_unavailable_probe_artifact"}))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
