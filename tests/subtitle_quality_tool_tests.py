"""Synthetic stdlib tests: no natural media, installed OCR, network or capture."""

import contextlib
import copy
import importlib.util
import io
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import unittest.mock

ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location("subtitle_quality", ROOT / "tools/subtitle_quality.py")
quality = importlib.util.module_from_spec(spec)
spec.loader.exec_module(quality)


class MetricTests(unittest.TestCase):
    def test_edit_order_repetition_and_insertions(self):
        self.assertEqual(quality.measure("a b", "b a")["word_errors"], 2)
        self.assertEqual(quality.measure("a a b", "a b")["word_errors"], 1)
        self.assertEqual(quality.measure("a", "a b c")["word_errors"], 2)
        result = quality.aggregate([{"annotation": "visible"}], [quality.measure("a", "abcde")])
        self.assertEqual(result["cer"], 4)

    def test_unicode_line_breaks_case_and_spacing(self):
        self.assertEqual(quality.measure("İ😀", "İ")["char_errors"], 1)
        self.assertTrue(quality.measure(" \r\nA\rB\t", "A\nB")["exact"])
        self.assertFalse(quality.measure("A\nB", "A B")["exact"])
        self.assertFalse(quality.measure("A", "a")["exact"])
        self.assertFalse(quality.measure("A  B", "A B")["exact"])
        self.assertFalse(quality.measure("\u00a0A", "A")["exact"])

    def test_negative_ambiguous_failure_and_unavailable_timing(self):
        cases = [{"annotation": "negative"}, {"annotation": "negative"},
                 {"annotation": "ambiguous"}, {"annotation": "visible"}]
        rows = [quality.measure("", ""), quality.measure("", "false"), {}, {"failed": True}]
        result = quality.aggregate(cases, rows)
        self.assertEqual(result["negative_samples"], 2)
        self.assertEqual(result["negative_false_positives"], 1)
        self.assertEqual(result["ambiguous_excluded"], 1)
        self.assertEqual(result["failures"], 1)
        self.assertEqual(result["scored_positives"], 0)
        self.assertIsNone(result["cer"])
        self.assertIn("unavailable", result["event_timing"])
        with self.assertRaises(ValueError):
            quality.aggregate(cases, rows[:-1])


