"""Controlled decoder-boundary fixtures; no ML imports, setup or inference."""

import hashlib
from contextlib import contextmanager
import copy
import importlib.util
import io
import json
from pathlib import Path
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import ocr_beam_candidate_backend as backend
import ocr_beam_candidate_bootstrap as bootstrap


class Array:
    dtype = "float32"
    ndim = 3
    shape = (1, 3, 3)
    flags = {"C_CONTIGUOUS": True}
    def __init__(self, rows=None):
        self.rows = rows or [[0, 1, 0], [1, 0, 0], [0, 1, 0]]
    def __getitem__(self, index):
        if index != 0:
            raise IndexError()
        return self.rows
    def tobytes(self, order):
        return b"controlled-feed"


class NP:
    ndarray = Array
    float32 = "float32"


@contextmanager
def host_subset_fixture():
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as folder:
        root = Path(folder)
        (root / "build").mkdir()
        native = root / "native"
        native.mkdir()
        (native / "MpOAV.dll").write_bytes(b"approved-fixture")
        records = []
        for name, company, trust in (("MpOAV.dll", "Microsoft Corporation", "existing_windows_defender"),
                                      ("com_antivirus.dll", "Kaspersky", "existing_third_party_kaspersky"),
                                      ("product_info.dll", "Kaspersky", "existing_third_party_kaspersky")):
            records.append({"path": (native / name).resolve().as_posix(), "sha256": hashlib.sha256(b"approved-fixture").hexdigest(),
                            "company": company, "trust_category": trust, "product": "fixture", "description": "fixture",
                            "file_version": "1", "signature_status": "Valid", "signature_type": "Authenticode",
                            "signer_subject": "fixture", "signer_issuer": "fixture", "signer_thumbprint": "fixture",
                            "signature_verified_utc": "2026-10-31T00:00:00+00:00"})
        parent = root / "build/parent.json"
        parent.write_text(json.dumps({"schema_version": 3, "files": records}), encoding="utf-8")
        report = root / "build/report.json"
        report.write_text('{"fixture": true}', encoding="utf-8")
        parent_hash, report_hash = backend.q.sha256(parent), backend.q.sha256(report)
        host = {"schema_version": 4, "policy": "beam_existing_mpoav_subset_v1", "parent_inventory_path": "build/parent.json",
                "parent_inventory_sha256": parent_hash, "files": [records[0]], "excluded_files": records[1:],
                "absence_evidence": {"prerequisite_report_path": "build/report.json", "prerequisite_report_sha256": report_hash,
                                     "excluded_paths": [{"path": record["path"], "errno": 2} for record in records[1:]],
                                     "checked_utc": "2026-11-12T00:00:00+00:00",
                                     "fresh_signature_verified_utc": "2026-11-12T00:00:01+00:00"}}
        with patch.object(bootstrap, "PROJECT_ROOT", root), patch.object(bootstrap, "PARENT_HOST_PATH", "build/parent.json"), \
                patch.object(bootstrap, "PARENT_HOST_SHA256", parent_hash), patch.object(bootstrap, "HOST_PREREQUISITE_SHA256", report_hash):
            yield root, host, report


