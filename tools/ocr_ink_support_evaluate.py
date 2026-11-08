"""Offline geometric diagnostic of frozen independent ink support; no inference.

Sample centers are integer indices. The uncertainty band is fixed before any
prediction is loaded. Neither geometric metric establishes cubic pixel retention.
"""
import argparse
import json
import math
from pathlib import Path
import sys

import ocr_ink_support_audit as audit
import subtitle_quality as quality
import text_detector_probe as stage

EPSILON = 1e-6
ROOT = Path(__file__).resolve().parents[1]
AUDIT = ROOT / "build/ocr-ink-audit"
STAGE = ROOT / "build/detector-probe"
RUN = ROOT / "build/ocr-candidates/ppocrv5/runs/final-20261031"
FROZEN_CONFIG_SHA256 = "a7e061f0ad0b35e9db1d712a313ffd20a100ba6d2fd512a21e96a9d45e81a3ee"


def require(condition):
    if not condition:
        raise ValueError("invalid_or_unbound_audit_artifact")


def load(path):
    return json.loads(quality.bounded_bytes(path, 4 * 1024 * 1024).decode("utf-8-sig"))


def verify(path, digest):
    require(audit.sha(path) == digest)


def validate_transform(matrix, size):
    require(isinstance(matrix, list) and len(matrix) == 3
            and all(isinstance(row, list) and len(row) == 3 for row in matrix))
    require(all(type(v) in (int, float) and math.isfinite(v) for row in matrix for v in row))
    require(isinstance(size, list) and len(size) == 2
            and all(type(v) is int and 0 < v <= 1920 for v in size))
    a, b, c = matrix
    determinant = (a[0] * (b[1]*c[2]-b[2]*c[1]) - a[1]*(b[0]*c[2]-b[2]*c[0])
                   + a[2]*(b[0]*c[1]-b[1]*c[0]))
    require(math.isfinite(determinant) and determinant != 0)


def project(matrix, x, y):
    denominator = matrix[2][0]*x + matrix[2][1]*y + matrix[2][2]
    if not math.isfinite(denominator) or denominator == 0:
        return None
    u = (matrix[0][0]*x + matrix[0][1]*y + matrix[0][2]) / denominator
    v = (matrix[1][0]*x + matrix[1][1]*y + matrix[1][2]) / denominator
    return (u, v, denominator) if math.isfinite(u) and math.isfinite(v) else None


def classify(points, bounds):
    """Return nominal inclusion and one disjoint uncertainty classification.

    A point definitely outside any boundary makes the entire cell definitely
    outside, even when another corner is boundary-uncertain.
    """
    if any(point is None for point in points):
        return False, "invalid"
    if not (all(point[2] > 0 for point in points) or all(point[2] < 0 for point in points)):
        return False, "invalid"
    low_x, low_y, high_x, high_y = bounds
    distances = [distance for u, v, _ in points
                 for distance in (u-low_x, v-low_y, high_x-u, high_y-v)]
    nominal = all(distance >= 0 for distance in distances)
    if any(distance < -EPSILON for distance in distances):
        return nominal, "definite_outside"
    if any(distance <= EPSILON for distance in distances):
        return nominal, "boundary_uncertain"
    return nominal, "definite_inside"


def coverage(mask, matrix, size, roi):
    validate_transform(matrix, size)
    require(len(mask) == 1920*1080 and not (set(mask)-{0, 1}) and mask.count(1) > 0)
    result = {}
    for metric in ("support_center", "support_cell"):
        result[metric] = dict.fromkeys(("total", "nominal_included", "nominal_outside",
                                       "definite_inside", "definite_outside", "boundary_uncertain", "invalid"), 0)
    width, height = size
    for index, value in enumerate(mask):
        if not value:
            continue
        x, y = index % 1920 - roi[0], index // 1920 - roi[1]
        center = project(matrix, x, y)
        corners = [project(matrix, x+dx, y+dy) for dx, dy in
                   ((-.5, -.5), (.5, -.5), (.5, .5), (-.5, .5))]
        for metric, points, bounds in (
                ("support_center", [center], (0, 0, width-1, height-1)),
                ("support_cell", [center, *corners], (-.5, -.5, width-.5, height-.5))):
            nominal, state = classify(points, bounds)
            counts = result[metric]
            counts["total"] += 1
            counts[state] += 1
            counts["nominal_included"] += nominal
            counts["nominal_outside"] += not nominal and state != "invalid"
    return result


def frozen_association(expected, detected):
    """Replay stage's unchanged deterministic IoU matching, never support fitting."""
    owners = {}

    def augment(reference_index, seen):
        for detection_index, candidate in enumerate(detected):
            if detection_index in seen or stage.iou(expected[reference_index], candidate) < stage.IOU_THRESHOLD:
                continue
            seen.add(detection_index)
            if detection_index not in owners or augment(owners[detection_index], seen):
                owners[detection_index] = reference_index
                return True
        return False

    for index in range(len(expected)):
        augment(index, set())
    return {reference: detection for detection, reference in owners.items()}


