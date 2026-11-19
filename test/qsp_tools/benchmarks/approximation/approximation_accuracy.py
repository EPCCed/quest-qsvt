"""Separately invoked high-accuracy observations, never imported by a child.

Decimal Clenshaw and 2x2 products share no numerical implementation with C++.
Finite sampling establishes observations only, not uniform approximation bounds.
"""
import argparse
from decimal import Decimal as D, localcontext
from fractions import Fraction
import json
from pathlib import Path

PI = D("3.141592653589793238462643383279502884197169399375105820974944592307816406286208998628")


def scalar(text):
    if isinstance(text, str) and "0x" in text.lower():
        return D.from_float(float.fromhex(text))
    f = Fraction(text)
    return D(f.numerator)/D(f.denominator)


def sincos(x):
    x = x % (2*PI)
    if x > PI: x -= 2*PI
    if x < -PI: x += 2*PI
    sine, cosine, s, c = x, D(1), x, D(1)
    for k in range(1, 300):
        s *= -x*x / D((2*k)*(2*k+1))
        c *= -x*x / D((2*k-1)*(2*k))
        old = sine, cosine
        sine += s; cosine += c
        if old == (sine, cosine): return sine, cosine
    raise ValueError("reference trigonometric series did not converge")


def plus(a, b): return a[0]+b[0], a[1]+b[1]
def minus(a, b): return a[0]-b[0], a[1]-b[1]
def times(a, b): return a[0]*b[0]-a[1]*b[1], a[0]*b[1]+a[1]*b[0]
def scale(a, x): return a[0]*x, a[1]*x
def magnitude(a): return (a[0]*a[0]+a[1]*a[1]).sqrt()
ZERO = D(0), D(0)
ONE = D(1), D(0)


def product(a, b):
    return [plus(times(a[2*i], b[j]), times(a[2*i+1], b[2+j]))
            for i in range(2) for j in range(2)]


def clenshaw(coefficients, x):
    b1, b2 = D(0), D(0)
    for value in reversed(coefficients[1:]):
        b1, b2 = value+2*x*b1-b2, b1
    return coefficients[0]+x*b1-b2


def response(record, x):
    if record["route"] == "phases":
        phases = [scalar(x) for x in record["phases"]]
        if not phases: raise ValueError("empty phase artifact")
        def zphase(angle):
            sine, cosine = sincos(angle)
            return [(cosine, sine), ZERO, ZERO, (cosine, -sine)]
        signal = [(x, D(0)), (D(0), max(D(0), 1-x*x).sqrt()),
                  (D(0), max(D(0), 1-x*x).sqrt()), (x, D(0))]
        value = zphase(phases[0])
        for phi in phases[1:]: value = product(product(value, signal), zphase(phi))
        return value[0][1], D(0)
    gates = [[(scalar(v[0]), scalar(v[1])) for v in gate] for gate in record["controls"]]
    if not gates: raise ValueError("empty control artifact")
    def analytic(sign):
        signal = [(x, sign*max(D(0), 1-x*x).sqrt()), ZERO, ZERO, ONE]
        value = gates[0]
        for gate in gates[1:]: value = product(product(value, signal), gate)
        return value[0]
    return scale(plus(analytic(D(1)), analytic(D(-1))), D("0.5"))


def target(case, kind, physical):
    if kind == "inverse": return 1/physical, D(0)
    if kind == "zero": return ZERO
    if kind == "one": return ONE
    if kind == "minus_one": return D(-1), D(0)
    if kind in ("cosine", "sine"):
        sine, cosine = sincos(physical)
        return (cosine if kind == "cosine" else sine), D(0)
    if kind == "hamiltonian":
        sine, cosine = sincos(scalar(case["parameters"]["effective_time"])*physical)
        return cosine, -sine
    raise ValueError("unknown target kind: "+kind)


def compose(case, values):
    if case["family"] == "hamiltonian":
        return minus(values[0], times((D(0), D(1)), values[1]))
    return values[0]


def polynomial(case, records, y):
    return compose(case, [(clenshaw([scalar(v) for v in record["stored_coefficients"]], y), D(0))
                          for record in records])


def evaluated_response(case, records, y):
    return compose(case, [response(record, y) for record in records])


def fitting_points(case, count):
    result = {}
    for piece in case["fitting_pieces"]:
        lo, hi = map(scalar, piece["interval"])
        points = [lo+(hi-lo)*D(j)/D(count-1) for j in range(count)] if lo != hi else [lo]
        if lo != hi: points += [lo+(hi-lo)/D(2**40), hi-(hi-lo)/D(2**40)]
        for x in points: result[x] = piece["target"]
    return sorted(result.items())


def application_points(case):
    result = {}
    for piece in case["fitting_pieces"]:
        lo, hi = map(scalar, piece["interval"])
        for x in (lo, (lo+hi)/2, hi): result[x] = piece["target"]
    return sorted(result.items())


