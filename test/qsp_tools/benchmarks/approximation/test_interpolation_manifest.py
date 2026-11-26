"""Versioned interpolation comparison protocol, independent of baseline-v1."""
from pathlib import Path
import unittest

from approximation_campaign import load_manifest, plan_campaign


class InterpolationManifest(unittest.TestCase):
    def test_each_workload_has_paired_fixed_and_bounded_grid_candidates(self):
        manifest = load_manifest(Path(__file__).with_name("interpolation-v1.json"))
        self.assertEqual(len(manifest["cases"]), 5)
        self.assertEqual({case["family"] for case in manifest["cases"]},
                         {"inverse", "sign", "spectral_filter", "hamiltonian"})
        jobs = plan_campaign(manifest, "baseline", ["sequenced"], 2)
        for case in manifest["cases"]:
            rows = [row for row in jobs if row["case_id"] == case["case_id"] and
                    row["method"].startswith("interpolation_")]
            self.assertEqual(len(rows), 6)
            for grid in ("extrema", "roots"):
                selected = [row for row in rows if row["method"] == f"interpolation_{grid}_fft"]
                self.assertEqual(len(selected), 3)
                self.assertEqual([row["components"][0]["degree"] for row in selected], [8, 32, 4])
                self.assertEqual(selected[-1]["components"][0]["constructor_parameters"]["degree_mode"], "tolerance")
                self.assertEqual(selected[-1]["components"][0]["constructor_parameters"]["degree_schedule"], "doubling")
                self.assertTrue(all(row["status"] == "planned" for row in selected))
        self.assertFalse(manifest["reference"]["uniform_proof"])

    def test_inverse_remez_failure_names_the_missing_target_adapter(self):
        manifest = load_manifest(Path(__file__).with_name("interpolation-v1.json"))
        inverse = next(case for case in manifest["cases"] if case["target"] == "inverse")
        self.assertEqual(inverse["remez_capability"]["status"], "unsupported_target_adapter")
        self.assertEqual(inverse["remez_capability"]["reason_codes"], ["inverse_target_adapter_unavailable"])


if __name__ == "__main__":
    unittest.main()
