"""Reproducible bounded filter inputs with distinct mathematical objectives."""
import hashlib
import json
from pathlib import Path
import unittest

from approximation_campaign import load_manifest, plan_campaign
from materialize_filters import make_manifest

HERE = Path(__file__).resolve().parent


class FilterManifestContract(unittest.TestCase):
    def test_screened_v2_appends_candidates_without_replacing_v1(self):
        original = load_manifest(HERE / "analytic-filters-v1.json")
        self.assertEqual(hashlib.sha256((HERE / "analytic-filters-v1.json").read_bytes()).hexdigest(),
                         "3736cd005f7bbce23301004ce7cb3327b365ea927b12049ad20c43d36a6766ad")
        expanded = make_manifest(version=2)
        self.assertEqual(expanded["manifest_id"], "analytic-filters-v2")
        self.assertEqual((HERE / "analytic-filters-v2.json").read_text(),
                         json.dumps(expanded, indent=2) + "\n")
        for before, after in zip(original["cases"], expanded["cases"], strict=True):
            self.assertEqual({k: v for k, v in before.items() if k != "candidates"},
                             {k: v for k, v in after.items() if k != "candidates"})
            self.assertEqual(after["candidates"][:len(before["candidates"])], before["candidates"])
            self.assertEqual(len({c["candidate_id"] for c in after["candidates"]}), len(after["candidates"]))
        self.assertEqual(sum(len(c["candidates"]) for c in expanded["cases"]), 40)
        planned = plan_campaign(load_manifest(HERE / "analytic-filters-v2.json"), "baseline", ["sequenced", "hpx"], 2)
        self.assertEqual(sum(j["status"] == "planned" for j in planned), 96)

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
