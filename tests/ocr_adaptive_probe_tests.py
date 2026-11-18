"""Numerical checks for the local-mean prototype; no OCR or image dependencies."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from ocr_adaptive_probe import adaptive_gray


class AdaptiveGrayTests(unittest.TestCase):
    def test_uniform_regions_do_not_create_ink(self):
        for level in (0, 128, 255):
            for polarity in ('bright', 'dark'):
                self.assertEqual(adaptive_gray(bytes([level] * 20), 5, 4, polarity), bytes([255] * 20))

    def test_clipped_edge_windows_match_direct_mean(self):
        width, height = 7, 5
        data = bytes((i * 37) % 256 for i in range(width * height))
        for polarity in ('bright', 'dark'):
            expected = []
            for y in range(height):
                for x in range(width):
                    neighborhood = [data[j * width + i]
                                    for j in range(max(0, y-1), min(height, y+2))
                                    for i in range(max(0, x-1), min(width, x+2))]
                    delta = data[y * width + x] - sum(neighborhood) / len(neighborhood)
                    ink = delta > 10 if polarity == 'bright' else delta < -10
                    expected.append(0 if ink else 255)
            self.assertEqual(adaptive_gray(data, width, height, polarity, 3), bytes(expected))

    def test_bright_and_dark_isolated_strokes(self):
        data = bytearray([128] * 25)
        data[12] = 255
        self.assertEqual(adaptive_gray(data, 5, 5, 'bright', 3)[12], 0)
        self.assertEqual(adaptive_gray(data, 5, 5, 'dark', 3)[12], 255)
        data[12] = 0
        self.assertEqual(adaptive_gray(data, 5, 5, 'dark', 3)[12], 0)

    def test_invalid_shapes_and_parameters_reject(self):
        for args in ((b'', 0, 1, 'bright'), (b'x', 2, 1, 'bright'),
                     (b'x', 1, 1, 'auto'), (b'x', 1, 1, 'bright', 2)):
            with self.assertRaises(ValueError):
                adaptive_gray(*args)


if __name__ == '__main__':
    unittest.main()