@contextmanager
def revalidated_host_fixture():
    with host_subset_fixture() as (root, previous, _):
        parent_path = root / previous["parent_inventory_path"]
        historical = json.loads(parent_path.read_text())["files"]
        observed = root / "observed"
        observed.mkdir()
        metadata_keys = ("signature_status", "signature_type", "company", "product", "description",
                         "signer_subject", "signer_issuer", "signer_thumbprint", "file_version")
        rows = []
        for original in historical:
            name = Path(original["path"]).name
            path = Path(original["path"]) if name == "MpOAV.dll" else observed / name
            if name != "MpOAV.dll":
                path.write_bytes(("new-approved-" + name).encode("ascii"))
            metadata = {key: original[key] for key in metadata_keys}
            if name != "MpOAV.dll":
                metadata["file_version"] = "2"
            digest = backend.q.sha256(path)
            rows.append({"basename": name, "path": path.resolve().as_posix(), "bytes": path.stat().st_size,
                         "sha256_before": digest, "sha256_after": digest, "stable": True,
                         "eligible_for_exact_trust_request": True, "historical_record": original,
                         "metadata": metadata})
        origin_path = root / "build/origin.json"
        origin_path.write_text(json.dumps({"origin_paths": [row["path"] for row in rows if row["basename"] != "MpOAV.dll"]}), encoding="utf-8")
        comparison = {"records": rows, "all_identity_gates_pass": True, "checked_utc": "2026-11-12T00:00:00+00:00",
                      "historical_inventory_sha256": backend.q.sha256(parent_path),
                      "origin_report_sha256": backend.q.sha256(origin_path)}
        comparison_path = root / "build/comparison.json"
        comparison_path.write_text(json.dumps(comparison), encoding="utf-8")
        bindings = {"parent_inventory": ("build/parent.json", backend.q.sha256(parent_path)),
                    "origin_report": ("build/origin.json", backend.q.sha256(origin_path)),
                    "identity_comparison": ("build/comparison.json", backend.q.sha256(comparison_path))}
        for field in ("failed_discovery", "failed_config", "stop_summary"):
            path = root / ("build/" + field + ".json")
            path.write_text(json.dumps({"fixture": field}), encoding="utf-8")
            bindings[field] = (path.relative_to(root).as_posix(), backend.q.sha256(path))
        with patch.object(bootstrap, "HOST_REVALIDATION_BINDINGS", bindings):
            expected, _ = bootstrap.expected_revalidated_host_records()
            host = {"schema_version": 5, "policy": bootstrap.REVALIDATED_HOST_POLICY,
                    **bootstrap.revalidated_host_provenance(), "files": expected,
                    "fresh_signature_verified_utc": "2026-11-12T00:00:01+00:00"}
            yield root, host, bindings


class Greedy:
    character = ["blank", "x", " "]
    def __init__(self):
        self.seen = []
    def __call__(self, predictions, word_boxes, **kwargs):
        self.seen.append(predictions)
        return [("xx", .9)], []


