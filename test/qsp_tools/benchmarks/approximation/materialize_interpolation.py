"""Generate only the separate, versioned interpolation comparison inputs."""
import argparse
import json
from pathlib import Path

from approximation_campaign import digest


def candidate(grid, degree, mode="fixed", cap=64):
    value = {"candidate_id": f"{grid}-{mode}-{degree}",
             "method": f"interpolation_{grid}_fft", "basis": "Chebyshev",
             "constructor_parameters": {"degree_mode": mode,
                 "degree_schedule": "doubling", "max_degree": cap,
                 "sampling_nodes": 129, "approximation_tolerance": "1/512",
                 "coefficient_tolerance": "1/1000000000000",
                 "resolution_policy": "coefficient_envelope" if mode == "tolerance" else "sampled"},
             "components": [],
             "source": {"kind": "native_point_callable", "uniform_proof": False}}
    return value


def make_case(case_id, family, target, parity, *, domain=("-1", "1"),
              center="0", radius="1", time="8", diagnostic=False):
    value = {"case_id": case_id, "family": family, "target": target,
             "profiles": ["smoke", "baseline"], "physical_domain": list(domain),
             "standard_map": {"center": center, "radius": radius},
             "target_parameters": {"map_center": center, "map_radius": radius},
             "fitting_pieces": [{"interval": list(domain), "target": target}],
             "parity": parity, "normalization": "4", "strict_slack": "1/16",
             "output_scale": "15/64", "required_contractivity_margin": "1/32",
             "objective": "worst_case_absolute_on_fitting_set",
             "objective_evidence": "independent_sampled_maximum_not_uniform_bound",
             "normalized_accuracy_threshold": "1/50",
             "parameters": {}, "remez_degree": 8,
             "remez_capability": {"status": "unsupported_request",
                 "reason_codes": ["general_point_callable_or_parity_not_supported_by_baseline_adapter"]},
             "candidates": []}
    if target == "inverse":
        value["remez_capability"] = {"status": "unsupported_target_adapter",
                                    "reason_codes": ["inverse_target_adapter_unavailable"]}
    if family == "hamiltonian":
        value["target_parameters"]["effective_time"] = time
        value["parameters"] = {"effective_time": time, "encoding_alpha": "1",
                               "physical_time": time}
    for grid in ("extrema", "roots"):
        configurations = [(4, "tolerance")] if diagnostic else [(8, "fixed"), (32, "fixed"), (4, "tolerance")]
        for degree, mode in configurations:
            item = candidate(grid, degree, mode, cap=8 if diagnostic else 64)
            if diagnostic:
                item["constructor_parameters"]["approximation_tolerance"] = "1/100000000000000000000"
            if family == "hamiltonian":
                item["components"] = [{"name": name, "route": "phases",
                    "target": f"hamiltonian_{name}", "parity": component_parity,
                    "degree": degree} for name, component_parity in (("cosine", "even"), ("sine", "odd"))]
            else:
                item["components"] = [{"name": "real", "route": "controls" if parity == "unrestricted" else "phases",
                                       "target": target, "parity": parity, "degree": degree}]
            item["sha256"] = digest(item)
            value["candidates"].append(item)
    return value


def manifest():
    value = {"schema_version": "1.0.0", "manifest_id": "approximation-interpolation-v1",
        "comparison_lanes": [{"kind": "matched_degree", "degree": "actual_stored_nonzero_degree", "padding_allowed": False},
            {"kind": "matched_normalized_application_accuracy", "acceptance": "sampled_fitting_and_normalized_output_error",
             "selection": "first_run_candidate_meeting_threshold", "is_tolerance_solver": False}],
        "numerical_profile": {"analysis": {"phase_certificate": False, "phase_total_certificate": False,
            "reflection_certificate": False, "fast_diagnostic": False}, "completion_tolerance": 2e-12,
            "max_coefficients": 32768, "max_grid_size": 1048576, "max_workspace_bytes": 268435456,
            "max_work": 8589934592, "max_iterations": 10},
        "smoke": {"warmups": 0, "samples": 1, "candidate_limit": 6, "rss_pairs": 1,
                  "claim": "correctness_and_protocol_only"},
        "baseline": {"warmups": 1, "samples": 5, "candidate_limit": 6, "rss_pairs": 3},
        "reference": {"decimal_digits": 60, "samples_per_piece": 257, "response_samples": 33,
                      "uniform_proof": False, "response_tolerance": "1/10000000"},
        "target_definitions": {"inverse": "1/x on [1/2,1]",
            "hamiltonian": "exp(-i*8*y), paired cosine and sine",
            "absolute": "abs(y)", "cosine_sum64": "sum(cos(k*y)/k^2,k=1..64)",
            "tanh16": "tanh(16*y)", "standard_coordinate": "y=(x-map_center)/map_radius"},
        "resolution_policy": {"fixed": "no chopping; suffix-envelope resolution recorded",
            "tolerance": "noise-aware suffix-envelope chopping plus unchanged independent sampled criterion",
            "algorithm": "experimental suffix envelope, not standardChop",
            "sample_schedule": "degree doubling, root grids share rational-angle nodes including midpoint",
            "sample_cache": "only previous completed grid, transactional replacement",
            "retention": "native none; public common search tests exercise optional last/best/history",
            "backend_scratch": "unavailable; explicit arrays and fresh-process RSS reported separately"},
        "cost_model": {"operator": "diagonal Hermitian block encoding of standard coordinate",
            "input": "fitting-piece endpoints/midpoints", "hamiltonian": "equal-weight cosine - i*sine LCU, rho=1/2",
            "query_unit": "controlled signal-or-adjoint application", "repeat_model": "independent trials, queries/success_mass",
            "amplitude_amplification": "not modeled", "hardware_circuit_execution": False},
        "ranking": "no default or grid selection; measured comparison supports later integration decision",
        "cases": [make_case("interpolation-analytic-inverse", "inverse", "inverse", "unrestricted",
                            domain=("1/2", "1"), center="3/4", radius="1/4"),
                  make_case("interpolation-oscillatory-hamiltonian", "hamiltonian", "hamiltonian", "component_even_odd"),
                  make_case("interpolation-limited-smoothness", "spectral_filter", "absolute", "even"),
                  make_case("interpolation-costly-callable", "spectral_filter", "cosine_sum64", "even"),
                  make_case("interpolation-narrow-transition", "sign", "tanh16", "odd")],
        "diagnostic_controls": [make_case("interpolation-degree-exhaustion", "sign", "tanh16", "odd", diagnostic=True)]}
    value["sha256"] = digest(value)
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    path = Path(__file__).with_name("interpolation-v1.json")
    text = json.dumps(manifest(), indent=2) + "\n"
    if args.check:
        if path.read_text() != text:
            raise SystemExit("interpolation-v1.json differs from its generator")
    else:
        path.write_text(text)


if __name__ == "__main__":
    main()
