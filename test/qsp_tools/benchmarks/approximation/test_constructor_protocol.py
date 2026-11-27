"""Typed constructed candidates use the same campaign boundary as fixtures."""
from copy import deepcopy
import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from approximation_campaign import digest, load_manifest, plan_campaign

HERE = Path(__file__).resolve().parent


class ConstructorProtocol(unittest.TestCase):
    def test_barycentric_protocol_preserves_ordered_reference_points_and_conversion_controls(self):
        manifest = deepcopy(load_manifest(HERE / "baseline-v1.json"))
        case = deepcopy(manifest["diagnostic_controls"][0])
        candidate = {"candidate_id": "barycentric", "method": "barycentric_remez",
            "constructor_parameters": {"initial_references": ["-1", "-1/2", "1/2", "1"],
                "conversion_tolerance": "1/10000000000", "max_evaluation_condition": "1000000"},
            "components": [{"name": "real", "route": "controls", "parity": "unrestricted", "degree": 2}]}
        candidate["sha256"] = digest(candidate)
        case["candidates"] = [candidate]
        manifest["cases"], manifest["diagnostic_controls"] = [case], []
        manifest["sha256"] = digest({k: v for k, v in manifest.items() if k != "sha256"})
        with TemporaryDirectory() as directory:
            path = Path(directory) / "barycentric.json"
            path.write_text(json.dumps(manifest))
            loaded = load_manifest(path)
        request = plan_campaign(loaded, "smoke", ["sequenced"], 2)[0]["components"][0]
        self.assertEqual(request["method"], "barycentric_remez")
        self.assertEqual(request["constructor_parameters"], {
            "initial_references": [-1.0, -0.5, 0.5, 1.0],
            "conversion_tolerance": 1e-10, "max_evaluation_condition": 1e6})

    def test_explicit_paired_remez_replaces_only_implicit_comparator(self):
        manifest = deepcopy(load_manifest(HERE / "baseline-v1.json"))
        case = deepcopy(next(c for c in manifest["cases"] if c["family"] == "hamiltonian"))
        candidate = {"candidate_id": "paired-remez", "method": "certified_remez",
            "components": [{"name": name, "target": "hamiltonian_"+name,
                "parity": "unrestricted", "route": "phases", "degree": degree}
                for name, degree in (("cosine", 8), ("sine", 9))]}
        candidate["sha256"] = digest(candidate)
        case["candidates"] = [candidate]
        manifest["cases"], manifest["diagnostic_controls"] = [case], []
        manifest["sha256"] = digest({k: v for k, v in manifest.items() if k != "sha256"})
        with TemporaryDirectory() as directory:
            path = Path(directory) / "paired-remez.json"
            path.write_text(json.dumps(manifest))
            loaded = load_manifest(path)
        jobs = plan_campaign(loaded, "smoke", ["sequenced"], 2)
        self.assertEqual(len(jobs), 1)
        self.assertEqual([x["target"] for x in jobs[0]["components"]],
                         ["hamiltonian_cosine", "hamiltonian_sine"])
        self.assertTrue(all(x["parity"] == "unrestricted" for x in jobs[0]["components"]))

    def test_plan_records_the_scale_computed_from_native_normalization_inputs(self):
        manifest = deepcopy(load_manifest(HERE / "baseline-v1.json"))
        case = deepcopy(manifest["cases"][0])
        case.update(normalization="1", strict_slack="2/3", output_scale="1/3")
        manifest["cases"], manifest["diagnostic_controls"] = [case], []
        request = plan_campaign(manifest, "smoke", ["sequenced"], 2)[0]["components"][0]
        # Binary64 subtraction from rounded 2/3 differs by one ulp from rounded 1/3.
        self.assertEqual(request["strict_slack"].hex(), "0x1.5555555555555p-1")
        self.assertEqual(request["output_scale"].hex(), "0x1.5555555555556p-2")

    def test_constrained_methods_preserve_the_normalized_global_bound_and_optimizer_controls(self):
        manifest = deepcopy(load_manifest(HERE / "baseline-v1.json"))
        case = deepcopy(next(c for c in manifest["cases"] if c["family"] == "sign"))
        case["candidates"] = []
        for method in ("constrained_lp", "constrained_exchange"):
            candidate = {"candidate_id": method, "method": method,
                         "constructor_parameters": {"global_bound": "7/8", "optimizer_tolerance": "1/10000000000",
                                                    "sampling_nodes": 17, "separation_nodes": 65,
                                                    "max_optimizer_iterations": 128, "retain_candidate_on_failure": True},
                         "components": [{"name": "real", "route": "phases", "parity": "odd", "degree": 3}]}
            candidate["sha256"] = digest(candidate)
            case["candidates"].append(candidate)
        manifest["cases"], manifest["diagnostic_controls"] = [case], []
        manifest["sha256"] = digest({k: v for k, v in manifest.items() if k != "sha256"})
        with TemporaryDirectory() as directory:
            path = Path(directory) / "constrained.json"
            path.write_text(json.dumps(manifest))
            loaded = load_manifest(path)
        jobs = plan_campaign(loaded, "smoke", ["sequenced"], 2)
        for job in jobs[:2]:
            parameters = job["components"][0]["constructor_parameters"]
            self.assertEqual(parameters["global_bound"], 0.875)
            self.assertEqual(parameters["optimizer_tolerance"], 1e-10)
            self.assertEqual(parameters["separation_nodes"], 65)
            self.assertEqual(parameters["max_optimizer_iterations"], 128)
            self.assertIs(parameters["retain_candidate_on_failure"], True)

    def test_baseline_bytes_and_request_identities_remain_immutable(self):
        # Qualified .25 campaign at 8d6a87d, both policies, two HPX workers.
        self.assertEqual(hashlib.sha256((HERE / "baseline-v1.json").read_bytes()).hexdigest(),
                         "f1e08938578ade0321181f4159d9210459506016ec840f9b9153213fa5a87736")
        manifest = load_manifest(HERE / "baseline-v1.json")
        jobs = plan_campaign(manifest, "smoke", ["sequenced", "hpx"], 2)
        identities = [component["request_sha256"] for job in jobs for component in job["components"]]
        self.assertEqual(digest(identities),
                         "cdd06a9ddccc9325cf79dd433d4056f5409afa5a108730d1df47abcc88a0e956")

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
