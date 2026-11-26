"""Versioned inputs for the explicit single-interval barycentric comparison."""
from copy import deepcopy
import json
from pathlib import Path

from approximation_campaign import digest

HERE = Path(__file__).resolve().parent


def candidate(method, target, degree):
    value = {
        "candidate_id": f"{method}-degree-{degree}", "method": method,
        "basis": "Chebyshev",
        "precision": {"format": "hex_binary64", "radix": 2, "digits": 53,
                      "min_exponent": -1021, "max_exponent": 1024, "subnormals": True},
        "source": {"kind": "native_bounded_comparison", "version": 1,
                   "generator": "materialize_barycentric.py"},
        "components": [{"name": "real", "target": target, "parity": "unrestricted",
                        "route": "controls", "degree": degree}]}
    if method == "barycentric_remez":
        value["constructor_parameters"] = {
            "degree_mode": "fixed", "optimizer_tolerance": "1/1000000000000",
            "conversion_tolerance": "1/10000000000", "max_evaluation_condition": "1000000000000",
            "max_optimizer_iterations": 10, "sampling_nodes": 1025}
    value["sha256"] = digest(value)
    return value


def make_manifest():
    value = json.loads((HERE / "baseline-v1.json").read_text())
    value.pop("sha256")
    templates = {case["target"]: case for case in value["diagnostic_controls"]}
    cases = []
    for target in ("cosine", "sine"):
        case = deepcopy(templates[target])
        case.update(
            case_id="barycentric-unit-interval-" + target,
            profiles=["smoke", "baseline"],
            objective="worst_case_absolute_on_fitting_set",
            objective_evidence="independent_sampled_maximum_not_uniform_bound",
            normalized_accuracy_threshold="1/1000000",
            target_parameters={"map_center": "0", "map_radius": "1", "effective_time": "1"},
            candidates=[candidate(method, target, degree) for degree in (1, 4, 6, 8)
                        for method in ("barycentric_remez", "certified_remez")])
        case.pop("remez_degree", None)
        cases.append(case)
    cap = deepcopy(cases[0])
    cap.update(case_id="barycentric-degree-cap-32768", profiles=["baseline"],
               comparison_class="resource_failure_not_accuracy_or_speed",
               candidates=[candidate(method, "cosine", 32768)
                           for method in ("barycentric_remez", "certified_remez")])
    value.update(
        manifest_id="barycentric-remez-v1", cases=cases, diagnostic_controls=[cap],
        method_scope={
            "supported": "real sine and cosine on one complete interval, unrestricted parity, absolute error",
            "unsupported": ["parity_constraints", "positive_weights", "disconnected_fitting_sets"],
            "barycentric_stopping": "finite-search stored-polynomial error spread, absolute normalized tolerance 1e-12",
            "certified_remez_stopping": "existing outward uniform/optimality analysis, raw absolute plus relative tolerance 1e-12",
            "comparison_acceptance": "same independent normalized fitting and application threshold; stopping policies remain distinct",
            "construction_cost": "all leveling, extrema search, stored conversion and numerical validation; selected certified Remez includes certification",
            "conversion_observation": "finite-sample discrepancy of rounded trial evaluator and actual stored Chebyshev coefficients"},
        ranking="measured recommendation requires baseline, independent accuracy, failures, and complete cost records")
    value["smoke"].update(candidate_limit=2)
    value["baseline"].update(candidate_limit=8)
    value["reference"].update(samples_per_piece=257)
    return value


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=HERE / "barycentric-v1.json")
    args = parser.parse_args()
    result = make_manifest()
    result["sha256"] = digest(result)
    args.output.write_text(json.dumps(result, indent=2) + "\n")
