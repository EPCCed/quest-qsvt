"""Reproducible bounded filter inputs with distinct mathematical objectives."""
import json
from pathlib import Path
import unittest

from approximation_campaign import load_manifest, plan_campaign
from materialize_filters import make_manifest

HERE = Path(__file__).resolve().parent


class FilterManifestContract(unittest.TestCase):
    def test_versioned_inputs_reproduce_and_cover_bounded_comparison_lanes(self):
        path = HERE / "analytic-filters-v1.json"
        self.assertEqual(path.read_text(), json.dumps(make_manifest(), indent=2) + "\n")
        manifest = load_manifest(path)
        self.assertEqual(len(manifest["cases"]), 8)
        self.assertEqual({c["parameters"]["objective_kind"] for c in manifest["cases"]},
                         {"sign_outside_transition", "passband_stopband", "hard_isolated_unit_peak"})
        for profile, expected_selected in (("smoke", 48), ("baseline", 80)):
            jobs = plan_campaign(manifest, profile, ["sequenced", "hpx"], 2)
            self.assertEqual(sum(j["status"] == "planned" for j in jobs), expected_selected)
            self.assertEqual({j["executor"] for j in jobs}, {"sequenced", "hpx"})
        for case in manifest["cases"]:
            self.assertEqual(len(case["candidates"]), 4)
            if "shifted" in case["case_id"]:
                self.assertEqual(case["parity"], "unrestricted")
            if case["target"] == "isolated_filter":
                self.assertTrue(case["parameters"]["hard_peak_constraint"])
                self.assertEqual(case["fitting_pieces"][1]["interval"],
                                 [case["target_parameters"]["center"]] * 2)
            else:
                self.assertNotEqual(case["target_parameters"]["transition_width"], "0")
        self.assertEqual({x["kind"] for x in manifest["comparison_lanes"]},
                         {"matched_degree", "matched_normalized_application_accuracy"})


if __name__ == "__main__":
    unittest.main()
