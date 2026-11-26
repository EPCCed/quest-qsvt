"""Typed constructed candidates use the same campaign boundary as fixtures."""
from copy import deepcopy
from pathlib import Path
import unittest

from approximation_campaign import digest, load_manifest, plan_campaign

HERE = Path(__file__).resolve().parent


class ConstructorProtocol(unittest.TestCase):
    def test_plan_transfers_typed_parameters_and_component_interpretation(self):
        manifest = deepcopy(load_manifest(HERE / "baseline-v1.json"))
        case = deepcopy(next(c for c in manifest["cases"] if c["family"] == "hamiltonian"))
        case["target_parameters"] = {
            "effective_time": "-3/2", "map_center": "0", "map_radius": "1"}
        case["candidates"] = [{
            "candidate_id": "typed-constructor", "method": "jacobi_anger_fixed",
            "constructor_parameters": {"degree_mode": "fixed", "max_degree": 64,
                                       "approximation_tolerance": "1/1000"},
            "components": [{"name": "sine", "target": "hamiltonian_sine",
                            "parity": "odd", "route": "phases", "degree": 6}]}]
        manifest["cases"], manifest["diagnostic_controls"] = [case], []
        jobs = plan_campaign(manifest, "smoke", ["sequenced"], 2)
        request = jobs[0]["components"][0]
        self.assertEqual(request["target_parameters"]["effective_time"], -1.5)
        self.assertEqual(request["constructor_parameters"]["max_degree"], 64)
        self.assertEqual(request["constructor_parameters"]["approximation_tolerance"], 0.001)
        self.assertEqual(request["target"], "hamiltonian_sine")
        self.assertEqual(request["parity"], "odd")
        self.assertEqual(request["degree"], 6)
        self.assertEqual(request["raw_coefficients"], [])
        self.assertEqual(request["request_sha256"],
                         digest({k: v for k, v in request.items() if k != "request_sha256"}))


if __name__ == "__main__":
    unittest.main()
