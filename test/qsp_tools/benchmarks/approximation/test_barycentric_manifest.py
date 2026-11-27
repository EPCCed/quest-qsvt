"""The barycentric comparison declares its objective, pairs, and failure lane."""
import json
from pathlib import Path
import unittest

from approximation_campaign import digest, load_manifest, plan_campaign
from materialize_barycentric import make_manifest


class BarycentricManifest(unittest.TestCase):
    def test_frozen_manifest_reproduces_exactly(self):
        expected = make_manifest()
        expected["sha256"] = digest(expected)
        path = Path(__file__).with_name("barycentric-v1.json")
        self.assertEqual(path.read_text(), json.dumps(expected, indent=2) + "\n")
        self.assertEqual(load_manifest(path), expected)

    def test_same_single_interval_objective_and_degree_are_paired(self):
        manifest = make_manifest()
        self.assertEqual(manifest["manifest_id"], "barycentric-remez-v1")
        self.assertEqual({case["target"] for case in manifest["cases"]}, {"cosine", "sine"})
        for case in manifest["cases"]:
            self.assertEqual(case["parity"], "unrestricted")
            self.assertEqual(case["physical_domain"], ["-1", "1"])
            self.assertEqual(case["fitting_pieces"], [{"interval": ["-1", "1"], "target": case["target"]}])
            self.assertEqual(case["objective"], "worst_case_absolute_on_fitting_set")
            self.assertEqual(case["output_scale"], "15/32")
            self.assertEqual(case["normalized_accuracy_threshold"], "1/1000000")
            by_degree = {}
            for candidate in case["candidates"]:
                self.assertEqual(candidate["precision"]["digits"], 53)
                component = candidate["components"][0]
                self.assertEqual(component["route"], "controls")
                self.assertNotIn("raw_coefficients", component)
                by_degree.setdefault(component["degree"], set()).add(candidate["method"])
            self.assertEqual(set(by_degree), {1, 4, 6, 8})
            self.assertTrue(all(methods == {"barycentric_remez", "certified_remez"}
                                for methods in by_degree.values()))
        self.assertEqual(len(manifest["diagnostic_controls"]), 1)
        cap = manifest["diagnostic_controls"][0]
        self.assertEqual(cap["comparison_class"], "resource_failure_not_accuracy_or_speed")
        self.assertEqual({c["components"][0]["degree"] for c in cap["candidates"]}, {32768})
        planned = plan_campaign(manifest, "smoke", ["sequenced", "hpx"], 2)
        selected = [job for job in planned if job["status"] == "planned"]
        self.assertTrue(selected)
        # The shared planner always selects explicit certified comparators.
        # Smoke limits only the new constructor's frozen candidates.
        self.assertTrue(all(job["components"][0]["degree"] == 1
                            for job in selected if job["method"] == "barycentric_remez"))
        self.assertTrue(all(job["case_id"] != cap["case_id"] for job in selected))
        self.assertEqual({job["method"] for job in selected}, {"barycentric_remez", "certified_remez"})


if __name__ == "__main__":
    unittest.main()