class ManifestTests(unittest.TestCase):
    def setUp(self):
        (ROOT / "build").mkdir(exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="quality-tests-")
        self.directory = Path(self.temp.name)
        self.image = self.directory / "synthetic.bmp"
        self.image.write_bytes(b"synthetic image placeholder")
        self.reference = self.directory / "synthetic.txt"
        self.reference.write_text("First\nSecond", encoding="utf-8")
        self.path = self.directory / "manifest.json"
        self.manifest = {"schema_version": 1, "frozen_at": "2026-10-29T00:00:00Z",
                         "normalization": quality.NORMALIZATION, "roi": [384, 810, 1152, 141],
                         "cases": [{"id": "synthetic", "scene_id": "synthetic_scene", "split": "development",
                                    "exposure": "previously_exposed", "evidence": "synthetic",
                                    "annotation": "visible", "strata": ["two_line"], "timing": None,
                                    "image_path": self.image.name, "image_sha256": quality.sha256(self.image),
                                    "reference_path": self.reference.name, "reference_sha256": quality.sha256(self.reference)}]}

    def tearDown(self):
        self.temp.cleanup()

    def load(self):
        self.path.write_text(json.dumps(self.manifest), encoding="utf-8")
        return quality.load_manifest(self.path)

    def test_valid_frozen_manifest(self):
        manifest, digest = self.load()
        self.assertEqual(len(manifest["cases"]), 1)
        self.assertEqual(len(digest), 64)

    def test_changed_inputs_rejected(self):
        for target in (self.image, self.reference):
            original = target.read_bytes()
            target.write_bytes(b"changed")
            with self.assertRaises(quality.QualityError):
                self.load()
            target.write_bytes(original)

    def test_scoring_rechecks_image_and_reads_text_with_bound(self):
        original = self.image.read_bytes()
        expected = quality.sha256(self.image)
        self.image.write_bytes(b"changed")
        with self.assertRaisesRegex(quality.QualityError, "image_hash_mismatch_at_scoring"):
            quality.raw_pgm(self.image, [0, 0, 1, 1], expected)
        self.image.write_bytes(original)
        self.reference.write_bytes(b"x" * (quality.MAX_TEXT + 1))
        with self.assertRaisesRegex(quality.QualityError, "file_size_limit"):
            self.load()

    def test_exposure_duplicate_scene_and_hash_leakage_rejected(self):
        original = copy.deepcopy(self.manifest)
        self.manifest["cases"][0]["split"] = "prospective"
        with self.assertRaises(quality.QualityError):
            self.load()
        self.manifest = copy.deepcopy(original)
        second = copy.deepcopy(original["cases"][0])
        second.update(id="new", split="prospective", exposure="unseen_before_freeze")
        self.manifest["cases"].append(second)
        with self.assertRaisesRegex(quality.QualityError, "scene_split_leakage"):
            self.load()
        second["scene_id"] = "other_scene"
        with self.assertRaisesRegex(quality.QualityError, "image_split_leakage"):
            self.load()

    def test_ambiguous_not_empty_and_negative_explicit(self):
        case = self.manifest["cases"][0]
        case.update(annotation="ambiguous", reference_path=None, reference_sha256=None)
        self.assertIsNone(self.load()[0]["cases"][0]["_reference"])
        case.update(annotation="negative", strata=["other"], reference_path=self.reference.name,
                    reference_sha256=quality.sha256(self.reference))
        with self.assertRaisesRegex(quality.QualityError, "annotation_text_mismatch"):
            self.load()

    def test_ambiguous_cannot_claim_natural_negative_stratum(self):
        case = self.manifest["cases"][0]
        case.update(annotation="ambiguous", evidence="natural_local_video", strata=["natural_negative"],
                    reference_path=None, reference_sha256=None)
        with self.assertRaisesRegex(quality.QualityError, "negative_stratum"):
            self.load()

    def test_timing_and_path_escape_rejected(self):
        self.manifest["cases"][0]["timing"] = {"start": 0, "end": 1}
        with self.assertRaises(quality.QualityError):
            self.load()
        with self.assertRaises(quality.QualityError):
            quality.local_path(ROOT / "docs/current-state.md")

    def test_cli_never_prints_reference_or_bad_path(self):
        self.manifest["cases"][0]["reference_path"] = "sensitive_reference_path"
        self.path.write_text(json.dumps(self.manifest), encoding="utf-8")
        with contextlib.redirect_stdout(io.StringIO()) as output:
            with unittest.mock.patch.object(sys, "argv", ["tool", "--manifest", str(self.path)]):
                self.assertEqual(quality.main(), 2)
        self.assertNotIn("sensitive_reference_path", output.getvalue())
        self.assertNotIn("First", output.getvalue())

    def test_bmp_roi_orientation_grayscale_and141_rows(self):
        pixels = bytearray(1920 * 1080 * 4)
        offset = (810 * 1920 + 384) * 4
        pixels[offset:offset + 4] = bytes((20, 100, 200, 255))
        header = struct.pack("<2sI4xI IiiHHIIiiII", b"BM", 54 + len(pixels), 54, 40,
                             1920, -1080, 1, 32, 0, len(pixels), 0, 0, 0, 0)
        self.image.write_bytes(header + pixels)
        pgm = quality.raw_pgm(self.image, [384, 810, 1152, 141])
        prefix = b"P5\n1152 141\n255\n"
        self.assertTrue(pgm.startswith(prefix))
        self.assertEqual(len(pgm), len(prefix) + 1152 * 141)
        self.assertEqual(pgm[len(prefix)], (77 * 200 + 150 * 100 + 29 * 20 + 128) >> 8)
        rows = [pixels[index:index + 1920 * 4] for index in range(0, len(pixels), 1920 * 4)]
        header = bytearray(header)
        struct.pack_into("<i", header, 22, 1080)
        self.image.write_bytes(header + b"".join(reversed(rows)))
        self.assertEqual(quality.raw_pgm(self.image, [384, 810, 1152, 141]), pgm)


