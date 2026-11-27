"""Freeze a bounded analytic-filter comparison; never run a timed constructor.

Only the explicit binomial hard-peak comparator has offline coefficients.
All analytic candidates carry typed inputs for native construction.
"""
from copy import deepcopy
from fractions import Fraction as Q
import json
from math import comb
from pathlib import Path

from approximation_campaign import digest

HERE = Path(__file__).resolve().parent


def affine_chebyshev(coefficients, slope, offset):
    """Exact rational Chebyshev recurrence, without a monomial conversion."""
    size = len(coefficients)
    previous, current, result = [Q(0)] * size, [Q(0)] * size, [Q(0)] * size
    previous[0] = 1
    result[0] = coefficients[0]
    if size == 1:
        return result
    current[0], current[1] = offset, slope
    for j in range(1, size):
        result = [x + coefficients[j] * y for x, y in zip(result, current)]
        if j == size - 1:
            break
        following = [2 * offset * x - y for x, y in zip(current, previous)]
        for k in range(j + 1):
            following[k + 1] += slope * current[k]
            following[abs(k - 1)] += slope * current[k]
        previous, current = current, following
    return result


def binomial_peak(degree, center):
    ell = degree // 2
    coefficients = [Q(0)] * (degree + 1)
    coefficients[0] = Q(comb(2 * ell, ell), 4 ** ell)
    for k in range(1, ell + 1):
        coefficients[2 * k] = Q(2 * (-1) ** k * comb(2 * ell, ell - k), 4 ** ell)
    radius = 1 + abs(center)
    return [float(x).hex() for x in affine_chebyshev(coefficients, 1 / radius, -center / radius)]


def candidate(method, degree, parity, smoothing=0, center=Q(0)):
    value = {"candidate_id": f"{method}-degree-{degree}", "method": method,
             "basis": "Chebyshev", "precision": {"format": "hex_binary64", "radix": 2,
             "digits": 53, "min_exponent": -1021, "max_exponent": 1024, "subnormals": True},
             "source": {"kind": "native_bounded_comparison_prototype",
                        "generator": "materialize_filters.py", "version": 1},
             "components": [{"name": "real", "route": "controls" if parity == "unrestricted" else "phases",
                             "parity": parity, "degree": degree}]}
    if method == "frozen_chebyshev_fixture":
        value["candidate_id"] = f"binomial-hard-peak-degree-{degree}"
        value["source"].update(kind="exact_rational_chebyshev_recurrence",
                               formula="(1-((x-center)/(1+abs(center)))^2)^(degree/2)",
                               hard_ideal_peak=True, measured_construction=False)
        component = value["components"][0]
        component["raw_coefficients"] = binomial_peak(degree, center)
        component["actual_degree"] = component.pop("degree")
    else:
        value["constructor_parameters"] = {"degree_mode": "fixed", "max_degree": 128,
                                           "smoothing": str(smoothing)}
    value["sha256"] = digest(value)
    return value


def piece(left, right, target):
    return {"interval": [str(left), str(right)], "target": target}


def make_case(name, target, center=Q(0), half_width=Q(0), transition=Q(0), gap=Q(0)):
    parity = "unrestricted" if center else ("odd" if target == "sign" else "even")
    if target == "sign":
        pieces = [piece(-1, center - transition / 2, "minus_one"),
                  piece(center + transition / 2, 1, "one")]
    elif target == "window":
        pieces = [piece(-1, center - half_width - transition / 2, "zero"),
                  piece(center - half_width + transition / 2,
                        center + half_width - transition / 2, "one"),
                  piece(center + half_width + transition / 2, 1, "zero")]
    else:
        pieces = [piece(-1, center - gap, "zero"), piece(center, center, "one"),
                  piece(center + gap, 1, "zero")]
    return {"case_id": name, "family": "sign" if target == "sign" else "spectral_filter",
            "target": target, "profiles": ["smoke", "baseline"],
            "physical_domain": ["-1", "1"], "standard_map": {"center": "0", "radius": "1"},
            "family_map": {"center": str(center), "radius": str(1 + abs(center))},
            "parity_coordinate": "standard_map", "parity": parity, "fitting_pieces": pieces,
            "target_parameters": {"map_center": "0", "map_radius": "1", "center": str(center),
                                  "half_width": str(half_width), "transition_width": str(transition), "gap": str(gap)},
            "parameters": {"objective_kind": "hard_isolated_unit_peak" if target == "isolated_filter" else
                           ("sign_outside_transition" if target == "sign" else "passband_stopband"),
                           "hard_peak_constraint": target == "isolated_filter"},
            "objective": "stopband_norm_subject_to_ideal_raw_unit_peak" if target == "isolated_filter" else
                         "worst_case_absolute_on_fitting_set",
            "objective_evidence": "independent_sampled_maximum_not_uniform_bound",
            "normalization": "2", "strict_slack": "1/16", "output_scale": "15/32",
            "required_contractivity_margin": "1/32", "normalized_accuracy_threshold": "1/4",
            "remez_capability": {"status": "unsupported_request",
                                 "reason_codes": ["fitting_set_not_full_physical_domain"]},
            "candidates": []}