def validate_candidate(case, records, reference):
    with localcontext() as context:
        context.prec = reference["decimal_digits"]
        if context.prec < 50 or reference["samples_per_piece"] < 2 or reference["response_samples"] < 2:
            raise ValueError("reference precision/grid below protocol minimum")
        scale_value = scalar(case["output_scale"])
        rho = D("0.5") if case["family"] == "hamiltonian" else D(1)
        center, radius = (scalar(case["standard_map"][x]) for x in ("center", "radius"))
        points = fitting_points(case, reference["samples_per_piece"])
        maximum, inverse_residual = D(0), D(0)
        for x, kind in points:
            value = polynomial(case, records, (x-center)/radius)
            ideal = target(case, kind, x)
            maximum = max(maximum, magnitude(minus(value, scale(ideal, scale_value))))
            if case["family"] == "inverse":
                inverse_residual = max(inverse_residual, magnitude(minus(ONE, scale(value, x/scale_value))))
        clean = all(record.get("status") == "completed" and record.get("numerical_completed") and
                    record.get("execution_failure") is None for record in records)
        result = {"kind": "sampled_observation", "decimal_digits": context.prec,
                  "fitting_samples": len(points), "uniform_upper_bound": None,
                  "minimax_lower_bound": None, "minimax_optimality_gap": None,
                  "scaled_output_error": str(maximum), "normalized_fitting_error": str(maximum/scale_value),
                  "inverse_absolute_error": str(maximum/scale_value) if case["family"] == "inverse" else None,
                  "inverse_residual_error": str(inverse_residual) if case["family"] == "inverse" else None,
                  "rho": str(rho), "output_scale": str(scale_value), "normalized_application_error": None,
                  "raw_application_error": None, "conditioned_state_error": None, "success_mass": None,
                  "response_error": None, "leakage_mass": None, "signal_queries": None,
                  "repeat_until_success_expected_queries": None, "accuracy_accepted": False,
                  "application_status": "unavailable_numerical_failure"}
        if not clean: return result
        response_maximum = D(0)
        for j in range(reference["response_samples"]):
            y = D(-1)+D(2*j)/D(reference["response_samples"]-1)
            response_maximum = max(response_maximum, magnitude(minus(
                evaluated_response(case, records, y), polynomial(case, records, y))))
        app_points = application_points(case)
        ideals = [target(case, kind, x) for x, kind in app_points]
        selected = [magnitude(value) != 0 for value in ideals]
        if case["family"] == "spectral_filter" and any(selected) and not all(selected):
            count_selected = sum(selected)
            weights = [D("0.5") / D(count_selected if yes else len(selected)-count_selected) for yes in selected]
        else: weights = [D(1)/D(len(app_points))] * len(app_points)
        actual = [scale(evaluated_response(case, records, (x-center)/radius), rho)
                  for x, _ in app_points]
        scaled_ideal = [scale(value, rho*scale_value) for value in ideals]
        success = sum(w*magnitude(value)**2 for w, value in zip(weights, actual))
        ideal_mass = sum(w*magnitude(value)**2 for w, value in zip(weights, ideals))
        raw_error = sum(w*magnitude(minus(value, ideal))**2
                        for w, value, ideal in zip(weights, actual, scaled_ideal)).sqrt()
        state_error = (sum(w*magnitude(minus(scale(value, 1/success.sqrt()), scale(ideal, 1/ideal_mass.sqrt())))**2
                           for w, value, ideal in zip(weights, actual, ideals)).sqrt()
                       if success > 0 and ideal_mass > 0 else None)
        queries = 2*sum(max(len(record.get("phases", [])), len(record.get("controls", [])))-1 for record in records)
        normalized = raw_error/(rho*scale_value)
        result.update({"application_status": "completed", "raw_application_error": str(raw_error),
            "normalized_application_error": str(normalized), "conditioned_state_error": str(state_error) if state_error is not None else None,
            "success_mass": str(success), "leakage_mass": str(1-success), "response_error": str(response_maximum),
            "signal_queries": queries, "query_scope": "declared_controlled_signal_model_not_measured_transform",
            "repeat_until_success_expected_queries": str(D(queries)/success) if success > 0 else None,
            "input_eigenvalues": [str(x) for x, _ in app_points], "input_probabilities": list(map(str, weights)),
            "ideal_output_mass": str(ideal_mass),
            "accuracy_accepted": bool(maximum/scale_value <= scalar(case["normalized_accuracy_threshold"]) and
                                      normalized <= scalar(case["normalized_accuracy_threshold"]) and
                                      response_maximum <= scalar(reference["response_tolerance"]))})
        return result


def main():
    from approximation_campaign import digest, load_manifest
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--campaign", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    manifest = load_manifest(args.manifest)
    campaign = json.loads(args.campaign.read_text())
    if campaign["manifest_sha256"] != manifest["sha256"]:
        raise ValueError("campaign/manifest identity mismatch")
    cases = {case["case_id"]: case for case in manifest["cases"] + manifest["diagnostic_controls"]}
    analyses = []
    for item in campaign["records"]:
        if not item.get("components") or any(not x.get("stored_coefficients") for x in item["components"]):
            continue
        result = validate_candidate(cases[item["case_id"]], item["components"], manifest["reference"])
        analyses.append({"case_id": item["case_id"], "candidate_id": item["candidate_id"],
                         "executor": item["executor"], "numerical_record_sha256": digest(item), "analysis": result})
    output = {"schema_version": "1.0.0", "manifest_sha256": manifest["sha256"],
              "campaign_sha256": digest(campaign), "analysis_process": "separate_python_decimal",
              "records": analyses, "performance_claim": False}
    args.output.write_text(json.dumps(output, indent=2)+"\n")


if __name__ == "__main__":
    main()
