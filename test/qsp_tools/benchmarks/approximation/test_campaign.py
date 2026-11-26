"""Contract checks for the opt-in approximation campaign (no timing assertions)."""
import importlib.util
from pathlib import Path
import unittest

HERE = Path(__file__).resolve().parent


class FrozenManifestContract(unittest.TestCase):
    def test_frozen_baseline_covers_four_workloads_and_declares_comparability(self):
        spec = importlib.util.spec_from_file_location(
            "approximation_campaign", HERE / "approximation_campaign.py")
        campaign = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(campaign)
        manifest = campaign.load_manifest(HERE / "baseline-v1.json")
        self.assertEqual(manifest["schema_version"], "1.0.0")
        cases = manifest["cases"]
        self.assertEqual({case["family"] for case in cases},
                         {"inverse", "sign", "spectral_filter", "hamiltonian"})
        self.assertEqual(len({case["case_id"] for case in cases}), len(cases))
        for case in cases:
            with self.subTest(case=case["case_id"]):
                self.assertTrue(case["fitting_pieces"])
                self.assertGreater(float(campaign.rational(case["output_scale"])), 0)
                self.assertEqual(case["remez_capability"]["status"], "unsupported_request")
                self.assertTrue(case["remez_capability"]["reason_codes"])
                self.assertTrue(case["candidates"])
                for candidate in case["candidates"]:
                    self.assertEqual(candidate["basis"], "Chebyshev")
                    self.assertEqual(candidate["precision"]["digits"], 53)
                    self.assertTrue(candidate["components"])
                    self.assertEqual(len(candidate["sha256"]), 64)
        times = {case["parameters"]["effective_time"] for case in cases
                 if case["family"] == "hamiltonian"}
        self.assertTrue({"0", "-1", "1", "4", "16"}.issubset(times))
        self.assertTrue(any(case["parameters"].get("objective_kind") ==
                            "soft_isolated_peak_suppression" for case in cases))
        self.assertEqual({lane["kind"] for lane in manifest["comparison_lanes"]},
                         {"matched_degree", "matched_normalized_application_accuracy"})


if __name__ == "__main__":
    unittest.main()