def saved_geometry(prediction, selected):
    """Missing/invalid saved geometry is unavailable, never recalculated."""
    try:
        require(len(prediction["crop_transforms"]) == len(prediction["detected_boxes"]))
        raw = prediction["selected_candidate_indices"][selected]
        polygon = prediction["raw_polygons"][raw]
        transform = prediction["crop_transforms"][selected]
        validate_transform(transform["original_to_crop"], transform["crop_size"])
        require(len(polygon) == 4)
        width, height = transform["crop_size"]
        for point, target in zip(polygon, ((0, 0), (width, 0), (width, height), (0, height))):
            require(isinstance(point, list) and len(point) == 2
                    and all(type(v) in (int, float) and math.isfinite(v) for v in point))
            mapped = project(transform["original_to_crop"], *point)
            require(mapped is not None and all(abs(mapped[i]-target[i]) < EPSILON for i in (0, 1)))
        return raw, polygon, transform
    except (ValueError, KeyError, TypeError, IndexError, OverflowError):
        return None


def evaluate():
    freeze_path = AUDIT / "support-freeze.json"
    frozen = load(freeze_path)
    require(frozen["model_artifacts_accessed"] is False and frozen["primary_line_count"] == 4)
    for binding in frozen["source_and_tool_bindings"]:
        verify(audit.bound_path(ROOT, binding["path"]), binding["sha256"])
    for binding in frozen["artifacts"]:
        verify(audit.bound_path(AUDIT, binding["path"]), binding["sha256"])
    support = load(AUDIT / "support-manifest.json")
    require(support["width"] == 1920 and support["height"] == 1080
            and support["coordinate_space"] == "original_full_frame_integer_array_indices"
            and support["predictions_accessed"] is False)
    # The stage scorer verifies source/reference/job hashes, pinned control,
    # annotations and ordering. Use its numeric output, never emit any text.
    manifest, manifest_hash = quality.load_manifest(STAGE / "stage-manifest.json")
    annotations_path = STAGE / "stage-annotations.json"
    annotations = stage.annotation_rows(manifest, load(annotations_path))
    bundle_path = STAGE / "coordinator-jobs/jobs.json"
    bundle = load(bundle_path)
    predictions_path = RUN / "exposed-predictions.json"
    predictions = load(predictions_path)
    config_path = RUN / "config.json"
    config = load(config_path)
    provenance = predictions["provenance"]
    require(provenance["frozen_config_sha256"] == FROZEN_CONFIG_SHA256)
    verify(config_path, provenance["frozen_config_sha256"])
    for path, digest in config["source_hashes"].items():
        verify(audit.bound_path(ROOT, path), digest)
    require(config["policy"]["crop"] == "original_ROI_perspective_border_replicate_cubic_no_orientation_rotation")
    require(config["model_hashes"]["ch_PP-OCRv5_det_mobile.onnx"] == provenance["detector_artifact_sha256"]
            and config["model_hashes"]["en_PP-OCRv5_rec_mobile.onnx"] == provenance["recognizer_artifact_sha256"]
            and config["source_hashes"]["tools/ocr_candidate_backend.py"] == provenance["adapter_sha256"])
    require(predictions["bundle_sha256"] == audit.sha(bundle_path)
            and bundle["manifest_sha256"] == manifest_hash
            and bundle["annotations_sha256"] == audit.sha(annotations_path)
            and bundle["roi_size"] == manifest["roi"][2:] == support["roi"][2:]
            and manifest["roi"] == support["roi"])
    require(bundle["schema_version"] == predictions["schema_version"] == 1
            and bundle["normalization"] == quality.NORMALIZATION
            and bundle["iou_threshold"] == stage.IOU_THRESHOLD)
    # Bind the already completed numeric stage result as an independent saved
    # cross-reference; it is not inference execution attestation.
    prior_report_path = RUN / "coordinator-exposed-numeric-report.json"
    prior_report = load(prior_report_path)
    require(prior_report["predictions_sha256"] == audit.sha(predictions_path)
            and prior_report["bundle_sha256"] == audit.sha(bundle_path)
            and prior_report["manifest_sha256"] == manifest_hash
            and prior_report["provenance"] == provenance)
    require(bundle["tool_sha256"] == audit.sha(Path(stage.__file__))
            and bundle["quality_helper_sha256"] == audit.sha(Path(quality.__file__)))
    require(len(predictions["cases"]) == len(bundle["jobs"]) == len(manifest["cases"]))
    _, pinned = quality.pinned_engine()
    require(provenance["tesseract_engine_sha256"] == pinned["engine_sha256"]
            and provenance["tesseract_model_sha256"] == pinned["model_sha256"])
    records = {}
    for index, (case, job, prediction) in enumerate(zip(manifest["cases"], bundle["jobs"], predictions["cases"])):
        require(job["index"] == prediction["index"] == index and prediction["status"] == "ok")
        for image in [job["roi"], *job["oracle_images"]]:
            verify(audit.bound_path(bundle_path.parent, image["path"]), image["sha256"])
        require(job["expected_boxes"] == annotations[case["id"]]
                and prediction["input_sha256"] == job["roi"]["sha256"]
                and prediction["original_dimensions"] == manifest["roi"][2:])
        numeric = stage.score_case(case["_reference"], case["annotation"], job["expected_boxes"],
                                   prediction, *manifest["roi"][2:])
        records[case["id"]] = (case, job, prediction, numeric)
    rows = []
    secondary = []
    for line in support["lines"]:
        if not line["primary"]:
            secondary.append({"id": line["id"], "line_index": line["line_index"], "available": False,
                              "reason": "no_frozen_stage_prediction_or_line_association"})
            continue
        case, job, prediction, numeric = records[line["id"]]
        require(case["image_sha256"] == line["source_image_sha256"]
                and case["reference_sha256"] == line["reference_sha256"])
        matches = frozen_association(job["expected_boxes"], prediction["detected_boxes"])
        row = {"id": line["id"], "line_index": line["line_index"], "case_index": prediction["index"],
               "available": False}
        if line["line_index"] not in matches:
            row["reason"] = "no_frozen_stage_match"
            rows.append(row)
            continue
        selected = matches[line["line_index"]]
        geometry = saved_geometry(prediction, selected)
        if geometry is None:
            row["reason"] = "missing_or_invalid_saved_transform_or_polygon"
            rows.append(row)
            continue
        raw, polygon, transform = geometry
        mask_path = audit.bound_path(AUDIT, line["mask_path"])
        verify(mask_path, line["mask_sha256"])
        mask = mask_path.read_bytes()
        target = job["expected_boxes"][line["line_index"]]
        contained = any(b[0] <= target[0] and b[1] <= target[1]
                        and b[0]+b[2] >= target[0]+target[2] and b[1]+b[3] >= target[1]+target[3]
                        for b in prediction["detected_boxes"])
        row.update({"available": True, "selected_detection_index": selected, "raw_candidate_index": raw,
                    "strict_reference_rectangle_contained": contained,
                    "support_statistics": audit.support_stats(mask, 1920, 1080, manifest["roi"]),
                    "transform_coordinate_space": "original_roi_integer_sample_centers",
                    "saved_polygon_roi": polygon, "saved_transform": transform,
                    "coverage": coverage(mask, transform["original_to_crop"], transform["crop_size"], manifest["roi"]),
                    "case_text_results": {route: numeric[route] for route in stage.ROUTES},
                    "associated_line_text_results": {
                        route: quality.measure(quality.normalize(case["_reference"]).splitlines()[line["line_index"]],
                                               prediction[route][line["line_index"] if route == "oracle_recognizer" else selected])
                        for route in stage.ROUTES}})
        rows.append(row)
    require(len(rows) == 4 and len(secondary) == 10)
    return {"schema_version": 1, "evidence": "exposed_saved_output_geometric_support_diagnostic",
            "boundary_uncertainty_output_pixels": EPSILON,
            "association": "replay_frozen_stage_deterministic_iou_0.5_matching_no_support_rematch",
            "provenance_verification": "hash_bound_saved_artifacts_not_execution_attestation",
            "bindings": {"support_freeze_sha256": audit.sha(freeze_path), "predictions_sha256": audit.sha(predictions_path),
                         "config_sha256": audit.sha(config_path), "bundle_sha256": audit.sha(bundle_path),
                         "prior_numeric_report_sha256": audit.sha(prior_report_path),
                         "evaluator_sha256": audit.sha(Path(__file__))},
            "primary_lines": rows, "secondary_lines": secondary,
            "limitations": ["geometry_does_not_prove_cubic_sample_contribution_or_intensity_retention",
                            "strict_rectangle_gate_unchanged", "no_new_inference", "no_crop_margin_selected"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        output = args.output.resolve()
        require(output.is_relative_to(AUDIT.resolve()))
        report = evaluate()
        with output.open("x", encoding="utf-8") as stream:
            json.dump(report, stream, indent=2)
            stream.write("\n")
        print(json.dumps({"primary_lines": len(report["primary_lines"]), "available_primary_lines":
                          sum(row["available"] for row in report["primary_lines"]),
                          "report_sha256": audit.sha(output)}))
    except (OSError, ValueError, KeyError, TypeError, IndexError, quality.QualityError):
        print(json.dumps({"error": "invalid_or_unavailable_audit_artifact"}))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