class SubprocessTests(unittest.TestCase):
    def test_timeout_and_bounded_stdout_stderr(self):
        with self.assertRaises(subprocess.TimeoutExpired):
            quality.child([sys.executable, "-c", "import time; time.sleep(10)"], timeout=0.1)
        for descriptor in ("stdout", "stderr"):
            with self.assertRaises(quality.QualityError):
                quality.child([sys.executable, "-c", f"import sys; sys.{descriptor}.write('x'*1000000)"])

    def test_interruption_kills_and_reaps(self):
        process = unittest.mock.Mock()
        process.stdout, process.stderr = io.BytesIO(), io.BytesIO()
        process.wait.side_effect = [KeyboardInterrupt(), 0]
        with unittest.mock.patch.object(quality.subprocess, "Popen", return_value=process):
            with self.assertRaises(KeyboardInterrupt):
                quality.child(["synthetic_child"])
        process.kill.assert_called_once()
        self.assertEqual(process.wait.call_count, 2)


@unittest.skipUnless(os.environ.get("COMPANION_QUALITY_PREPARER"), "opt-in native preparer not selected")
class NativePreparerTests(unittest.TestCase):
    def test_explicit_mask_profile_punctuation_and_polarity_fallback(self):
        preparer = os.environ["COMPANION_QUALITY_PREPARER"]
        with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="quality-mask-tests-") as directory:
            source, target = Path(directory) / "input.pgm", Path(directory) / "output.pgm"
            pixels = bytearray(6000)
            for row in range(20, 28):
                for left in (35, 50):
                    pixels[row * 100 + left:row * 100 + left + 3] = b"\xe6" * 3
            pixels[27 * 100 + 44] = 200
            pixels[24 * 100 + 41:24 * 100 + 44] = b"\xc8" * 3
            source.write_bytes(b"P5\n100 60\n255\n" + pixels)
            status = json.loads(quality.child([preparer, str(source), str(target), "--profile", "glyph_mask_v3"]))
            self.assertTrue(status["candidate"])
            output = target.read_bytes().split(b"\n", 3)[3]
            self.assertEqual(output[(27 - status["y"]) * status["width"] + 44 - status["x"]], 55)
            self.assertEqual(output[(24 - status["y"]) * status["width"] + 41 - status["x"]], 55)
            self.assertEqual(output[0], 255)
            target.unlink()
            original = b"P5\n100 60\n255\n" + b"\xff" * 6000
            source.write_bytes(original)
            status = json.loads(quality.child([preparer, str(source), str(target), "--profile", "glyph_mask_v3"]))
            self.assertFalse(status["candidate"])
            self.assertEqual(target.read_bytes(), original)
            target.unlink()
            with self.assertRaises(quality.QualityError):
                quality.child([preparer, str(source), str(target), "--profile", "unknown"])
            self.assertFalse(target.exists())

    def test_candidate_fallback_limits_and_no_overwrite(self):
        preparer = os.environ["COMPANION_QUALITY_PREPARER"]
        with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="quality-native-tests-") as directory:
            source, target = Path(directory) / "input.pgm", Path(directory) / "output.pgm"
            fallback = b"P5\n100 60\n255\n" + bytes([42]) * 6000
            source.write_bytes(fallback)
            status = json.loads(quality.child([preparer, str(source), str(target)]))
            self.assertFalse(status["candidate"])
            self.assertEqual(target.read_bytes(), fallback)
            with self.assertRaises(quality.QualityError):
                quality.child([preparer, str(source), str(target)])
            self.assertEqual(target.read_bytes(), fallback)
            target.unlink()
            pixels = bytearray(6000)
            for row in range(20, 28):
                for left in (35, 50):
                    pixels[row * 100 + left:row * 100 + left + 3] = b"\xff" * 3
            source.write_bytes(b"P5\n100 60\n255\n" + pixels)
            status = json.loads(quality.child([preparer, str(source), str(target)]))
            self.assertTrue(status["candidate"])
            self.assertEqual([status[key] for key in ("x", "y", "width", "height", "lines")], [27, 12, 34, 24, 1])
            target.unlink()
            for malformed in (b"P5\n999999999 1080\n255\n", b"P5\n1920 1080\n255\n",
                              b"P5\n10 10\n255\nshort", b"P5\n1 1\n255\n\x00extra"):
                source.write_bytes(malformed)
                with self.assertRaises(quality.QualityError):
                    quality.child([preparer, str(source), str(target)])
                self.assertFalse(target.exists())


if __name__ == "__main__":
    unittest.main()
