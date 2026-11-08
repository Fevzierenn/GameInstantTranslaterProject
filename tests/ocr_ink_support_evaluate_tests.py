"""Synthetic geometry checks; these are not PS5 or learned-model evidence."""
import math
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ocr_ink_support_evaluate as evaluator


class GeometryTests(unittest.TestCase):
    def test_integer_sample_center(self):
        self.assertEqual(evaluator.project([[1, 0, -3], [0, 1, -4], [0, 0, 1]], 3, 4), (0, 0, 1))

    def test_inclusive_nominal_uncertain_boundary(self):
        self.assertEqual(evaluator.classify([(0, 1, 1)], (0, 0, 2, 2)), (True, "boundary_uncertain"))

    def test_uncertainty_does_not_expand_nominal_domain(self):
        self.assertEqual(evaluator.classify([(-.5e-6, 1, 1)], (0, 0, 2, 2)), (False, "boundary_uncertain"))

    def test_definite_inside_and_outside(self):
        self.assertEqual(evaluator.classify([(1, 1, 1)], (0, 0, 2, 2)), (True, "definite_inside"))
        self.assertEqual(evaluator.classify([(-2e-6, 1, 1)], (0, 0, 2, 2)), (False, "definite_outside"))

    def test_outside_dominates_other_corner_uncertainty(self):
        self.assertEqual(evaluator.classify([(0, 1, 1), (3, 1, 1)], (0, 0, 2, 2)), (False, "definite_outside"))

    def test_cell_denominator_sign_crossing(self):
        self.assertEqual(evaluator.classify([(1, 1, 1), (1, 1, -1)], (0, 0, 2, 2)), (False, "invalid"))

    def test_nonfinite_and_zero_denominator(self):
        for value in (0, math.inf, math.nan):
            self.assertIsNone(evaluator.project([[1, 0, 0], [0, 1, 0], [0, 0, value]], 1, 1))

    def test_singular_and_nonfinite_h_rejected(self):
        for matrix in ([[1, 0, 0], [0, 0, 0], [0, 0, 1]],
                       [[1, 0, math.nan], [0, 1, 0], [0, 0, 1]]):
            with self.assertRaises(ValueError):
                evaluator.validate_transform(matrix, [10, 10])

    def test_roi_subtraction_and_separate_domains(self):
        mask = bytearray(1920*1080)
        mask[20*1920+10] = 1
        counts = evaluator.coverage(mask, [[1, 0, 0], [0, 1, 0], [0, 0, 1]], [2, 2], [10, 20, 2, 2])
        for metric in counts.values():
            self.assertEqual(metric["total"], 1)
            self.assertEqual(metric["nominal_included"], 1)
            self.assertEqual(metric["boundary_uncertain"], 1)

    def test_support_outside_roi_not_discarded(self):
        mask = bytearray(1920*1080)
        mask[20*1920+9] = 1
        counts = evaluator.coverage(mask, [[1, 0, 0], [0, 1, 0], [0, 0, 1]], [2, 2], [10, 20, 2, 2])
        self.assertEqual(counts["support_center"]["total"], 1)
        self.assertEqual(counts["support_center"]["definite_outside"], 1)

    def test_matching_replays_stage_and_does_not_choose_support(self):
        expected = [[0, 0, 10, 10], [0, 0, 10, 10]]
        detected = [[0, 0, 10, 10], [0, 0, 10, 10]]
        self.assertEqual(evaluator.frozen_association(expected, detected), {0: 1, 1: 0})

    def test_reject_nonbinary_and_empty_support(self):
        for mask in (bytes(1920*1080), b"\2" + bytes(1920*1080-1)):
            with self.assertRaises(ValueError):
                evaluator.coverage(mask, [[1, 0, 0], [0, 1, 0], [0, 0, 1]], [2, 2], [0, 0, 2, 2])

    def test_missing_invalid_saved_geometry_unavailable(self):
        self.assertIsNone(evaluator.saved_geometry({}, 0))
        self.assertIsNone(evaluator.saved_geometry({"crop_transforms": [], "detected_boxes": [[0, 0, 2, 2]]}, 0))

    def test_saved_h_cannot_be_repaired(self):
        prediction = {"detected_boxes": [[0, 0, 2, 2]], "selected_candidate_indices": [0],
                      "raw_polygons": [[[0, 0], [2, 0], [2, 2], [0, 2]]],
                      "crop_transforms": [{"original_to_crop": [[1, 0, 1], [0, 1, 0], [0, 0, 1]], "crop_size": [2, 2]}]}
        self.assertIsNone(evaluator.saved_geometry(prediction, 0))

    def test_hash_mismatch_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "artifact"
            path.write_bytes(b"synthetic")
            with self.assertRaises(ValueError):
                evaluator.verify(path, "0" * 64)


if __name__ == "__main__":
    unittest.main()
