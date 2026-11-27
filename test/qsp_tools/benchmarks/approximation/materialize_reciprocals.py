"""Freeze typed reciprocal comparison inputs without running a constructor."""
from copy import deepcopy
from fractions import Fraction as Q
import json
from pathlib import Path

from approximation_campaign import digest

HERE = Path(__file__).resolve().parent


def candidate(method, degree, window_degree, smoothing):
    value = {"candidate_id": f"{method}-degree-{degree}", "method": method,
             "basis": "Chebyshev",
             "precision": {"format": "hex_binary64", "radix": 2, "digits": 53,
                           "min_exponent": -1021, "max_exponent": 1024, "subnormals": True},
             "source": {"kind": "native_bounded_comparison_prototype",
                        "generator": "materialize_reciprocals.py", "version": 1,
                        "formula": "explicit_absolute_minimax" if method == "sunderhauf_reciprocal"
                                   else "full_geometric_inverse_times_finite_erf_highpass"},
             "components": [{"name": "real", "route": "phases", "parity": "odd", "degree": degree}],
             "constructor_parameters": {"degree_mode": "fixed", "max_degree": 511}}
    if method == "windowed_inverse":
        value["constructor_parameters"].update(window_degree=window_degree, smoothing=str(smoothing))
        value["source"].update(
            inverse_degree=degree-window_degree,
            window_edge="3/4 of normalized gap",
            window_bound="outward coefficient-L1 upper bound L on stored window; W/L with compensation L",
            normalization="whole product normalization belongs to the case; no second hidden window division",
            source_theorem_scope="fixed degrees do not inherit Martyn coupled epsilon and cutoff choices")
    value["sha256"] = digest(value)
    return value


def make_case(name, gap, normalization, schedule, radius=Q(1), stress=False):
    return {"case_id": name, "family": "inverse", "target": "inverse",
            "profiles": ["smoke", "baseline"],
            "physical_domain": [str(-radius), str(radius)],
            "standard_map": {"center": "0", "radius": str(radius)},
            "parity_coordinate": "standard_map", "parity": "odd",
            "fitting_pieces": [{"interval": [str(-radius), str(-gap)], "target": "inverse"},
                               {"interval": [str(gap), str(radius)], "target": "inverse"}],
            "target_parameters": {"map_center": "0", "map_radius": str(radius),
                                  "center": "0", "gap": str(gap)},
            "parameters": {"gap": str(gap), "physical_radius": str(radius),
                           "normalization_role": "growth_stress" if stress else "conservative_comparison",
                           "physical_target": "1/x", "normalized_gap": str(gap/radius)},
            "objective": "worst_case_absolute_on_fitting_set",
            "objective_evidence": "independent_sampled_maximum_not_uniform_bound",
            "normalization": str(normalization), "strict_slack": "1/16",
            "output_scale": str(Q(15, 16)/normalization),
            "required_contractivity_margin": "1/32", "normalized_accuracy_threshold": "1/4",
            "remez_capability": {"status": "unsupported_request",
                                 "reason_codes": ["parity_requirement", "fitting_set_not_full_physical_domain"]},
            "candidates": [candidate(method, degree, window_degree, smoothing)
                           for degree, window_degree, smoothing in schedule
                           for method in ("sunderhauf_reciprocal", "windowed_inverse")]}


def make_manifest():
    baseline = json.loads((HERE / "baseline-v1.json").read_text())
    cases = [
        make_case("reciprocal-half-growth", Q(1, 2), Q(2), [(15, 8, 4), (31, 16, 8)], stress=True),
        make_case("reciprocal-half-normalized", Q(1, 2), Q(8), [(15, 8, 4), (31, 16, 8), (63, 32, 8)]),
        make_case("reciprocal-quarter-growth", Q(1, 4), Q(4), [(31, 16, 8), (63, 32, 12)], stress=True),
        make_case("reciprocal-quarter-normalized", Q(1, 4), Q(16), [(31, 16, 8), (127, 64, 16), (255, 128, 24)]),
        make_case("reciprocal-eighth-normalized", Q(1, 8), Q(32), [(63, 32, 12), (255, 64, 24), (511, 128, 28)]),
        make_case("reciprocal-narrow-normalized", Q(1, 64), Q(128), [(63, 32, 16), (255, 128, 30)]),
        make_case("reciprocal-physical-nondyadic", Q(3, 10), Q(16), [(31, 16, 8), (255, 128, 24)], radius=Q(13, 10))]
    manifest = {key: deepcopy(baseline[key]) for key in (
        "schema_version", "comparison_lanes", "numerical_profile", "reference", "cost_model")}
    manifest.update(manifest_id="reciprocals-v1", cases=cases, diagnostic_controls=[],
                    smoke={"warmups": 0, "samples": 1, "candidate_limit": 2, "rss_pairs": 1,
                           "claim": "bounded_feasibility_and_correctness_only"},
                    baseline={"warmups": 0, "samples": 3, "candidate_limit": 6, "rss_pairs": 1},
                    ranking="no default adoption; compare only declared matching lanes",
                    comparison_limitations="CertifiedRemez has no supported odd disconnected fitting seam; constrained comparison is a separate prototype task",
                    normalization_pairs=[["reciprocal-half-growth", "reciprocal-half-normalized"],
                                         ["reciprocal-quarter-growth", "reciprocal-quarter-normalized"]],
                    error_decomposition="separate inverse absolute, scaled-output, residual, coefficient-transfer, global-growth and application observations",
                    budget={"case_count": 7, "native_candidates_per_executor": 34,
                            "unsupported_remez_rows_per_executor": 7,
                            "maximum_requested_degree": 511, "adaptive_search": False})
    manifest["numerical_profile"].update(max_coefficients=1024, max_grid_size=16384,
                                        max_workspace_bytes=67108864, max_work=16777216)
    manifest["sha256"] = digest(manifest)
    return manifest


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=HERE / "reciprocals-v1.json")
    args = parser.parse_args()
    args.output.write_text(json.dumps(make_manifest(), indent=2) + "\n")
