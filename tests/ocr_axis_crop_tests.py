"""Synthetic byte/geometry tests, not OCR or PS5 evidence."""

from dataclasses import FrozenInstanceError
import hashlib
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ocr_axis_crop as crop


class AxisCropTests(unittest.TestCase):
    def setUp(self):
        self.source = bytearray(range(80))
        self.polygon = [[2, 1], [6, 1], [6, 4], [2, 4]]

    def test_integer_endpoints_and_original_rows(self):
        result = crop.crop_gray(self.source, 10, 8, self.polygon)
        expected = bytes([12, 13, 14, 15, 16, 22, 23, 24, 25, 26,
                          32, 33, 34, 35, 36, 42, 43, 44, 45, 46])
        self.assertEqual(result.pixels, expected)
        self.assertEqual(result.bounds, (2, 1, 7, 5))
        self.assertEqual((result.width, result.height), (5, 4))
        self.assertEqual(result.sha256, hashlib.sha256(expected).hexdigest())
        self.assertEqual(result.original_to_crop, ((1, 0, -2), (0, 1, -1), (0, 0, 1)))

    def test_fractional_skew_outward_rounding_no_interpolation(self):
        polygon = [[2.25, 1.5], [6.1, 2.0], [5.75, 4.2], [1.8, 3.8]]
        result = crop.crop_gray(self.source, 10, 8, polygon)
        self.assertEqual(result.bounds, (1, 1, 8, 6))
        self.assertEqual(result.pixels, b"".join(bytes(self.source[y * 10 + 1:y * 10 + 8])
                                               for y in range(1, 6)))

    def test_owned_immutable_result_survives_source_disposal(self):
        result = crop.crop_gray(self.source, 10, 8, self.polygon)
        retained = result.pixels
        self.source[:] = b"\xff" * 80
        self.source.clear()
        del self.source
        self.assertEqual(result.pixels, retained)
        self.assertEqual(result.pixels[0], 12)
        with self.assertRaises(FrozenInstanceError):
            result.width = 99
        with self.assertRaises(TypeError):
            result.pixels[0] = 99

    def test_full_source_edge_samples_preserved(self):
        result = crop.crop_gray(self.source, 10, 8, [[0, 0], [9, 0], [9, 7], [0, 7]])
        self.assertEqual(result.pixels, bytes(self.source))
        self.assertEqual(result.bounds, (0, 0, 10, 8))

    def test_outside_source_and_rounding_overflow_are_rejected(self):
        for x in (-0.001, 9.001, 10):
            polygon = [[x, 1], [x + 0.0001, 1], [x + 0.0001, 3], [x, 3]]
            with self.subTest(x=x), self.assertRaises(ValueError):
                crop.crop_gray(self.source, 10, 8, polygon)

    def test_nonfinite_and_invalid_coordinates(self):
        for value in (float("nan"), float("inf"), -float("inf"), True, "2", None, 10 ** 1000):
            polygon = [[value, 1], [6, 1], [6, 4], [2, 4]]
            with self.subTest(value_type=type(value).__name__), self.assertRaises(ValueError):
                crop.crop_gray(self.source, 10, 8, polygon)

    def test_invalid_quad_geometry(self):
        polygons = [[], [[1, 1]], [[1, 1, 1]] * 4,
                    [[1, 1], [5, 4], [5, 1], [1, 4]],  # Bowtie.
                    [[1, 1], [5, 1], [5, 1], [1, 4]],  # Duplicate.
                    [[1, 1], [3, 1], [5, 1], [1, 4]],  # Collinear.
                    [[1, 1], [5, 1], [2, 2], [1, 4]]]  # Concave.
        for polygon in polygons:
            with self.subTest(polygon=polygon), self.assertRaises(ValueError):
                crop.crop_gray(self.source, 10, 8, polygon)

    def test_portrait_is_not_rotated(self):
        result = crop.crop_gray(self.source, 10, 8, [[1, 1], [2, 1], [2, 6], [1, 6]])
        self.assertEqual((result.width, result.height), (2, 6))
        self.assertEqual(result.pixels, b"".join(bytes(self.source[y * 10 + 1:y * 10 + 3])
                                               for y in range(1, 7)))

    def test_either_winding_preserves_supplied_order(self):
        polygon = list(reversed(self.polygon))
        result = crop.crop_gray(self.source, 10, 8, polygon)
        self.assertEqual(result.pixels, crop.crop_gray(self.source, 10, 8, self.polygon).pixels)
        self.assertEqual(result.polygon, tuple(tuple(point) for point in polygon))
        polygon[0][0] = 9
        self.assertEqual(result.polygon[0], (2, 4))

    def test_normalized_width_exact_legacy_boundary(self):
        self.assertEqual(crop.normalized_width(40, 1), 1920)
        self.assertEqual(crop.normalized_width(100, 20), 320)
        self.assertEqual(crop.normalized_width(1880, 47), 1920)
        self.assertEqual(crop.normalized_width(1961, 49), 1920)
        with self.assertRaises(ValueError):
            crop.normalized_width(1881, 47)
        with self.assertRaises(ValueError):
            crop.normalized_width(1962, 49)
        with self.assertRaises(ValueError):
            crop.crop_gray(bytes(1920 * 2), 1920, 2, [[0, 0], [1919, 0], [1919, 1], [0, 1]])

    def test_invalid_dimensions(self):
        for width, height in ((0, 8), (10, 0), (-1, 8), (1921, 8), (10, 1081), (True, 8), (10.0, 8)):
            with self.subTest(size=(width, height)), self.assertRaises(ValueError):
                crop.crop_gray(self.source, width, height, self.polygon)

    def test_invalid_pixel_buffers(self):
        sources = [b"", bytes(79), bytes(81), "pixels", list(range(80)),
                   memoryview(bytes(160))[::2], memoryview(bytes(80)).cast("B", (8, 10))]
        for source in sources:
            with self.subTest(source_type=type(source).__name__), self.assertRaises(ValueError):
                crop.crop_gray(source, 10, 8, self.polygon)

    def test_memoryview_source_can_be_released(self):
        source = memoryview(self.source)
        result = crop.crop_gray(source, 10, 8, self.polygon)
        source.release()
        self.source.clear()
        self.assertEqual(result.pixels[0], 12)

    def test_invalid_mutable_source_releases_export_with_traceback_retained(self):
        source = bytearray(79)
        try:
            crop.crop_gray(source, 10, 8, self.polygon)
        except ValueError as error:
            source.clear()
            self.assertIsNotNone(error.__traceback__)
        else:
            self.fail("invalid source accepted")


if __name__ == "__main__":
    unittest.main()
