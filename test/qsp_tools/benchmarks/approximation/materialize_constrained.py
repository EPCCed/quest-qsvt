"""Versioned inputs for the explicit constrained minimax prototypes."""
import argparse
from fractions import Fraction as Q
import json
from pathlib import Path

from approximation_campaign import digest
from materialize_baseline import make_case, piece

HERE = Path(__file__).resolve().parent
METHODS = ("constrained_lp", "constrained_exchange")


def candidate(method, degree, components):
    value = {"candidate_id": f"{method}-degree-{degree}", "method": method,
             "basis": "Chebyshev", "precision": {"format": "hex_binary64", "radix": 2,
             "digits": 53, "min_exponent": -1021, "max_exponent": 1024, "subnormals": True},
             "components": components,
             "source": {"kind": "native_constructor", "implementation": "constrained_minimax.hpp",
                        "claim": "finite_grid_numerical_result_no_uniform_or_optimality_certificate"}}
    if method == "certified_remez":
        value["source"] = {"kind": "native_constructor", "implementation": "native_construction.hpp",
                           "claim": "unconstrained_optimizer_application_comparator"}
    value["sha256"] = digest(value)
    return value


def populate(case, degrees, target, *, time=None, beta="7/8", remez=False):
    case["target"] = target
    case["constructor_parameters"] = {
        "global_bound": beta, "degree_mode": "fixed", "sampling_nodes": 17,
        "separation_nodes": 257, "optimizer_tolerance": "1/10000000000",
        "max_optimizer_iterations": 4096, "retain_candidate_on_failure": True}
    case.setdefault("target_parameters", {})
    case["target_parameters"].update(map_center=case["standard_map"]["center"],
                                     map_radius=case["standard_map"]["radius"])
    if time is not None:
        case["target_parameters"]["effective_time"] = str(time)
    case["construction_bound_scope"] = "stored_normalized_chebyshev_polynomial_on_full_standard_real_interval"
    case["global_bound_evidence"] = "separation_sample_observation_not_continuum_certificate"
    case["remez_capability"]["comparison_scope"] = "unconstrained_optimizer_application_comparator"
    case["candidates"] = []
    for degree in degrees:
        if case["family"] == "hamiltonian":
            components = [{"name": "cosine", "target": "hamiltonian_cosine", "parity": "even",
                           "degree": degree, "route": "phases"},
                          {"name": "sine", "target": "hamiltonian_sine", "parity": "odd",
                           "degree": max(1, degree-1), "route": "phases"}]
        else:
            components = [{"name": "real", "target": target, "degree": degree,
                           "parity": case["parity"],
                           "route": "controls" if case["parity"] == "unrestricted" else "phases"}]
        for method in (*METHODS, "certified_remez") if remez else METHODS:
            case["candidates"].append(candidate(method, degree, components))
    return case


