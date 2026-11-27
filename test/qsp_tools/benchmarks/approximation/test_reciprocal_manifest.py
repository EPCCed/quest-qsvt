"""Versioned reciprocal promises and normalization comparisons."""
from fractions import Fraction as Q
import hashlib
import json
from pathlib import Path
import unittest

from approximation_campaign import load_manifest, plan_campaign, typed_parameters
from materialize_reciprocals import make_manifest

HERE = Path(__file__).resolve().parent


class ReciprocalManifestContract(unittest.TestCase):
    def test_frozen_requests_preserve_physical_inverse_and_degree_accounting(self):
        self.assertEqual(hashlib.sha256((HERE / "baseline-v1.json").read_bytes()).hexdigest(),
                         "f1e08938578ade0321181f4159d9210459506016ec840f9b9153213fa5a87736")
        manifest = make_manifest()
        self.assertEqual((HERE / "reciprocals-v1.json").read_text(),
                         json.dumps(manifest, indent=2) + "\n")
        loaded = load_manifest(HERE / "reciprocals-v1.json")
        self.assertEqual(len(loaded["cases"]), 7)
        jobs = plan_campaign(loaded, "baseline", ["sequenced", "hpx"], 2)
        self.assertEqual(sum(j["status"] == "planned" for j in jobs), 82)
        self.assertEqual(sum(j["method"] == "certified_remez" for j in jobs), 14)
        for case in manifest["cases"]:
            radius = Q(case["standard_map"]["radius"])
            gap = Q(case["target_parameters"]["gap"])
            self.assertEqual(list(map(Q, case["physical_domain"])), [-radius, radius])
            self.assertEqual([list(map(Q, p["interval"])) for p in case["fitting_pieces"]],
                             [[-radius, -gap], [gap, radius]])
            self.assertEqual({p["target"] for p in case["fitting_pieces"]}, {"inverse"})
            self.assertEqual(Q(case["output_scale"]),
                             (1-Q(case["strict_slack"]))/Q(case["normalization"]))
            self.assertEqual(case["parity"], "odd")
            self.assertEqual(case["remez_capability"]["status"], "unsupported_request")
            for candidate in case["candidates"]:
                component = candidate["components"][0]
                self.assertNotIn("raw_coefficients", component)
                self.assertEqual(component["degree"] % 2, 1)
                if candidate["method"] == "windowed_inverse":
                    window_degree = candidate["constructor_parameters"]["window_degree"]
                    self.assertEqual(window_degree % 2, 0)
                    self.assertGreaterEqual(window_degree, 2)
                    self.assertLess(window_degree, component["degree"])
        self.assertEqual({c["parameters"]["normalization_role"] for c in loaded["cases"]},
                         {"growth_stress", "conservative_comparison"})
        self.assertEqual(max(c["components"][0]["degree"] for case in loaded["cases"]
                             for c in case["candidates"]), 511)

    def test_window_degree_is_an_integer_parameter(self):
        self.assertEqual(typed_parameters({"window_degree": 8}, "constructor_parameters"),
                         {"window_degree": 8})
        for value in (True, 2.5, "4", -2):
            with self.assertRaises(ValueError):
                typed_parameters({"window_degree": value}, "constructor_parameters")


if __name__ == "__main__":
    unittest.main()
