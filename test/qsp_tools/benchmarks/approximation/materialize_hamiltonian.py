"""Prepare a separate versioned Hamiltonian constructor comparison manifest.

Only requests are generated here. No polynomial coefficients or measured
accuracy/performance results are manufactured, and baseline-v1 is untouched.
"""
from copy import deepcopy
from fractions import Fraction
import json
from pathlib import Path

from approximation_campaign import digest, load_manifest

HERE = Path(__file__).resolve().parent


def candidate(method, degree, tolerance=False):
    value = {"candidate_id": method.replace("_", "-"), "method": method,
             "basis": "Chebyshev", "constructor_parameters": {
                 "degree_mode": "tolerance" if tolerance else "fixed",
                 "max_degree": 100, "approximation_tolerance": "1/1000000"},
             "components": [{"name": name, "target": "hamiltonian_"+name,
                 "parity": "unrestricted" if method == "certified_remez" else parity,
                 "route": "phases", "degree":
                    degree-(degree % 2 != wanted) if method == "certified_remez" and degree else degree}
                 for name, parity, wanted in (("cosine", "even", 0), ("sine", "odd", 1))]}
    value["sha256"] = digest(value)
    return value


def make_manifest():
    baseline = load_manifest(HERE / "baseline-v1.json")
    template = next(case for case in baseline["cases"] if case["family"] == "hamiltonian")
    manifest = {key: deepcopy(baseline[key]) for key in
                ("schema_version", "comparison_lanes", "reference", "cost_model")}
    manifest.update({"manifest_id": "hamiltonian-constructors-v1", "cases": [],
        "diagnostic_controls": [], "baseline_policy": "baseline-v1 bytes and requests remain immutable",
        "numerical_profile": {"analysis": deepcopy(baseline["numerical_profile"]["analysis"]),
            "completion_tolerance": 2e-12, "max_coefficients": 512,
            "max_grid_size": 131072, "max_workspace_bytes": 67108864,
            "max_work": 1073741824, "max_iterations": 40},
        "smoke": {"warmups": 0, "samples": 1, "candidate_limit": 6, "rss_pairs": 1,
                  "claim": "correctness_and_bounded_measurements_no_default_selection"},
        "baseline": {"warmups": 1, "samples": 3, "candidate_limit": 6, "rss_pairs": 2},
        "ranking": "no speedup or default-method selection is presumed"})
    manifest["comparison_lanes"][1]["selection"] = "first_candidate_per_method_meeting_independent_sampled_application_accuracy"
    manifest["comparison_lanes"][1]["is_tolerance_solver"] = False
    manifest["cost_model"]["physical_validation"] = "separate coherent QuEST SELECT on complex Hermitian matrix with unequal eigenvalue magnitudes"
    for time, degree in ((0, 0), (-1, 8), (1, 8), (4, 14), (16, 32), (64, 89)):
        case = deepcopy(template)
        case.update({"case_id": "hamiltonian-constructors-tau-"+str(time).replace("-", "minus-"),
            "parameters": {"effective_time": str(time), "encoding_alpha": "2",
                           "physical_time": str(Fraction(time, 2))},
            "target_parameters": {"effective_time": str(time), "map_center": "0", "map_radius": "1"},
            "normalized_accuracy_threshold": "1/1000000",
            "remez_capability": {"status": "supported", "reason_codes": [],
                "scope": "unrestricted full-interval construction then ordinary phase admission; no parity projection in constructor"},
            "candidates": [candidate("jacobi_anger_fixed", degree),
                           candidate("jacobi_anger_kapteyn", degree, True),
                           candidate("jacobi_anger_factorial", degree, True),
                           candidate("interpolation_extrema_fft", degree),
                           candidate("interpolation_roots_fft", degree),
                           candidate("certified_remez", degree)]})
        # Zero and negative time are application controls, still executed under
        # both profiles and policies. They never masquerade as positive-time bounds.
        manifest["diagnostic_controls" if time <= 0 else "cases"].append(case)
    manifest["sha256"] = digest(manifest)
    return manifest


if __name__ == "__main__":
    print(json.dumps(make_manifest(), indent=2))