class BeamBackendTests(unittest.TestCase):
    def test_revalidated_policy_accepts_only_the_saved_exact_three_records(self):
        with revalidated_host_fixture() as (_, host, _):
            self.assertEqual(bootstrap.checked_host_records(host), host["files"])
            backend.require_active_host_policy(host)
            for version in (3, 4):
                with self.assertRaises(backend.q.QualityError):
                    backend.require_active_host_policy({**host, "schema_version": version})
            for key, value in (("files", host["files"][:2]), ("files", host["files"] + host["files"][:1]),
                               ("files", [host["files"][0]] * 3), ("policy", "signer-wide")):
                changed = copy.deepcopy(host)
                changed[key] = value
                with self.assertRaises(bootstrap.OriginFailure):
                    bootstrap.checked_host_records(changed)

    def test_revalidated_policy_rejects_provenance_path_hash_and_signer_forgery(self):
        with revalidated_host_fixture() as (_, host, _):
            for key in bootstrap.revalidated_host_provenance():
                changed = copy.deepcopy(host)
                changed[key] = "forged"
                with self.assertRaises(bootstrap.OriginFailure):
                    bootstrap.checked_host_records(changed)
            for key in ("path", "sha256", "signer_thumbprint", "signer_subject", "company", "file_version"):
                changed = copy.deepcopy(host)
                changed["files"][1][key] = "forged"
                with self.assertRaises(bootstrap.OriginFailure):
                    bootstrap.checked_host_records(changed)

    def test_revalidated_policy_rejects_changed_linked_artifacts(self):
        with revalidated_host_fixture() as (root, host, bindings):
            for relative, _ in bindings.values():
                path = root / relative
                saved = path.read_bytes()
                path.write_bytes(b"{}")
                with self.assertRaises(bootstrap.OriginFailure):
                    bootstrap.checked_host_records(host)
                path.write_bytes(saved)

    def test_failed_configuration_is_hash_bound_without_becoming_parser_input(self):
        with revalidated_host_fixture() as (root, host, bindings):
            relative, _ = bindings["failed_config"]
            path = root / relative
            path.write_bytes(b"provenance-only" * 12000)
            revised = {**bindings, "failed_config": (relative, backend.q.sha256(path))}
            with patch.object(bootstrap, "HOST_REVALIDATION_BINDINGS", revised):
                host.update(bootstrap.revalidated_host_provenance())
                self.assertEqual(bootstrap.checked_host_records(host), host["files"])

    def test_revalidated_policy_rejects_absence_changed_bytes_and_unknown_origin(self):
        with revalidated_host_fixture() as (root, host, _):
            path = Path(host["files"][1]["path"])
            saved = path.read_bytes()
            path.write_bytes(b"drift")
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.checked_host_records(host)
            path.write_bytes(saved)
            path.unlink()
            with self.assertRaises(FileNotFoundError):
                bootstrap.checked_host_records(host)
            unknown = root / "observed/unknown.dll"
            unknown.write_bytes(b"unknown")
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.verified_file(unknown, {record["path"]: record["sha256"] for record in host["files"]})

    def test_revalidated_manifest_rechecks_after_signature_without_refresh(self):
        with revalidated_host_fixture() as (root, host, _):
            output = root / "build/revalidated.json"
            def drift(_records):
                Path(host["files"][1]["path"]).write_bytes(b"changed-during-signature")
            with patch.object(backend.q, "ROOT", root), \
                    patch.object(backend.q, "local_path", side_effect=lambda path: (root / path).resolve()), \
                    patch.object(backend, "_verify_host_signatures", side_effect=drift):
                with self.assertRaises(backend.q.QualityError):
                    backend.create_revalidated_host_manifest(output)
            self.assertFalse(output.exists())

    def test_revalidated_manifest_checks_signature_and_writes_exclusively(self):
        with revalidated_host_fixture() as (root, host, _):
            output = root / "build/revalidated.json"
            with patch.object(backend.q, "ROOT", root), \
                    patch.object(backend.q, "local_path", side_effect=lambda path: (root / path).resolve()), \
                    patch.object(backend, "_verify_host_signatures") as signature, \
                    patch.object(backend, "run_contained", side_effect=AssertionError("no setup")):
                result = backend.create_revalidated_host_manifest(output)
                signature.assert_called_once_with(host["files"])
                self.assertEqual(result["approved_records"], 3)
                self.assertEqual(json.loads(output.read_text())["files"], host["files"])
                with self.assertRaises(FileExistsError):
                    backend.create_revalidated_host_manifest(output)

    def test_freeze_host_validation_rechecks_bytes_after_current_signature(self):
        with revalidated_host_fixture() as (root, host, _):
            manifest = root / "build/manifest.json"
            manifest.write_text(json.dumps(host), encoding="utf-8")
            def drift(_records):
                Path(host["files"][2]["path"]).write_bytes(b"changed-during-freeze")
            with patch.object(backend, "_verify_host_signatures", side_effect=drift):
                with self.assertRaises(backend.q.QualityError):
                    backend.verify_host_inventory(manifest, check_signature=True)

    def test_revalidated_approval_binding_is_fixed(self):
        self.assertEqual(bootstrap.HOST_REVALIDATION_BINDINGS["identity_comparison"][1],
                         "0815fd2b0411409d0c19b27964d652393f5f5351f6b8ee4756e63e8322dfdaad")

    def test_host_subset_accepts_only_exact_parent_singleton_and_partition(self):
        with host_subset_fixture() as (_, host, _):
            self.assertEqual(bootstrap.checked_host_records(host), host["files"])
            for field, value in (("files", host["files"] + host["excluded_files"][:1]),
                                 ("excluded_files", host["excluded_files"][:1]),
                                 ("parent_inventory_sha256", "0" * 64), ("policy", "generic-subset")):
                changed = copy.deepcopy(host)
                changed[field] = value
                with self.assertRaises(bootstrap.OriginFailure):
                    bootstrap.checked_host_records(changed)
            changed = copy.deepcopy(host)
            changed["files"][0]["company"] = "forged"
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.checked_host_records(changed)

    def test_host_subset_rejects_present_excluded_changed_bytes_and_nonabsence_errors(self):
        with host_subset_fixture() as (_, host, _):
            missing = Path(host["excluded_files"][0]["path"])
            missing.write_bytes(b"returned")
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.checked_host_records(host)
            missing.unlink()
            original_stat = Path.stat
            def denied(path, *args, **kwargs):
                if str(path) == str(missing):
                    raise PermissionError(13, "fixture")
                return original_stat(path, *args, **kwargs)
            with patch.object(Path, "stat", denied):
                with self.assertRaises(PermissionError):
                    bootstrap.checked_host_records(host)
            Path(host["files"][0]["path"]).write_bytes(b"changed")
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.checked_host_records(host)

    def test_host_subset_rejects_changed_evidence_and_parent_manifest(self):
        with host_subset_fixture() as (root, host, report):
            changed = copy.deepcopy(host)
            changed["absence_evidence"]["excluded_paths"][0]["errno"] = 13
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.checked_host_records(changed)
            report.write_text("{}", encoding="utf-8")
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.checked_host_records(host)
            (root / "build/parent.json").write_text("{}", encoding="utf-8")
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.checked_host_records(host)

    def test_host_subset_constructor_verifies_signature_before_exclusive_write(self):
        with host_subset_fixture() as (root, host, report):
            output = root / "build/subset.json"
            with patch.object(backend.q, "ROOT", root), \
                    patch.object(backend.q, "local_path", side_effect=lambda path: (root / path).resolve()), \
                    patch.object(backend, "_verify_host_signatures") as signature, \
                    patch.object(backend, "run_contained", side_effect=AssertionError("no launch")), \
                    patch.object(backend, "static_recognizer_contract", side_effect=AssertionError("no model read")):
                result = backend.create_host_subset_manifest(output, report)
                self.assertEqual((result["approved_records"], result["absent_records"], result["image_calls"]), (1, 2, 0))
                signature.assert_called_once_with(host["files"])
                self.assertEqual(json.loads(output.read_text())["files"], host["files"])
                with self.assertRaises(FileExistsError):
                    backend.create_host_subset_manifest(output, report)

    def test_host_subset_trust_root_is_fixed(self):
        self.assertEqual(bootstrap.PARENT_HOST_SHA256, "722eb2995f34b8d7bf3f4b911febb172447a2c89d93b02fb94b6465aec06788c")
        self.assertEqual(bootstrap.HOST_PREREQUISITE_SHA256, "8ec560bdb17be523a704f99fc46d04b333de096525609bede79c8210e8cc75ad")

    def test_excluded_origins_cannot_reenter_the_import_inventory(self):
        with host_subset_fixture() as (_, host, _):
            backend.verify_host_import_exclusions(host, {host["files"][0]["path"]: "fixture"})
            for record in host["excluded_files"]:
                files = {record["path"]: record["sha256"]}
                with self.assertRaises(bootstrap.OriginFailure):
                    bootstrap.verify_host_exclusions(host, files)
                with self.assertRaises(backend.q.QualityError):
                    backend.verify_host_import_exclusions(host, files)

    def test_failed_fresh_signature_never_writes_subset_manifest(self):
        with host_subset_fixture() as (root, _, report):
            output = root / "build/rejected.json"
            with patch.object(backend.q, "ROOT", root), \
                    patch.object(backend.q, "local_path", side_effect=lambda path: (root / path).resolve()), \
                    patch.object(backend, "_verify_host_signatures", side_effect=backend.q.QualityError("fixture")):
                with self.assertRaises(backend.q.QualityError):
                    backend.create_host_subset_manifest(output, report)
            self.assertFalse(output.exists())

    def test_one_fake_model_feed_supplies_both_decoders(self):
        feed, predictions, original = Array(), Array(), Greedy()
        feed.ndim, feed.shape = 4, (1, 3, 48, 320)
        calls = []
        def model(value):
            calls.append(value)
            return predictions
        guard = backend.RecognitionSessionGuard(model, NP)
        processor = backend.BeamPostprocessor(original, NP, time.monotonic() + 5)
        lines, _ = processor(guard(feed))
        self.assertEqual(calls, [feed])
        self.assertEqual(original.seen, [predictions])
        self.assertEqual(lines, [("xx", None)])
        self.assertEqual(len(guard.records), 1)
        self.assertEqual(backend.greedy_control_hashes(processor.greedy_texts)["crop_sha256"],
                         [hashlib.sha256(b"xx").hexdigest()])

    def test_exact_source_inventory(self):
        self.assertEqual(set(backend.source_inventory()), {
            "tools/ocr_beam_candidate_backend.py", "tools/ocr_beam_candidate_bootstrap.py",
            "tools/ocr_ctc_prefix_beam.py", "tools/ocr_candidate_supervisor.py",
            "tools/subtitle_quality.py", "tools/text_detector_probe.py",
            "tools/ocr_axis_crop.py", "tools/ocr_context_crop.py"})

    def test_installed_postprocessor_same_matrix_once_and_absent_score(self):
        original = Greedy()
        matrix = Array()
        processor = backend.BeamPostprocessor(original, NP, time.monotonic() + 5)
        result, words = processor(matrix, False, wh_ratio_list=[1])
        self.assertEqual(result, [("xx", None)])
        self.assertEqual(words, [])
        self.assertEqual(original.seen, [matrix])
        self.assertEqual(processor.greedy_texts, ["xx"])

    def test_wrong_dtype_rank_batch_classes_and_bounds_rejected(self):
        for attribute, value in (("dtype", "float64"), ("ndim", 2),
                                 ("shape", (2, 3, 3)), ("shape", (1, 0, 3)),
                                 ("shape", (1, 2049, 3)), ("shape", (1, 3, 4))):
            matrix, original = Array(), Greedy()
            setattr(matrix, attribute, value)
            processor = backend.BeamPostprocessor(original, NP, time.monotonic() + 5)
            with self.assertRaises(backend.q.QualityError):
                processor(matrix)
            self.assertEqual(original.seen, [])

    def test_invalid_probability_timeout_and_resource_never_fallback(self):
        for matrix, deadline, status in ((Array([[0, 0, 0]]), time.monotonic() + 5, "unsupported"),
                                        (Array(), time.monotonic() - 1, "timeout")):
            original = Greedy()
            with self.assertRaises(backend.CandidateFailure) as failure:
                backend.BeamPostprocessor(original, NP, deadline)(matrix)
            self.assertEqual(failure.exception.status, status)
            self.assertEqual(original.seen, [])
        original = Greedy()
        with patch.object(backend.beam, "decode_prefix", side_effect=backend.beam.DecodeFailure("resource_limit")):
            with self.assertRaises(backend.CandidateFailure):
                backend.BeamPostprocessor(original, NP, time.monotonic() + 5)(Array())
        self.assertEqual(original.seen, [])

    def test_word_boxes_are_unsupported(self):
        original = Greedy()
        with self.assertRaises(backend.q.QualityError):
            backend.BeamPostprocessor(original, NP, time.monotonic() + 5)(Array(), True)
        self.assertEqual(original.seen, [])

    def test_input_guard_identity_once_and_hash_before_forward(self):
        feed = Array()
        feed.ndim, feed.shape = 4, (1, 3, 48, 320)
        expected = {"shape": [1, 3, 48, 320], "dtype": "float32",
                    "c_order_sha256": hashlib.sha256(b"controlled-feed").hexdigest()}
        seen, output = [], object()
        guard = backend.RecognitionSessionGuard(lambda value: (seen.append(value), output)[1], NP, [expected])
        self.assertIs(guard(feed), output)
        self.assertEqual(seen, [feed])
        self.assertEqual(guard.records, [expected])
        with self.assertRaises(backend.q.QualityError):
            guard(feed)
        self.assertEqual(seen, [feed])
        other = backend.RecognitionSessionGuard(lambda value: seen.append(value), NP, [{**expected, "c_order_sha256": "0" * 64}])
        with self.assertRaises(backend.q.QualityError):
            other(feed)
        self.assertEqual(seen, [feed])

    def test_hash_construction_preserves_raw_crop_and_normalizes_only_whole(self):
        texts = ["  x x\r\n", "x  "]
        result = backend.greedy_control_hashes(texts)
        self.assertEqual(result["crop_sha256"], [hashlib.sha256(value.encode("utf-8")).hexdigest() for value in texts])
        self.assertEqual(result["normalized_observation_sha256"], hashlib.sha256(b"x x\n\nx").hexdigest())
        self.assertEqual(backend.greedy_control_hashes([])["normalized_observation_sha256"], hashlib.sha256(b"").hexdigest())

    def test_assembly_preserves_line_order_no_new_tesseract_and_none_scores(self):
        polygons = [[[6, 6], [7, 6], [7, 7], [6, 7]], [[1, 1], [2, 1], [2, 2], [1, 2]]]
        class Image:
            shape = (48, 320, 3)
        seen = []
        def crop(polygon):
            seen.append(polygon)
            return Image(), {"pixel_sha256": "a" * 64}
        texts = iter(("first", "second"))
        row = backend.assemble(0, polygons, [.7, .8], 10, 10, [], lambda image: (next(texts), None), crop, None, time.monotonic() + 5)
        self.assertEqual(seen, [polygons[1], polygons[0]])
        self.assertEqual(row["detected_recognizer"], ["first", "second"])
        self.assertEqual(row["detected_recognizer_scores"], [None, None])
        self.assertEqual(row["detected_tesseract"], [])

    def test_discovery_and_unfrozen_bundle_block_before_imports(self):
        with patch.object(backend, "verify_config", return_value={"setup_only": True}), patch.object(backend, "configure_thread_environment") as configure:
            with self.assertRaises(backend.q.QualityError):
                backend.worker("build/fake.json", 0, "build/fake-config.json", time.monotonic() + 1)
            configure.assert_not_called()
        with patch.object(backend, "verify_config", return_value={"setup_only": False, "baseline_bundles": {}}), patch.object(backend.q, "bounded_bytes", return_value=b'{"jobs":[]}'), patch.object(backend, "configure_thread_environment") as configure:
            with self.assertRaises(backend.q.QualityError):
                backend.worker("build/fake.json", 0, "build/fake-config.json", time.monotonic() + 1)
            configure.assert_not_called()

    def test_policy_and_schema_bounds(self):
        self.assertEqual(backend.RESULT_BYTES, 65536)
        self.assertEqual(backend.MAX_CANDIDATES, 16)
        self.assertEqual(set(backend.THREAD_ENVIRONMENT.values()), {"2"})
        self.assertTrue(backend.valid_rec_output(["batch", "time", 438]))
        for shape in ([1, "time", 439], [True, "time", 438], [1, 0, 438], [1, "time", True]):
            self.assertFalse(backend.valid_rec_output(shape))

    def test_prospective_json_size_bound(self):
        row = {"index": 0, "status": "ok", "detected_recognizer": ["fixture"],
               "detected_tesseract": ["fixture"], "oracle_recognizer": [],
               "raw_polygons": [[[1, 1], [2, 1], [2, 2], [1, 2]]],
               "crop_transforms": [{"pixel_sha256": "a" * 64}]}
        control = {"model_inputs": [{"shape": [1, 3, 48, 320], "dtype": "float32", "c_order_sha256": "a" * 64}],
                   "greedy_control": backend.greedy_control_hashes(["fixture"])}
        with patch.object(backend.probe, "read_json", return_value={"cases": [row] * 67}):
            bound = backend.preflight_result_bytes({"fixture": {"path": "build/fake.json", "jobs": [control] * 67}})
        self.assertGreater(bound["maximum_serialized_worker_bytes"], 32768)
        self.assertLess(bound["maximum_serialized_worker_bytes"], 65536)

    def test_attempt_is_durable_stops_after_failure_and_cannot_retry(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as folder:
            directory = Path(folder)
            config_path, bundle_path, baseline_path = [directory / name for name in ("config.json", "bundle.json", "baseline.json")]
            config_path.write_text("{}", encoding="utf-8")
            bundle_path.write_text(json.dumps({"jobs": [{"index": 0}, {"index": 1}]}), encoding="utf-8")
            baseline_path.write_text(json.dumps({"cases": []}), encoding="utf-8")
            binding = {"path": baseline_path.relative_to(ROOT).as_posix(), "sha256": backend.q.sha256(baseline_path)}
            config = {"setup_only": False, "baseline_bundles": {backend.q.sha256(bundle_path): binding},
                      "interpreter_executable": "fake", "bootstrap": "tools/ocr_beam_candidate_bootstrap.py"}
            with patch.object(backend, "verify_config", return_value=config), \
                    patch.object(backend.q, "pinned_engine", return_value=(None, {"engine_sha256": "x", "model_sha256": "y"})), \
                    patch.object(backend, "run_contained", return_value={"status": "timeout", "payload": b""}) as run:
                result = backend.run_bundle(bundle_path, config_path, directory / "predictions.json")
                self.assertEqual(result["jobs"], 1)
                self.assertEqual(run.call_count, 1)
                saved = json.loads((directory / "predictions.json").read_text())
                self.assertEqual(saved["unexecuted_jobs"], 1)
                ledger = directory / ("attempt-" + backend.q.sha256(bundle_path) + ".jsonl")
                events = [json.loads(line)["event"] for line in ledger.read_text().splitlines()]
                self.assertEqual(events, ["attempt_started", "job_started", "job_completed", "candidate_stopped"])
                with self.assertRaises(FileExistsError):
                    backend.run_bundle(bundle_path, config_path, directory / "different-output.json")
                self.assertEqual(run.call_count, 1)

    def test_stopped_evaluator_preserves_full_denominator_without_reexecution(self):
        path = ROOT / "build/beam-host-revalidated-20261112/evaluation.py"
        if not path.is_file():
            self.skipTest("local evaluator artifact unavailable")
        spec = importlib.util.spec_from_file_location("beam_local_evaluation_fixture", path)
        evaluation = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(evaluation)
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as folder:
            directory = Path(folder)
            (directory / "development-freeze.json").write_text("{}", encoding="utf-8")
            journal = directory / ("attempt-" + "a" * 64 + ".jsonl")
            journal.write_text(json.dumps({"event": "job_started", "index": 0}) + "\n" +
                               json.dumps({"event": "job_completed", "index": 0, "telemetry": {"elapsed_seconds": 1}}) + "\n", encoding="utf-8")
            freeze = {"bundles": [{"sha256": "a" * 64, "unique_indices": list(range(67))}],
                      "cases": [{"index": i, "annotation": "visible" if i < 51 else "negative",
                                 "reference_chars": 1 if i < 51 else 0, "reference_words": 1 if i < 51 else 0} for i in range(67)]}
            with patch.object(evaluation, "OUT", directory), patch.object(evaluation, "CONFIG", directory / "config.json"), \
                    patch.object(sys, "stdout", io.StringIO()), patch.object(backend, "run_contained", side_effect=AssertionError("must never launch")):
                evaluation.score_stopped(freeze)
            report = json.loads((directory / "numeric-report.json").read_text())
            self.assertEqual((report["planned_jobs"], report["launched_jobs"], report["unexecuted_jobs"]), (67, 1, 66))
            self.assertEqual(report["summary"]["detected_recognizer"]["failures"], 67)
            self.assertEqual(report["quality_scored_jobs"], 0)
            self.assertFalse(report["acceptance"]["combined_development_pass"])

    def test_static_softmax_and_table_gate_with_fake_protobuf(self):
        def varint(value):
            result = bytearray()
            while value > 127:
                result.append((value & 127) | 128)
                value >>= 7
            result.append(value)
            return bytes(result)
        def field(number, value):
            if isinstance(value, int):
                return varint(number << 3) + varint(value)
            if isinstance(value, str):
                value = value.encode("utf-8")
            return varint(number << 3 | 2) + varint(len(value)) + value
        def model(axis=2, classes=438, op="Softmax", dtype=1):
            shape = field(1, field(2, "batch")) + field(1, field(2, "time")) + field(1, field(1, classes))
            output = field(1, "private-output-name") + field(2, field(1, field(1, dtype) + field(2, shape)))
            attribute = field(1, "axis") + field(3, axis) + field(20, 2)
            node = field(1, "private-input-name") + field(2, "private-output-name") + field(4, op) + field(5, attribute)
            graph = field(1, node) + field(12, output)
            return field(7, graph) + field(8, field(2, 14)) + field(14, field(1, "character") + field(2, "x\n" * 436))
        for kwargs, valid in (({}, True), ({"axis": 1}, False), ({"classes": 439}, False),
                              ({"op": "Identity"}, False), ({"dtype": 11}, False)):
            data = model(**kwargs)
            hashes = {**backend.MODEL_HASHES, "en_PP-OCRv5_rec_mobile.onnx": hashlib.sha256(data).hexdigest()}
            with patch.object(backend, "model_path", return_value=ROOT / "build/fake.onnx"), \
                    patch.object(backend.q, "bounded_bytes", return_value=data), patch.object(backend, "MODEL_HASHES", hashes):
                if valid:
                    contract = backend.static_recognizer_contract()
                    self.assertEqual((contract["output_classes"], contract["softmax_axis"]), (438, 2))
                else:
                    with self.assertRaises(backend.q.QualityError):
                        backend.static_recognizer_contract()

    def test_unbound_helper_origin_rejected(self):
        module = type("Module", (), {})()
        module.__spec__ = type("Spec", (), {"origin": str(ROOT / "tools/ocr_ctc_prefix_beam.py")})()
        sources = backend.source_inventory()
        with patch.object(sys, "modules", {"fixture": module}):
            bootstrap.verify_modules({}, sources, ROOT)
            del sources["tools/ocr_ctc_prefix_beam.py"]
            with self.assertRaises(bootstrap.OriginFailure):
                bootstrap.verify_modules({}, sources, ROOT)


if __name__ == "__main__":
    unittest.main()
