#!/usr/bin/env python3
"""Unit tests of the comparisons in us_mpi_regression.py (no MPI run)."""

import math
import unittest

from us_mpi_regression import check_fit, variances_agree

INVALID = (math.nan, math.inf, -math.inf, -1.604e-5)


class VarianceTest(unittest.TestCase):
    def test_invalid_result_is_rejected(self):
        for value in INVALID:
            with self.subTest(value=value):
                self.assertFalse(variances_agree(value, 1.604e-5, 0.2))

    def test_invalid_reference_is_rejected(self):
        for value in INVALID:
            with self.subTest(value=value):
                self.assertFalse(variances_agree(1.602e-5, value, 0.2))

    def test_invalid_on_both_sides_is_rejected(self):
        for value in INVALID:
            with self.subTest(value=value):
                self.assertFalse(variances_agree(value, value, 0.2))

    def test_wrong_variance_is_rejected(self):
        self.assertFalse(variances_agree(0.068, 1.604e-5, 0.2))

    def test_close_variance_is_accepted(self):
        self.assertTrue(variances_agree(1.602e-5, 1.604e-5, 0.2))


class RmsdLimitTest(unittest.TestCase):
    @staticmethod
    def errors(rmsd):
        summary = {"models": {"model": [{"rmsd": rmsd, "moments": {}, "solutes": []}]}}
        return check_fit(summary, {"rmsd_below": 0.006})

    def test_invalid_rmsd_is_rejected(self):
        for value in INVALID + (0.04,):
            with self.subTest(value=value):
                self.assertTrue(self.errors(value))

    def test_small_rmsd_is_accepted(self):
        self.assertFalse(self.errors(0.004))


if __name__ == "__main__":
    unittest.main()