def make_manifest(version=1):
    if version not in (1, 2):
        raise ValueError("unsupported filter manifest version")
    baseline = json.loads((HERE / "baseline-v1.json").read_text())
    cases = []
    specifications = [
        (make_case("analytic-sign-wide", "sign", transition=Q(1, 2)), [(7, 2), (15, 3)]),
        (make_case("analytic-sign-narrow", "sign", transition=Q(1, 16)), [(31, 4), (63, 6)]),
        (make_case("analytic-window-central", "window", half_width=Q(5, 16), transition=Q(1, 8)), [(8, 2), (16, 3)]),
        (make_case("analytic-window-endpoint", "window", half_width=Q(31, 32), transition=Q(1, 32)), [(16, 3), (32, 4)]),
        (make_case("analytic-window-shifted", "window", center=Q(1, 4), half_width=Q(5, 8), transition=Q(5, 32)), [(8, 2), (16, 3)]),
        (make_case("analytic-isolated-central", "isolated_filter", gap=Q(1, 2)), [(8, 0), (16, 0)]),
        (make_case("analytic-isolated-narrow", "isolated_filter", gap=Q(1, 64)), [(16, 0), (32, 0)]),
        (make_case("analytic-isolated-shifted", "isolated_filter", center=Q(1, 4), gap=Q(1, 8)), [(8, 0), (16, 0)])]
    for case, parameters in specifications:
        target = case["target"]
        methods = (["rule_gaussian_sign", "erf_sign"] if target == "sign" else
                   ["rule_gaussian_window", "erf_window"] if target == "window" else
                   ["lin_tong_isolated", "frozen_chebyshev_fixture"])
        for degree, smoothing in parameters:
            case["candidates"].extend(candidate(method, degree, case["parity"], smoothing,
                                                 Q(case["target_parameters"]["center"])) for method in methods)
        cases.append(case)
    manifest = {key: deepcopy(baseline[key]) for key in ("schema_version", "comparison_lanes",
                  "numerical_profile", "reference", "cost_model")}
    manifest.update(manifest_id="analytic-filters-v1", cases=cases, diagnostic_controls=[],
                    smoke={"warmups": 0, "samples": 1, "candidate_limit": 2, "rss_pairs": 1,
                           "claim": "bounded_feasibility_and_correctness_only"},
                    baseline={"warmups": 0, "samples": 3, "candidate_limit": 4, "rss_pairs": 1},
                    ranking="no default adoption; compare only declared matching lanes",
                    error_decomposition="separate offline surrogate/truncation/coefficient/normalization observations",
                    budget={"case_count": 8, "native_candidates_per_executor": 26,
                            "fixture_candidates_per_executor": 6, "unsupported_remez_rows_per_executor": 8,
                            "maximum_requested_degree": 63, "adaptive_search": False})
    manifest["numerical_profile"].update(max_coefficients=256, max_grid_size=16384,
                                        max_workspace_bytes=67108864, max_work=16777216)
    manifest["sha256"] = digest(manifest)
    if version == 2:
        original_hash = manifest.pop("sha256")
        schedule = {"analytic-sign-wide": (15, 4),
                    "analytic-window-central": (32, 8),
                    "analytic-window-shifted": (32, 8),
                    "analytic-window-endpoint": (32, 10)}
        for case in cases:
            if case["case_id"] not in schedule:
                continue
            degree, smoothing = schedule[case["case_id"]]
            for previous in case["candidates"][:2]:
                added = candidate(previous["method"], degree, case["parity"], smoothing,
                                  Q(case["target_parameters"]["center"]))
                added.pop("sha256")
                added["candidate_id"] += "-screened"
                added["source"].update(version=2,
                    screening="60-digit sampled public formulas; no native accuracy or admission claim",
                    screening_source="mathematics/analytic-filter-screening.wl")
                added["sha256"] = digest(added)
                case["candidates"].append(added)
        manifest.update(manifest_id="analytic-filters-v2", previous_manifest_sha256=original_hash)
        manifest["baseline"]["candidate_limit"] = 6
        manifest["budget"]["native_candidates_per_executor"] = 34
        manifest["budget"]["additional_screened_candidates_per_executor"] = 8
        manifest["sha256"] = digest(manifest)
    return manifest


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", type=int, choices=(1, 2), default=1)
    version = parser.parse_args().version
    (HERE / f"analytic-filters-v{version}.json").write_text(json.dumps(make_manifest(version), indent=2) + "\n")