def make_manifest():
    value = json.loads((HERE / "baseline-v1.json").read_text())
    value.pop("sha256")
    value.update(manifest_id="constrained-minimax-v1", cases=[], diagnostic_controls=[])
    cases = value["cases"]
    for gap in (Q(1, 2), Q(1, 8)):
        case = make_case("constrained-inverse-gap-"+str(gap).replace("/", "_"), "inverse",
                         [piece("-1", str(-gap), "inverse"), piece(str(gap), "1", "inverse")],
                         "odd", str(2/gap), gap=str(gap))
        cases.append(populate(case, (3, 7, 15, 31), "inverse"))
        case = make_case("constrained-sign-gap-"+str(gap).replace("/", "_"), "sign",
                         [piece("-1", str(-gap), "minus_one"), piece(str(gap), "1", "one")],
                         "odd", gap=str(gap))
        case["target_parameters"] = {"center": "0", "gap": str(gap)}
        cases.append(populate(case, (3, 7, 15, 31), "sign"))
    for shifted in (False, True):
        center, radius = (Q(3, 8), Q(5, 8)) if shifted else (Q(0), Q(1))
        gap = radius/2
        case = make_case("constrained-soft-peak-"+("affine" if shifted else "standard"), "spectral_filter",
                         [piece(str(center-radius), str(center-gap), "zero"),
                          piece(str(center), str(center), "one"),
                          piece(str(center+gap), str(center+radius), "zero")], "even",
                         objective_kind="soft_isolated_peak_suppression", hard_peak_constraint=False)
        case["physical_domain"] = list(map(str, (center-radius, center+radius)))
        case["standard_map"] = {"center": str(center), "radius": str(radius)}
        case["target_parameters"] = {"center": str(center), "gap": str(gap)}
        cases.append(populate(case, (2, 4, 8, 16), "isolated_filter"))
    for center, parity in ((Q(0), "even"), (Q(3, 8), "unrestricted")):
        half_width, transition = Q(1, 4), Q(1, 8)
        case = make_case("constrained-window-"+("central" if center == 0 else "shifted"), "spectral_filter",
                         [piece("-1", str(center-half_width-transition/2), "zero"),
                          piece(str(center-half_width+transition/2), str(center+half_width-transition/2), "one"),
                          piece(str(center+half_width+transition/2), "1", "zero")], parity,
                         objective_kind="soft_passband_stopband")
        case["target_parameters"] = {"center": str(center), "half_width": str(half_width),
                                     "transition_width": str(transition)}
        cases.append(populate(case, (2, 4, 8, 16), "window"))
    for time in (-1, 1, 4):
        case = make_case(f"constrained-hamiltonian-tau-{time}", "hamiltonian",
                         [piece("-1", "1", "hamiltonian")], "component_even_odd", "2",
                         effective_time=str(time), encoding_alpha="2", physical_time=str(Q(time, 2)))
        cases.append(populate(case, (4, 8, 16, 32), "hamiltonian", time=time))
    # A separate near-saturation problem demonstrates that beta<1 alone does
    # not cover a larger requested margin; the retained constants are explicit.
    near = make_case("constrained-hamiltonian-insufficient-margin", "hamiltonian",
                     [piece("-1", "1", "hamiltonian")], "component_even_odd", "1",
                     effective_time="0", encoding_alpha="2", physical_time="0")
    near.update(strict_slack="1/64", output_scale="63/64")
    near["comparison_class"] = "insufficient_requested_admission_margin"
    cases.append(populate(near, (0,), "hamiltonian", time=0, beta="63/64"))
    growth = make_case("constrained-sign-workspace-growth", "sign",
                       [piece("-1", "-1/8", "minus_one"), piece("1/8", "1", "one")],
                       "odd", gap="1/8")
    growth["profiles"] = ["baseline"]
    growth["target_parameters"] = {"center": "0", "gap": "1/8"}
    cases.append(populate(growth, (15, 31, 63, 127), "sign"))
    for target in ("cosine", "sine"):
        case = make_case("constrained-diagnostic-"+target, "diagnostic",
                         [piece("-1", "1", target)], "unrestricted", "2")
        case["comparison_class"] = "separate_continuous_unrestricted_problem"
        case["remez_capability"] = {"status": "supported", "reason_codes": []}
        value["diagnostic_controls"].append(populate(case, (4, 8, 16), target, remez=True))
    value["smoke"].update(candidate_limit=2)
    value["baseline"].update(candidate_limit=12)
    value["numerical_profile"]["max_iterations"] = 16
    value["reference"].update(samples_per_piece=129)
    value["ranking"] = "No default selection; compare actual normalized accuracy and full costs, preserving optimizer and admission failures"
    value["comparison_scope"] = {
        "optimizers": "LP and exchange share case beta, basis, fitting set, target scale and separation nodes; cold finite solves may generate different witnesses",
        "independent_validation": "common Decimal fitting samples; sampled errors are not continuum bounds",
        "remez": "unconstrained optimizer comparator only; application accuracy and cost remain comparable",
        "sos": "derived storage assessment only; no SDP solver measured or selected"}
    return value


def rendered():
    value = make_manifest()
    value["sha256"] = digest(value)
    return json.dumps(value, indent=2)+"\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=HERE/"constrained-minimax-v1.json")
    parser.add_argument("--check", action="store_true")
    arguments = parser.parse_args()
    content = rendered()
    if arguments.check:
        if arguments.output.read_text() != content:
            raise SystemExit("constrained manifest differs from its deterministic producer")
    else:
        arguments.output.write_text(content)
