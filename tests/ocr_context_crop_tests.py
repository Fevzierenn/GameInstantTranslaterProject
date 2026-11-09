"""Ownership, boundary and original-byte tests for the fixed context rule."""
from pathlib import Path
import hashlib
import sys
import unittest
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import ocr_context_crop as context


class ContextTests(unittest.TestCase):
    def test_interior_exact_samples_and_base_preserved(self):
        pixels=bytes(range(100))
        crop=context.crop_gray(pixels,10,10,[[3,3],[5,3],[5,5],[3,5]])
        self.assertEqual(crop.base_bounds,(3,3,6,6))
        self.assertEqual(crop.bounds,(1,1,8,8))
        self.assertEqual(crop.effective_margins_ltrb,(2,2,2,2))
        self.assertEqual(crop.pixels,bytes(y*10+x for y in range(1,8) for x in range(1,8)))
        for y in range(3,6):
            for x in range(3,6):
                self.assertEqual(crop.pixels[(y-1)*crop.width+x-1],pixels[y*10+x])

    def test_context_clamps_all_roi_edges(self):
        crop=context.crop_gray(bytes(range(100)),10,10,[[0,0],[9,0],[9,9],[0,9]])
        self.assertEqual(crop.bounds,(0,0,10,10))
        self.assertEqual(crop.effective_margins_ltrb,(0,0,0,0))
        self.assertEqual(crop.boundary_limited_ltrb,(True,True,True,True))
        self.assertEqual(crop.pixels,bytes(range(100)))

    def test_asymmetric_available_context(self):
        crop=context.crop_gray(bytes(range(100)),10,10,[[1,0],[6,0],[6,8],[1,8]])
        self.assertEqual(crop.effective_margins_ltrb,(1,0,2,1))
        self.assertEqual(crop.boundary_limited_ltrb,(True,True,False,True))

    def test_bad_original_not_repaired(self):
        for polygon in ([[-1,1],[3,1],[3,3],[-1,3]],[[1,1],[10,1],[10,3],[1,3]],[[1,1],[3,3],[3,1],[1,3]]):
            with self.assertRaises(ValueError):
                context.crop_gray(bytes(100),10,10,polygon)

    def test_owned_lifetime_and_hash(self):
        pixels=bytearray(range(100))
        crop=context.crop_gray(pixels,10,10,[[3,3],[5,3],[5,5],[3,5]])
        expected=crop.pixels
        pixels[:]=bytes(100)
        pixels.extend(b'x')
        self.assertEqual(crop.pixels,expected)
        self.assertEqual(crop.sha256,hashlib.sha256(expected).hexdigest())

    def test_failure_releases_borrowed_buffer(self):
        pixels=bytearray(99)
        with self.assertRaises(ValueError):
            context.crop_gray(pixels,10,10,[[3,3],[5,3],[5,5],[3,5]])
        pixels.extend(b'x')
        self.assertEqual(len(pixels),100)

    def test_translation_size_width_metadata(self):
        crop=context.crop_gray(bytes(100),10,10,[[3,3],[5,3],[5,5],[3,5]])
        self.assertEqual(crop.original_to_crop,((1,0,-1),(0,1,-1),(0,0,1)))
        self.assertEqual((crop.width,crop.height),(7,7))
        self.assertEqual(crop.normalized_width,320)
        self.assertEqual(crop.requested_margin,2)

    def test_context_cannot_admit_invalid_base_width(self):
        with self.assertRaises(ValueError):
            context.crop_gray(bytes(1400*40),1400,40,[[10,4],[1290,4],[1290,35],[10,35]])

    def test_normalized_width_limit_applies_final_crop(self):
        with self.assertRaises(ValueError):
            context.crop_gray(bytes(100*2),100,2,[[10,0],[89,0],[89,1],[10,1]])


if __name__=='__main__':
    unittest.main()
