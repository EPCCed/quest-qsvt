"""Materialize versioned binary64 Chebyshev fixtures using exact rational algebra.

This is offline input preparation, never a measured approximation constructor.
The low-degree algebraic examples are baselines, not minimax approximants.
"""
from fractions import Fraction as Q
import hashlib
import json
from math import comb, factorial
from pathlib import Path
import re

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]


def digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(",", ":"),
                                     allow_nan=False).encode()).hexdigest()


def add(a, b):
    return [(a[i] if i < len(a) else Q(0)) +
            (b[i] if i < len(b) else Q(0)) for i in range(max(len(a), len(b)))]


def mul(a, b):
    out = [Q(0)] * (len(a) + len(b) - 1)
    for i, x in enumerate(a):
        for j, y in enumerate(b):
            out[i+j] += x*y
    return out


def power(a, n):
    out = [Q(1)]
    for _ in range(n):
        out = mul(out, a)
    return out


def chebyshev(power_coefficients):
    # x^n = 2^(1-n) sum_{j<n/2} binom(n,j) T_(n-2j)
    #       + 2^(-n) binom(n,n/2) T_0 (even n).
    # All basis arithmetic is exact; only the final stored coefficient is rounded.
    out = [Q(0)] * len(power_coefficients)
    for n, value in enumerate(power_coefficients):
        for j in range(n//2 + 1):
            k = n - 2*j
            out[k] += value * comb(n, j) * Q(1 if k == 0 else 2, 2**n)
    while len(out) > 1 and not out[-1]:
        out.pop()
    return [float(x).hex() for x in out]


def binomial_step(n, threshold):
    t, u = [Q(1, 2), Q(1, 2)], [Q(1, 2), Q(-1, 2)]
    out = [Q(0)]
    for k in range(threshold, n+1):
        out = add(out, [comb(n, k)*x for x in mul(power(t, k), power(u, n-k))])
    return out


def component(name, coefficients, route):
    return {"name": name, "route": route, "raw_coefficients": coefficients,
            "actual_degree": len(coefficients)-1}


def candidate(identifier, components, source):
    value = {"candidate_id": identifier, "method": "frozen_chebyshev_fixture",
             "basis": "Chebyshev", "precision": {"format": "hex_binary64", "radix": 2,
             "digits": 53, "min_exponent": -1021, "max_exponent": 1024,
             "subnormals": True}, "components": components, "source": source}
    value["sha256"] = digest(value)
    return value


def make_case(identifier, family, pieces, parity, normalization="1", **parameters):
    slack = Q(1, 16)
    return {"case_id": identifier, "family": family, "profiles": ["smoke", "baseline"],
            "physical_domain": ["-1", "1"],
            "standard_map": {"center": "0", "radius": "1"},
            "fitting_pieces": pieces, "parity": parity, "normalization": normalization,
            "strict_slack": str(slack), "output_scale": str((1-slack)/Q(normalization)),
            "required_contractivity_margin": "1/32", "objective": "worst_case_absolute_on_fitting_set",
            "objective_evidence": "independent_sampled_maximum_not_uniform_bound",
            "parameters": parameters, "remez_capability": {"status": "unsupported_request",
            "reason_codes": (["parity_requirement"] if parity != "unrestricted" else []) +
            (["fitting_set_not_full_physical_domain"] if len(pieces) != 1 else [])},
            "candidates": [], "normalized_accuracy_threshold": "1/4"}


def piece(a, b, target):
    return {"interval": [a, b], "target": target}


def make_manifest():
    cases = []
    source = {"kind": "exact_rational_algebra", "generator": "materialize_baseline.py",
              "claim": "fixed_baseline_no_optimality_claim"}
    for gap in [Q(1, 2), Q(1, 4), Q(1, 16)]:
        c = make_case("inverse-gap-"+str(gap).replace("/", "_"), "inverse",
                      [piece("-1", str(-gap), "inverse"), piece(str(gap), "1", "inverse")],
                      "odd", str(2/gap), gap=str(gap))
        for m in [3, 7, 15, 31]:
            p = [Q(0)]
            for k in range(m+1):
                p = add(p, mul([Q(0), Q(1)], power([Q(1), Q(0), Q(-1)], k)))
            c["candidates"].append(candidate(f"geometric-{2*m+1}",
                [component("real", chebyshev(p), "phases")], source | {"formula": "x*sum((1-x*x)^k,k=0..m)", "m": m}))
        if gap == Q(1, 16): c["profiles"] = ["baseline"]
        cases.append(c)
    for kappa, epsilon, degree in [(5, "0p01", 21), (50, "0p01", 197),
                                  (500, "0p1", 801), (1000, "0p01", 3883), (1500, "0p001", 8105)]:
        relative = f"src/io/json_reader/src/pennylane_inverse_catalog/coeffs_kappa_{kappa}_eps_{epsilon}.cpp"
        text = (ROOT / relative).read_text()
        values = [float(x.strip()) for x in re.search(r"=\s*\{(.*?)\};", text, re.S)[1].split(",") if x.strip()]
        # Catalog polynomial represents (1/(2*kappa))/x. Undo that declared
        # amplitude exactly before applying this campaign's output_scale.
        values = [(x*(2*kappa)).hex() for x in values]
        c = make_case(f"pennylane-inverse-kappa{kappa}-eps{epsilon}-degree{degree}", "inverse",
                      [piece("-1", str(Q(-1, kappa)), "inverse"), piece(str(Q(1, kappa)), "1", "inverse")],
                      "odd", str(2*kappa), gap=str(Q(1, kappa)))
        c["candidates"] = [candidate("catalog", [component("real", values, "phases")],
            {"kind": "catalog_import", "path": relative, "sha256": hashlib.sha256((ROOT/relative).read_bytes()).hexdigest(),
             "catalog_amplitude": str(Q(1, 2*kappa)), "source_degree": degree,
             "source_epsilon_label": epsilon, "rounding": "binary64 unscale followed by declared normalization"})]
        if kappa != 5: c["profiles"] = ["baseline"]
        cases.append(c)
    for gap in [Q(1, 4), Q(1, 16)]:
        c = make_case("sign-gap-"+str(gap).replace("/", "_"), "sign",
                      [piece("-1", str(-gap), "minus_one"), piece(str(gap), "1", "one")], "odd", gap=str(gap))
        for n in [7, 15, 31, 63]:
            p = [2*x for x in binomial_step(n, (n+1)//2)]; p[0] -= 1
            c["candidates"].append(candidate(f"binomial-sign-{n}", [component("real", chebyshev(p), "phases")],
                source | {"formula": "2*Pr(Binomial(n,(1+x)/2)>n/2)-1", "n": n}))
        if gap == Q(1, 16): c["profiles"] = ["baseline"]
        cases.append(c)
    filters = [
      ("central", [piece("-1", "-3/8", "zero"),piece("-1/4", "1/4", "one"),piece("3/8", "1", "zero")], "even"),
      ("endpoint", [piece("-1", "5/8", "zero"),piece("3/4", "1", "one")], "unrestricted"),
      ("shifted", [piece("-1", "1/8", "zero"),piece("1/4", "1/2", "one"),piece("5/8", "1", "zero")], "unrestricted"),
      ("isolated", [piece("-1/4", "7/32", "zero"),piece("3/8", "3/8", "one"),piece("17/32", "1", "zero")], "even")]
    for name, pieces, parity in filters:
        c = make_case("filter-"+name, "spectral_filter", pieces, parity,
                      objective_kind="soft_isolated_peak_suppression" if name == "isolated" else "passband_stopband")
        if name == "isolated":
            c["physical_domain"] = ["-1/4", "1"]
            c["standard_map"] = {"center": "3/8", "radius": "5/8"}
            c["parameters"]["hard_peak_constraint"] = False
        for n in [15, 31, 63]:
            if name == "isolated": p = power([Q(1), Q(0), Q(-1)], (n-1)//2)
            elif name == "endpoint": p = binomial_step(n, (27*n+31)//32)
            elif name == "central":
                step = binomial_step(n, (21*n+31)//32)
                p = [-2*x if i%2 == 0 else Q(0) for i, x in enumerate(step)]; p[0] += 1
            else:
                lower = binomial_step(n, (19*n+31)//32)
                upper = binomial_step(n, (25*n+31)//32)
                p = add(lower, [-x for x in upper])
            c["candidates"].append(candidate(f"algebraic-{n}", [component("real", chebyshev(p),
                "phases" if parity != "unrestricted" else "controls")], source | {"construction": name, "n": n}))
        if name == "shifted": c["profiles"] = ["baseline"]
        cases.append(c)
    for tau in [0, -1, 1, 4, 16]:
        c = make_case(f"hamiltonian-tau-{tau}", "hamiltonian", [piece("-1", "1", "hamiltonian")],
                      "component_even_odd", "2", effective_time=str(tau), encoding_alpha="2", physical_time=str(Q(tau, 2)))
        for degree in ([0] if tau == 0 else [8, 16, 32, 64]):
            cosine, sine = [Q(0)]*(degree+1), [Q(0)]*(degree+1)
            for k in range(degree+1):
                (cosine if k%2 == 0 else sine)[k] = Q((-1)**(k//2)*tau**k, factorial(k))
            c["candidates"].append(candidate(f"taylor-{degree}",
                [component("cosine", chebyshev(cosine), "phases"), component("sine", chebyshev(sine), "phases")],
                source | {"construction": "finite_Taylor", "effective_time": tau, "degree_at_most": degree}))
        if tau in [4, 16]: c["profiles"] = ["baseline"]
        cases.append(c)
    diagnostics = []
    for name in ["cosine", "sine"]:
        p = [Q(0)]*9
        for k in range(9):
            if (k%2 == 0) == (name == "cosine"): p[k] = Q((-1)**(k//2), factorial(k))
        raw = chebyshev(p)
        diagnostics.append({"case_id": "diagnostic-unrestricted-"+name, "family": "diagnostic", "target": name,
            "comparison_class": "separate_continuous_unrestricted_problem", "physical_domain": ["-1", "1"],
            "standard_map": {"center": "0", "radius": "1"}, "fitting_pieces": [piece("-1", "1", name)],
            "parity": "unrestricted", "normalization": "2", "strict_slack": "1/16", "output_scale": "15/32",
            "required_contractivity_margin": "1/32", "normalized_accuracy_threshold": "1/4", "parameters": {},
            "remez_capability": {"status": "supported", "reason_codes": []},
            "candidates": [candidate("taylor", [component("real", raw, "controls")], source)],
            "remez_degree": len(raw)-1})
    return {"schema_version": "1.0.0", "manifest_id": "approximation-baseline-v1", "cases": cases,
        "diagnostic_controls": diagnostics,
        "comparison_lanes": [{"kind": "matched_degree", "degree": "actual_stored_nonzero_degree", "padding_allowed": False},
            {"kind": "matched_normalized_application_accuracy", "acceptance": "sampled_fitting_and_normalized_output_error", "selection": "first_frozen_candidate_meeting_threshold", "is_tolerance_solver": False}],
        "numerical_profile": {"analysis": {"phase_certificate": False, "phase_total_certificate": False,
            "reflection_certificate": False, "fast_diagnostic": False}, "completion_tolerance": 2e-12,
            "max_coefficients": 32768, "max_grid_size": 1048576, "max_workspace_bytes": 268435456,
            "max_work": 8589934592, "max_iterations": 10},
        "smoke": {"warmups": 0, "samples": 1, "candidate_limit": 1, "rss_pairs": 1,
            "claim": "correctness_and_protocol_only"},
        "baseline": {"warmups": 1, "samples": 7, "candidate_limit": 4, "rss_pairs": 3},
        "reference": {"decimal_digits": 60, "samples_per_piece": 65, "response_samples": 33,
            "uniform_proof": False, "response_tolerance": "1/10000000"},
        "cost_model": {"operator": "diagonal Hermitian block encoding of standard coordinate",
            "input": "fitting-piece endpoints/midpoints, duplicates removed; filters allocate half population to selected points, other cases uniform",
            "extraction": "phases: imaginary(00); controls: symmetric F(z),F(conj(z)) average",
            "hamiltonian": "equal-weight cosine - i*sine LCU, rho=1/2",
            "query_unit": "controlled signal-or-adjoint application", "repeat_model": "independent trials, queries/success_mass",
            "amplitude_amplification": "not modeled", "hardware_circuit_execution": False},
        "ranking": "no speedup or default-method selection from smoke"}


if __name__ == "__main__":
    result = make_manifest()
    result["sha256"] = digest(result)
    (HERE / "baseline-v1.json").write_text(json.dumps(result, indent=2)+"\n")
