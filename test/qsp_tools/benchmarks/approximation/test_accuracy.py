"""Independent application-analysis seam, using a worked constant response."""
import importlib.util
from pathlib import Path
import unittest


class IndependentAccuracyContract(unittest.TestCase):
    def test_constant_phase_preserves_scale_and_rejects_phase_alignment(self):
        spec = importlib.util.spec_from_file_location(
            "approximation_accuracy", Path(__file__).with_name("approximation_accuracy.py"))
        accuracy = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(accuracy)
        case = {"case_id": "constant", "family": "spectral_filter", "output_scale": "1/2",
                "standard_map": {"center": "0", "radius": "1"}, "parameters": {},
                "fitting_pieces": [{"interval": ["-1", "1"], "target": "one"}],
                "normalized_accuracy_threshold": "1/1000000"}
        record = {"name": "real", "route": "phases", "status": "completed",
                  "numerical_completed": True, "execution_failure": None,
                  "stored_coefficients": ["0x1p-1"],
                  # pi/6 rounded to binary64: the imaginary 00 response is 1/2.
                  "phases": ["0x1.0c152382d7366p-1"], "controls": []}
        reference = {"decimal_digits": 60, "samples_per_piece": 5,
                     "response_samples": 5, "response_tolerance": "1/10000000"}
        result = accuracy.validate_candidate(case, [record], reference)
        self.assertEqual(result["kind"], "sampled_observation")
        self.assertIsNone(result["uniform_upper_bound"])
        self.assertLess(float(result["normalized_application_error"]), 1e-15)
        self.assertAlmostEqual(float(result["success_mass"]), .25)
        self.assertEqual(result["rho"], "1")
        self.assertTrue(result["accuracy_accepted"])
        # The opposite global phase is observably different: no phase alignment.
        record["phases"] = ["-0x1.0c152382d7366p-1"]
        corrupted = accuracy.validate_candidate(case, [record], reference)
        self.assertGreater(float(corrupted["normalized_application_error"]), 1.99)
        self.assertFalse(corrupted["accuracy_accepted"])


if __name__ == "__main__":
    unittest.main()
