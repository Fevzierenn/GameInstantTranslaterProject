"""Synthetic artifact tests only; no engine, inference, capture or reference output."""

import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import ocr_candidate_retention_probe as p


def telemetry(index=0, status="ok"):
    return {"index": index, "status": status, "elapsed_seconds": 1.0,
            "peak_job_committed_bytes": 1024, "cleanup_verified": True,
            "assigned_before_resume": True, "limit_notification_codes": [],
            "active_process_observation_overflow": False, "worker_exit_code": 0,
            "worker_exited_before_cleanup": True, "total_job_processes": 2,
            "peak_private_job_pid_count": 2, "peak_observed_active_processes": 2,
            "memory_limit_bytes": 512 * 1024 * 1024, "active_process_limit": 2}


def observation(digest, text="fixture"):
    return {"index": 0, "status": "ok", "input_sha256": digest,
            "raw_detected_boxes": [[0, 0, 2, 2]], "detected_boxes": [[0, 0, 2, 2]],
            "raw_candidate_count": 1, "filtered_candidate_count": 0,
            "selected_candidate_indices": [0], "raw_detector_scores": [0.1],
            "detector_scores": [0.1], "oracle_recognizer": [],
            "detected_recognizer": [text], "detected_tesseract": [text]}


class RetentionTests(unittest.TestCase):
    def setUp(self):
        (ROOT / "build").mkdir(exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(prefix="retention-test-", dir=ROOT / "build")
        self.addCleanup(self.temp.cleanup)
        self.directory = Path(self.temp.name)
        self.config_path = self.directory / "config.json"
        self.config_path.write_text("{}", encoding="utf-8")
        self.config = {"model_hashes": {"ch_PP-OCRv5_det_mobile.onnx": "det", "en_PP-OCRv5_rec_mobile.onnx": "rec"},
                       "source_hashes": {"tools/ocr_candidate_backend.py": "adapter"}}
        for mock in (patch.object(p, "FINAL_CONFIG_SHA256", p.q.sha256(self.config_path)),
                     patch.object(p, "validate_backend_config", return_value=self.config),
                     patch.object(p.q, "pinned_engine", return_value=(None, {"engine_sha256": "engine", "model_sha256": "model"}))):
            mock.start()
            self.addCleanup(mock.stop)
        self.image = self.directory / "fixture.pgm"
        self.image.write_bytes(b"P5\n2 2\n255\n\x00\x01\x02\x03")
        self.reference = self.directory / "reference.txt"
        self.reference.write_bytes(b"fixture")
        self.freeze = self.directory / "freeze.json"
        self.write(self.freeze, {"image_sha256": p.q.sha256(self.image), "reference_sha256": p.q.sha256(self.reference)})
        self.spec = {"label": "fixture", "category": "synthetic", "kind": "frozen_pgm",
                     "path": str(self.freeze), "image": str(self.image), "reference": str(self.reference)}
        self.output = self.directory / "prepared"

    def write(self, path, value):
        path.write_text(json.dumps(value), encoding="utf-8")

    def prepare(self, specs=None):
        p.prepare(specs or [self.spec], self.config_path, self.output)
        return self.output / "preparation.json"

    def predictions(self, preparation, rows=None, resources=None):
        prepared = p.read_json(preparation)
        bundle = prepared["bundles"][0]
        value = {"schema_version": 1, "bundle_sha256": bundle["sha256"],
                 "provenance": {"detector_artifact_sha256": "det", "recognizer_artifact_sha256": "rec",
                                "adapter_sha256": "adapter", "frozen_config_sha256": p.FINAL_CONFIG_SHA256,
                                "tesseract_engine_sha256": "engine", "tesseract_model_sha256": "model"},
                 "cases": rows if rows is not None else [observation(p.q.sha256(self.image))],
                 "job_telemetry": resources if resources is not None else [telemetry()]}
        path = self.directory / "predictions.json"
        self.write(path, value)
        return path

    def test_prepare_deduplicates_and_inspect_checks_reference_free_jobs(self):
        path = self.prepare([self.spec, {**self.spec, "label": "duplicate"}])
        prepared, _, _ = p.validate_preparation(path)
        self.assertEqual(len(prepared["unique_cases"]), 1)
        self.assertEqual(len(prepared["occurrences"]), 2)
        bundle = p.read_json(p.q.local_path(prepared["bundles"][0]["path"]))
        self.assertEqual(set(bundle["jobs"][0]), {"index", "roi", "oracle_images"})
        self.assertEqual(bundle["jobs"][0]["oracle_images"], [])

    def test_score_exact_and_no_text_in_report(self):
        path = self.prepare()
        result = p.score(path, [self.predictions(path)], self.directory / "report.json")
        self.assertEqual(result["routes"]["detected_recognizer"]["exact"], 1)
        report = p.read_json(self.directory / "report.json")
        self.assertNotIn("reference", report)
        self.assertIsNone(result["geometry_evaluation"])
        self.assertIsNone(result["oracle_evaluation"])

    def test_missing_row_is_failed_and_reference_denominator_preserved(self):
        path = self.prepare()
        result = p.score(path, [self.predictions(path, rows=[])], self.directory / "report.json")
        route = result["routes"]["detected_recognizer"]
        self.assertEqual((route["failures"], route["missing_observations"], route["exact"]), (1, 1, 0))
        self.assertEqual(route["total_reference_chars"], 7)
        self.assertIsNone(route["cer_on_successful_positives"])

    def test_every_failure_status_is_unscored(self):
        for status in p.stage.STATUSES[1:]:
            with self.subTest(status=status):
                rows = [{"failed": True, "status": status, "unscored_reference_chars": 7, "unscored_reference_words": 1}]
                result = p.summarize([{"annotation": "visible"}], rows)
                self.assertEqual(result["failure_statuses"][status], 1)
                self.assertEqual((result["exact"], result["total_reference_chars"]), (0, 7))

    def test_missing_row_retains_resource_failure_status(self):
        path = self.prepare()
        result = p.score(path, [self.predictions(path, rows=[], resources=[telemetry(status="resource_limit")])],
                         self.directory / "report.json")
        route = result["routes"]["detected_recognizer"]
        self.assertEqual(route["failure_statuses"]["resource_limit"], 1)
        self.assertEqual(route["missing_observations"], 1)

    def test_failed_negative_is_not_correct_empty(self):
        result = p.summarize([{"annotation": "negative"}], [{"failed": True, "status": "timeout",
                             "unscored_reference_chars": 0, "unscored_reference_words": 0}])
        self.assertEqual((result["negative_samples"], result["scored_negatives"], result["failures"]), (1, 0, 1))

    def test_previously_exact_failure_counts_as_retention_regression(self):
        original = p.load_group
        def historically_exact(spec):
            metadata, rows = original(spec)
            for row in rows:
                row["prior_exact"] = True
            return metadata, rows
        with patch.object(p, "load_group", side_effect=historically_exact):
            path = self.prepare([self.spec, {**self.spec, "label": "duplicate"}])
            predictions = self.predictions(path, rows=[{"index": 0, "status": "timeout"}],
                                           resources=[telemetry(status="timeout")])
            result = p.score(path, [predictions], self.directory / "report.json")
        self.assertEqual(result["prior_status"]["regressed_occurrences"]["detected_recognizer"], 2)
        self.assertEqual(result["prior_status"]["regressed_unique_cases"]["detected_recognizer"], 1)

    def test_dedup_keeps_original_reference_byte_identity(self):
        other_reference = self.directory / "equivalent.txt"
        other_reference.write_bytes(b"fixture\r\n")
        other_freeze = self.directory / "equivalent-freeze.json"
        self.write(other_freeze, {"image_sha256": p.q.sha256(self.image),
                                 "reference_sha256": p.q.sha256(other_reference)})
        other = {**self.spec, "label": "equivalent", "path": str(other_freeze), "reference": str(other_reference)}
        path = self.prepare([self.spec, other])
        prepared, _, _ = p.validate_preparation(path)
        self.assertEqual(len(prepared["unique_cases"]), 2)
        self.assertEqual(prepared["unique_cases"][0]["normalized_reference_sha256"],
                         prepared["unique_cases"][1]["normalized_reference_sha256"])

    def test_bundle_tamper_rejected_before_scoring(self):
        path = self.prepare()
        prepared = p.read_json(path)
        bundle_path = p.q.local_path(prepared["bundles"][0]["path"])
        bundle = p.read_json(bundle_path)
        bundle["jobs"][0]["oracle_images"] = [{"path": "forbidden"}]
        self.write(bundle_path, bundle)
        prepared["bundles"][0]["sha256"] = p.q.sha256(bundle_path)
        self.write(path, prepared)
        with self.assertRaises(p.q.QualityError):
            p.validate_preparation(path)

    def test_source_or_reference_tamper_rejected(self):
        path = self.prepare()
        self.reference.write_bytes(b"different")
        with self.assertRaises(p.q.QualityError):
            p.validate_preparation(path)

    def test_telemetry_success_rejects_broken_containment_claims(self):
        for key, value in (("cleanup_verified", False), ("assigned_before_resume", False),
                           ("worker_exit_code", 1), ("worker_exited_before_cleanup", False),
                           ("peak_private_job_pid_count", 0), ("peak_observed_active_processes", 3),
                           ("total_job_processes", 0), ("total_job_processes", True),
                           ("total_job_processes", 3.0), ("peak_job_committed_bytes", 512 * 1024 * 1024 + 1),
                           ("limit_notification_codes", [1]), ("active_process_observation_overflow", True),
                           ("elapsed_seconds", float("nan")), ("index", True)):
            with self.subTest(field=key), self.assertRaises(p.q.QualityError):
                p.validate_telemetry({**telemetry(), key: value}, 0, {"status": "ok"})

    def test_sequential_descendants_may_raise_cumulative_total_above_active_limit(self):
        p.validate_telemetry({**telemetry(), "total_job_processes": 3}, 0, {"status": "ok"})
        with self.assertRaises(p.q.QualityError):
            p.validate_telemetry({**telemetry(), "total_job_processes": 3,
                                  "peak_observed_active_processes": 3}, 0, {"status": "ok"})

    def test_status_mismatch_rejected_but_adapter_parse_failure_allowed(self):
        with self.assertRaises(p.q.QualityError):
            p.validate_telemetry(telemetry(status="resource_limit"), 0, {"status": "timeout"})
        p.validate_telemetry(telemetry(), 0, {"status": "backend_error"})

    def test_candidate_order_and_oracle_inference_rejected(self):
        original = observation(p.q.sha256(self.image))
        for changes in ({"selected_candidate_indices": [1]}, {"oracle_recognizer": ["fixture"]},
                        {"raw_detector_scores": [0.2]}, {"input_sha256": "changed"},
                        {"detected_recognizer": []}):
            with self.subTest(fields=list(changes)), self.assertRaises(p.q.QualityError):
                p.validate_text_row({**original, **changes}, {"index": 0, "roi": {"sha256": p.q.sha256(self.image)}}, [2, 2])

    def test_historical_prior_requires_case_and_manifest_identity(self):
        case = {"id": "opaque", "annotation": "visible", "split": "development", "exposure": "previously_exposed",
                "_image": self.image, "image_sha256": p.q.sha256(self.image), "reference_path": str(self.reference),
                "reference_sha256": p.q.sha256(self.reference), "_reference": "fixture"}
        manifest = {"cases": [case], "roi": [0, 0, 2, 2]}
        historical = self.directory / "historical.json"
        numeric = {"index": 0, "input_sha256": p.q.sha256(self.image), "exact": True}
        spec = {**self.spec, "kind": "manifest", "historical_metrics": str(historical)}
        with patch.object(p.q, "load_manifest", return_value=(manifest, "manifest")), patch.object(p.q, "raw_pgm", return_value=self.image.read_bytes()):
            self.write(historical, {"provenance": {"manifest_sha256": "manifest"}, "numeric_rows": {"prepared": [numeric]}})
            _, rows = p.load_group(spec)
            self.assertIs(rows[0]["prior_exact"], True)
            for bad in ({**numeric, "index": 1}, {**numeric, "input_sha256": "changed"}, {**numeric, "exact": 1}):
                self.write(historical, {"provenance": {"manifest_sha256": "manifest"}, "numeric_rows": {"prepared": [bad]}})
                with self.assertRaises(p.q.QualityError):
                    p.load_group(spec)


if __name__ == "__main__":
    unittest.main()
