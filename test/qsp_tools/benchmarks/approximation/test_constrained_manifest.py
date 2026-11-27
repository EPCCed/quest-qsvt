"""Constrained candidates share the declared problem and existing runner seam."""
from fractions import Fraction
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from approximation_campaign import digest, load_manifest, plan_campaign
from materialize_constrained import make_manifest


class ConstrainedManifest(unittest.TestCase):
    def test_four_families_keep_the_same_bound_and_normalized_objective(self):
        manifest = make_manifest()
        self.assertEqual(manifest["manifest_id"], "constrained-minimax-v1")
        self.assertEqual({case["family"] for case in manifest["cases"]},
                         {"inverse", "sign", "spectral_filter", "hamiltonian"})
        methods = {"constrained_lp", "constrained_exchange"}
        for case in manifest["cases"] + manifest["diagnostic_controls"]:
            beta = Fraction(case["constructor_parameters"]["global_bound"])
            self.assertTrue(0 < beta < 1)
            candidates = [c for c in case["candidates"] if c["method"] in methods]
            self.assertEqual({c["method"] for c in candidates}, methods)
            spaces = {}
            for candidate in candidates:
                self.assertNotIn("global_bound", candidate.get("constructor_parameters", {}))
                for component in candidate["components"]:
                    self.assertNotIn("global_bound", component.get("constructor_parameters", {}))
                    self.assertNotIn("raw_coefficients", component)
                    self.assertNotIn("actual_degree", component)
                spaces.setdefault(candidate["method"], []).append(candidate["components"])
            self.assertEqual(spaces["constrained_lp"], spaces["constrained_exchange"])
            self.assertEqual(Fraction(case["output_scale"]),
                             (1-Fraction(case["strict_slack"]))/Fraction(case["normalization"]))
        self.assertGreaterEqual(len(manifest["diagnostic_controls"]), 2)
        self.assertTrue(all(case["remez_capability"]["comparison_scope"] ==
                            "unconstrained_optimizer_application_comparator"
                            for case in manifest["diagnostic_controls"]))
        manifest["sha256"] = digest(manifest)
        with TemporaryDirectory() as directory:
            path = Path(directory) / "constrained.json"
            path.write_text(json.dumps(manifest))
            loaded = load_manifest(path)
        jobs = plan_campaign(loaded, "smoke", ["sequenced", "hpx"], 2)
        self.assertEqual({job["executor"] for job in jobs}, {"sequenced", "hpx"})
        for job in jobs:
            if job["method"] not in methods:
                continue
            for request in job["components"]:
                self.assertTrue(request["constructor_parameters"]["retain_candidate_on_failure"])
                self.assertFalse(request["raw_coefficients"])


if __name__ == "__main__":
    unittest.main()
