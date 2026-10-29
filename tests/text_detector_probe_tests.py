"""Fake artifact backend only: no installed engine, ML, media, capture or network."""

import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import text_detector_probe as probe


def prediction(boxes, oracle, detected):
    return {"status": "ok", "detected_boxes": boxes, "detector_scores": [0.1] * len(boxes),
            "raw_candidate_count": len(boxes), "filtered_candidate_count": 0,
            "raw_detected_boxes": boxes, "raw_detector_scores": [0.1] * len(boxes),
            "selected_candidate_indices": list(range(len(boxes))),
            "oracle_recognizer": oracle, "detected_tesseract": detected,
            "detected_recognizer": detected}


class StageTests(unittest.TestCase):
    def test_low_score_real_text_is_scored_without_confidence_rejection(self):
        row = probe.score_case("Alpha", "visible", [[0, 0, 50, 10]],
                               prediction([[0, 0, 50, 10]], ["Alpha"], ["Alpha"]), 100, 20)
        self.assertEqual(row["matched_lines"], 1)
        self.assertTrue(row["detected_recognizer"]["exact"])
        self.assertEqual(row["detector_scores_uncalibrated"], [0.1])

    def test_iou_match_does_not_prove_complete_coverage(self):
        row = probe.score_case("Alpha", "visible", [[0, 0, 50, 10]],
                               prediction([[0, 0, 30, 10]], ["Alpha"], ["Al"]), 100, 20)
        self.assertEqual(row["matched_lines"], 1)
        self.assertEqual(row["fully_contained_reference_lines"], 0)
        self.assertFalse(row["detected_recognizer"]["exact"])
        self.assertTrue(row["oracle_recognizer"]["exact"])

    def test_unmatched_text_is_not_discarded_from_recognition(self):
        row = probe.score_case("Alpha", "visible", [[0, 0, 50, 10]],
                               prediction([[0, 0, 50, 10], [60, 0, 20, 10]], ["Alpha"], ["Alpha", "extra"]), 100, 20)
        self.assertEqual(row["unmatched_detections"], 1)
        self.assertFalse(row["detected_recognizer"]["exact"])
        self.assertGreater(row["detected_recognizer"]["char_errors"], 0)

    def test_negative_detection_and_ocr_false_positive_are_separate(self):
        row = probe.score_case("", "negative", [], prediction([[0, 0, 10, 10]], [], [""]), 20, 20)
        self.assertTrue(row["negative_detection"])
        self.assertFalse(row["detected_recognizer"]["negative_false_positive"])
        self.assertFalse(row["oracle_recognizer"]["evaluated"])
        self.assertNotIn("exact", row["oracle_recognizer"])

    def test_one_to_one_match_does_not_double_count(self):
        self.assertEqual(probe.line_matches([[0, 0, 10, 10]], [[0, 0, 10, 10]] * 2), 1)
        self.assertEqual(probe.line_matches([[0, 0, 10, 10]] * 2, [[0, 0, 10, 10]]), 1)

    def test_malformed_or_missing_output_never_becomes_correct_negative(self):
        for value in ({}, prediction([[0, 0, 21, 10]], [], [""]),
                      prediction([[0, 0, 10, 10]], [], [])):
            with self.assertRaises(probe.quality.QualityError):
                probe.score_case("", "negative", [], value, 20, 20)

    def test_filtered_count_is_preserved(self):
        value = prediction([], [], [])
        value.update(raw_candidate_count=2, filtered_candidate_count=2)
        value.update(raw_detected_boxes=[[0, 0, 5, 5], [5, 0, 5, 5]], raw_detector_scores=[0.1, 0.1])
        row = probe.score_case("", "negative", [], value, 20, 20)
        self.assertEqual(row["filtered_candidate_count"], 2)
        value["filtered_candidate_count"] = 1
        with self.assertRaises(probe.quality.QualityError):
            probe.score_case("", "negative", [], value, 20, 20)

    def test_order_is_not_reference_repaired(self):
        row = probe.score_case("First\nSecond", "visible", [[0, 0, 10, 5], [0, 10, 10, 5]],
                               prediction([[0, 10, 10, 5], [0, 0, 10, 5]], ["First", "Second"], ["Second", "First"]), 20, 20)
        self.assertTrue(row["oracle_recognizer"]["exact"])
        self.assertFalse(row["detected_recognizer"]["exact"])

    def test_explicit_backend_failure_is_never_an_empty_observation(self):
        for status in probe.STATUSES[1:]:
            row = probe.score_case("Alpha", "visible", [[0, 0, 10, 5]], {"status": status}, 20, 20)
            self.assertTrue(row["failed"])
            self.assertEqual(row["unscored_reference_chars"], 5)
            self.assertNotIn("oracle_recognizer", row)
            self.assertNotIn("negative_detection", row)

    def test_internal_line_boundary_whitespace_is_not_removed(self):
        row = probe.score_case("Alpha\nBeta", "visible", [[0, 0, 10, 5], [0, 10, 10, 5]],
                               prediction([[0, 0, 10, 5], [0, 10, 10, 5]], ["Alpha ", "Beta"], ["Alpha ", "Beta"]), 20, 20)
        self.assertFalse(row["oracle_recognizer"]["exact"])
        self.assertEqual(row["oracle_recognizer"]["char_errors"], 1)

    def test_unavailable_native_detector_scores_remain_null(self):
        value = prediction([[0, 0, 10, 5]], ["Alpha"], ["Alpha"])
        value.update(detector_scores=None, raw_detector_scores=None)
        row = probe.score_case("Alpha", "visible", [[0, 0, 10, 5]], value, 20, 20)
        self.assertIsNone(row["detector_scores_uncalibrated"])
        self.assertIsNone(row["raw_detector_scores_uncalibrated"])

    def test_combined_text_limit_is_checked_before_edit_distance(self):
        long_line = "x" * (probe.quality.MAX_TEXT // 2)
        value = prediction([[0, 0, 10, 5], [0, 10, 10, 5]], [long_line, long_line], ["", ""])
        with patch.object(probe.quality, "measure", side_effect=AssertionError("distance must not run")):
            with self.assertRaises(probe.quality.QualityError):
                probe.score_case("A\nB", "visible", [[0, 0, 10, 5], [0, 10, 10, 5]], value, 20, 20)


class ArtifactTests(unittest.TestCase):
    def setUp(self):
        (ROOT / "build").mkdir(exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="detector-probe-test-")
        self.directory = Path(self.temp.name)
        image = self.directory / "fake.bmp"
        pixels = bytes([127, 127, 127, 255]) * (1920 * 1080)
        header = b"BM" + struct.pack("<IHHI", 54 + len(pixels), 0, 0, 54)
        header += struct.pack("<IiiHHIIiiII", 40, 1920, 1080, 1, 32, 0, len(pixels), 0, 0, 0, 0)
        image.write_bytes(header + pixels)
        reference = self.directory / "fake.txt"
        reference.write_text("Alpha", encoding="utf-8")
        self.manifest = self.directory / "manifest.json"
        manifest = {"schema_version": 1, "frozen_at": "2026-10-30T00:00:00Z",
                    "normalization": probe.quality.NORMALIZATION, "roi": [0, 0, 100, 20],
                    "cases": [{"id": "fake", "scene_id": "fake", "split": "development",
                               "exposure": "previously_exposed", "evidence": "synthetic", "annotation": "visible",
                               "strata": ["one_line"], "timing": None, "image_path": image.name,
                               "image_sha256": probe.quality.sha256(image), "reference_path": reference.name,
                               "reference_sha256": probe.quality.sha256(reference)}]}
        self.manifest.write_text(json.dumps(manifest), encoding="utf-8")
        self.annotations = self.directory / "annotations.json"
        self.annotations.write_text(json.dumps({"schema_version": 1, "frozen_at": "2026-10-30T00:00:00Z",
            "coordinate_space": "roi_xywh", "source": "independent_geometry",
            "manifest_sha256": probe.quality.sha256(self.manifest),
            "cases": [{"id": "fake", "line_boxes": [[0, 0, 50, 10]]}]}), encoding="utf-8")
        self.jobs = self.directory / "jobs"
        probe.prepare(self.manifest, self.annotations, self.jobs)
        self.bundle = self.jobs / "jobs.json"
        self.predictions = self.directory / "predictions.json"
        self.data = {"schema_version": 1, "bundle_sha256": probe.quality.sha256(self.bundle),
                     "provenance": {key: "a" * 64 for key in
                        ("detector_artifact_sha256", "recognizer_artifact_sha256", "adapter_sha256",
                         "tesseract_engine_sha256", "tesseract_model_sha256", "frozen_config_sha256")},
                     "cases": [{"index": 0, **prediction([[0, 0, 50, 10]], ["Alpha"], ["Alpha"])}]}

    def tearDown(self):
        self.temp.cleanup()

    def score(self):
        self.predictions.write_text(json.dumps(self.data), encoding="utf-8")
        with patch.object(probe.quality, "pinned_engine", return_value=(None, {"engine_sha256": "a" * 64, "model_sha256": "a" * 64})):
            return probe.score(self.manifest, self.annotations, self.bundle, self.predictions, self.directory / "report.json")

    def test_fake_backend_prepare_score_roundtrip_numeric_report(self):
        result = self.score()
        self.assertEqual(result["matched_lines"], 1)
        report = (self.directory / "report.json").read_text(encoding="utf-8")
        self.assertNotIn("Alpha", report)
        self.assertIn("adapter_claims_only_not_execution_attestation", report)

    def test_mutated_job_image_rejected(self):
        (self.jobs / "0000.roi.pgm").write_bytes(b"changed")
        with self.assertRaises(probe.quality.QualityError):
            self.score()

    def test_mutated_annotation_rejected(self):
        self.annotations.write_text("{}", encoding="utf-8")
        with self.assertRaises(probe.quality.QualityError):
            self.score()

    def test_wrong_engine_control_rejected(self):
        self.data["provenance"]["tesseract_engine_sha256"] = "b" * 64
        with self.assertRaises(probe.quality.QualityError):
            self.score()

    def test_missing_predictions_rejected(self):
        self.data["cases"] = []
        with self.assertRaises(probe.quality.QualityError):
            self.score()

    def test_failure_retained_in_total_positive_denominator(self):
        self.data["cases"] = [{"index": 0, "status": "timeout"}]
        result = self.score()
        self.assertEqual(result["positive_cases"], 1)
        self.assertEqual(result["failed_positive_cases"], 1)
        self.assertEqual(result["scored_cases"], 0)
        self.assertEqual(result["oracle_recognizer"]["exact_positives"], 0)
        self.assertEqual(result["unscored_reference_chars"], 5)
        self.assertEqual(result["failure_statuses"]["timeout"], 1)

    def test_non_hash_provenance_is_rejected_before_numeric_report(self):
        self.data["provenance"]["extra_text"] = "synthetic unwanted payload"
        with self.assertRaises(probe.quality.QualityError):
            self.score()
        self.assertFalse((self.directory / "report.json").exists())


if __name__ == "__main__":
    unittest.main()
