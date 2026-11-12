"""Exhaustive small CTC fixtures; no packages, images or model imports."""

import itertools
import math
from pathlib import Path
import sys
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ocr_ctc_prefix_beam as beam


def collapse(path):
    result = []
    previous = None
    for token in path:
        if token != previous and token:
            result.append(token)
        previous = token
    return tuple(result)


def exhaustive_masses(rows):
    masses = {}
    for path in itertools.product(range(len(rows[0])), repeat=len(rows)):
        probability = math.prod(row[token] for row, token in zip(rows, path))
        prefix = collapse(path)
        masses[prefix] = masses.get(prefix, 0.0) + probability
    return masses


class PrefixBeamTests(unittest.TestCase):
    def decode(self, rows):
        return beam.decode_prefix(rows, len(rows[0]), time.monotonic() + 5)

    def assert_exhaustive_optimum(self, rows):
        masses = exhaustive_masses(rows)
        actual = self.decode(rows)
        # Log-addition and path-product accumulation round differently. Explicit
        # exact numeric tie fixtures below independently verify lexicographic ties.
        self.assertTrue(math.isclose(masses[actual], max(masses.values()), rel_tol=1e-13, abs_tol=1e-15))

    def test_exhaustive_small_binary_matrices(self):
        for length in range(1, 5):
            for choices in itertools.product((0.0, .2, .5, .8, 1.0), repeat=length):
                rows = [[value, 1.0 - value] for value in choices]
                self.assert_exhaustive_optimum(rows)

    def test_exhaustive_three_classes_without_pruning(self):
        options = ([.1, .3, .6], [.6, .3, .1], [0, .5, .5], [1, 0, 0])
        for rows in itertools.product(options, repeat=2):
            self.assert_exhaustive_optimum(rows)

    def test_blank_separated_and_consecutive_repeats(self):
        self.assertEqual(self.decode([[0, 1], [1, 0], [0, 1]]), (1, 1))
        self.assertEqual(self.decode([[0, 1], [0, 1], [0, 1]]), (1,))

    def test_path_mass_can_differ_from_greedy(self):
        rows = [[.4, .35, .25], [.4, .35, .25]]
        self.assertEqual(collapse([0, 0]), ())
        self.assertEqual(self.decode(rows), (1,))

    def test_empty_zero_and_underflow(self):
        self.assertEqual(self.decode([[1, 0, 0]] * 12), ())
        self.assertEqual(self.decode([[1e-300, 1.0]] * 1000), (1,))

    def test_duplicate_rendered_tokens_remain_distinct(self):
        ids = self.decode([[0, 1, 0], [0, 0, 1]])
        self.assertEqual(ids, (1, 2))
        self.assertEqual(beam.render(ids, ["blank", "x", "x"]), "xx")

    def test_ties_use_id_lexicographic_order(self):
        self.assertEqual(self.decode([[0, .5, .5]]), (1,))
        self.assertEqual(self.decode([[.5, .5]]), ())
        for _ in range(10):
            self.assertEqual(self.decode([[0, .5, .5], [1, 0, 0]]), (1,))

    def test_normalizes_small_float32_row_drift(self):
        self.assertEqual(self.decode([[.100001, .900001]]), (1,))

    def test_malformed_probabilities_and_bounds(self):
        for rows in ([], [[.2, .2]], [[0, 0]], [[-0.1, 1.1]], [[math.nan, 1]],
                     [[math.inf, 0]], [[1, 0], [1]], [[1, 0]] * 2049):
            with self.assertRaises(beam.DecodeFailure):
                beam.decode_prefix(rows, 2, time.monotonic() + 5)
        for classes in (1, 439, True):
            with self.assertRaises(beam.DecodeFailure):
                beam.decode_prefix([[1, 0]], classes, time.monotonic() + 5)

    def test_deadline_is_a_failure(self):
        with self.assertRaises(beam.DecodeFailure) as failure:
            beam.decode_prefix([[1, 0]], 2, time.monotonic() - 1)
        self.assertEqual(failure.exception.status, "timeout")

    def test_fixed_contract(self):
        self.assertEqual((beam.BEAM_WIDTH, beam.MAX_TIMESTEPS, beam.MAX_CLASSES), (10, 2048, 438))
        self.assertEqual(beam.ROW_SUM_TOLERANCE, 1e-4)


if __name__ == "__main__":
    unittest.main()
