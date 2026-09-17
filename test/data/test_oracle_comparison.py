"""Ensure live oracle comparison tolerates roundoff without hiding input drift."""

import math
import unittest

from check_qsp_oracles import fixtures_match


class OracleComparisonTests(unittest.TestCase):
    def test_computed_results_allow_roundoff(self):
        for key in ("angles", "pyqsp_angles", "nlft_qsp_angles"):
            with self.subTest(key=key):
                self.assertTrue(fixtures_match({key: [0.0, 1.0]}, {key: [8e-16, 1.0 + 8e-16]}))
        for key in ("samples", "pyqsp_samples", "nlft_qsp_samples"):
            with self.subTest(key=key):
                self.assertTrue(fixtures_match({key: [{"x": 0.5, "value": 0.0}]},
                                               {key: [{"x": 0.5, "value": 8e-16}]}))
        self.assertTrue(fixtures_match({"max_target_error": 0.1},
                                       {"max_target_error": 0.1 + 8e-16}))

    def test_changed_inputs_and_metadata_are_rejected(self):
        for key in ("chebyshev_coefficients", "monomial_coefficients"):
            with self.subTest(key=key):
                self.assertFalse(fixtures_match({key: [1.0]}, {key: [1.0 + 8e-16]}))
        for key in ("safety_scale", "min_abs_x"):
            with self.subTest(key=key):
                self.assertFalse(fixtures_match({key: 0.5}, {key: 0.5 + 8e-16}))
        self.assertFalse(fixtures_match({"samples": [{"x": 0.5, "value": 1.0}]},
                                        {"samples": [{"x": 0.5 + 8e-16, "value": 1.0}]}))
        self.assertFalse(fixtures_match({"generator": "old"}, {"generator": "new"}))
        self.assertFalse(fixtures_match({"degree": 1}, {"degree": 1.0}))

    def test_substantive_drift_and_structural_changes_are_rejected(self):
        self.assertFalse(fixtures_match({"angles": [0.0]}, {"angles": [1e-12]}))
        self.assertFalse(fixtures_match({"angles": [1.0]}, {"angles": [-1.0]}))
        self.assertFalse(fixtures_match({"angles": [1.0]}, {"angles": [1.0, 2.0]}))
        self.assertFalse(fixtures_match({"angles": [1.0]}, {"different": [1.0]}))

    def test_nonfinite_results_are_always_rejected(self):
        for value in (math.inf, -math.inf, math.nan):
            with self.subTest(value=value):
                self.assertFalse(fixtures_match({"angles": [value]}, {"angles": [value]}))


if __name__ == "__main__":
    unittest.main()
