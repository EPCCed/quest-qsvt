"""Require complete independent reports; coefficient thresholds are diagnostics."""
import argparse
from decimal import Decimal
import hashlib
import json
from pathlib import Path
import re


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def number(value):
    require(type(value) in (int, str), "nonnumeric Wolfram observation")
    # Wolfram InputForm precision marks carry metadata, not decimal digits.
    text = re.sub(r"`[0-9.]*", "", str(value)).replace("*^", "e")
    result = Decimal(text)
    require(result.is_finite(), "nonfinite Wolfram observation")
    return result


def exact_report(path):
    report = json.loads(path.read_text())
    require(report.get("runner_completed") is True, "exact runner did not complete")
    require(report.get("all_exact_checks_pass") is True, "exact checks failed")
    cases = report["explicit_exact_cases"]
    require(len(cases) == 3 and all(len(group) == 6 for group in cases), "missing exact reciprocal cases")
    require(all(case[2] is True and case[3] is True for group in cases for case in group),
            "exact degree or parity failed")
    require(report["binomial_tail_identities"] == [True]*20, "missing binomial identities")
    require(report["invalid_algebraic_grid_certificate_counterexample"] is True, "missing counterexample")
    require(report["secant_factor_upper_comparison"] is True, "missing secant factor comparison")
    require(report["reference_sha256"] == sha(Path(__file__).with_name("reciprocal-reference.wl")),
            "exact reference source differs")
    require(report["runner_sha256"] == sha(Path(__file__).with_name("reciprocal-exact-checks.wls")),
            "exact runner source differs")
    return {"verification": "passed", "classification": "exact finite checks", "exact_cases": 18,
            "binomial_identities": 20, "counterexamples": 1, "report_sha256": sha(path)}


def native_report(input_path, directory, limit):
    packet = json.loads(input_path.read_text())
    report = json.loads((directory / "report.json").read_text())
    require(report.get("runner_completed") is True, "native runner did not complete")
    require(report.get("all_precision_agreements_passed") is True, "reference stability failed")
    rows = report["records"]
    require(rows and len(rows) == report["record_count"] == len(packet["records"]), "missing native rows")
    require(report["native_math_inputs_file_sha256"] == sha(input_path), "native input hash differs")
    require(report["source_commit"] == packet["source_commit"] and
            report["campaign_sha256"] == packet["campaign_sha256"], "native source identity differs")
    require(report["excluded_without_coefficients"] == packet["excluded_without_coefficients"], "exclusions changed")
    require(report["worksheet_file_sha256"] == sha(Path(__file__).with_name("native-reciprocal-reference.wl")),
            "native worksheet source differs")
    require(report["public_formula_source_sha256"] == sha(Path(__file__).with_name("reciprocal-reference.wl")),
            "public formula source differs")
    require(report["runner_file_sha256"] == sha(Path(__file__).with_name("reciprocal-native-analysis.wls")),
            "native runner source differs")
    numeric_fields = ("fitting_point_count", "global_point_count", "gap_point_count", "scaled_output_error",
                      "inverse_absolute_error", "inverse_residual_error", "scaled_absolute_identity_difference",
                      "raw_reference_fitting_error", "stored_global_norm_sample", "stored_central_gap_norm_sample",
                      "raw_global_norm_sample", "raw_central_gap_norm_sample", "origin_value")
    discrepancies = []
    for index, (row, original) in enumerate(zip(rows, packet["records"], strict=True), 1):
        require(json.loads((directory / f"{index:04d}.json").read_text()) == row, "per-row report differs")
        for key in ("identity", "method", "status", "request_sha256", "artifact_sha256",
                    "input_file_sha256", "output_file_sha256", "source_commit", "actual_degree", "failure"):
            require(row[key] == original[key], "native identity changed: " + key)
        require(row.get("observation_fields_complete") is True and row.get("precision_agreement_pass") is True,
                "native row lacks complete stable observations")
        require(len(row["reference_coefficients_100_digits"]) == len(original["stored_coefficients"]),
                "missing reference coefficients")
        for value in row["reference_coefficients_100_digits"]:
            number(value)
        for precision in (80, 100):
            observation = row[f"observations_{precision}_digits"]
            for key in numeric_fields:
                number(observation[key])
            require(observation["fitting_point_count"] == 514 and observation["global_point_count"] == 1025 and
                    observation["gap_point_count"] == 1025, "reference sampling coverage differs")
            require(observation["uniform_upper_bound"] is None, "sampled observation promoted to a bound")
            require(len(observation["near_origin_values"]) == 3, "missing near-origin observations")
            for value in observation["near_origin_values"]:
                number(value)
        discrepancy = number(row["normalized_coefficient_difference_l1"])
        require(discrepancy >= 0, "negative coefficient discrepancy")
        discrepancies.append({"identity": row["identity"], "method": row["method"],
                              "actual_degree": row["actual_degree"], "l1": str(discrepancy),
                              "diagnostic_pass": discrepancy <= limit})
    maximum = max(discrepancies, key=lambda row: Decimal(row["l1"]))
    return {"verification": "passed" if all(row["diagnostic_pass"] for row in discrepancies) else "failed",
            "classification": "complete numerical reference checks and coefficient discrepancy diagnostic; no uniform certificate",
            "record_count": len(rows), "coefficient_l1_diagnostic_limit": str(limit),
            "maximum_discrepancy": maximum, "discrepancies": discrepancies,
            "report_sha256": sha(directory / "report.json")}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kind", choices=("exact", "native"))
    parser.add_argument("--report", type=Path)
    parser.add_argument("--input", type=Path)
    parser.add_argument("--directory", type=Path)
    parser.add_argument("--coefficient-l1-limit", type=Decimal, default=Decimal("1e-10"))
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    require(not args.output.exists(), "verification output must be fresh")
    require(args.coefficient_l1_limit.is_finite() and args.coefficient_l1_limit > 0, "invalid diagnostic limit")
    try:
        result = exact_report(args.report) if args.kind == "exact" else native_report(
            args.input, args.directory, args.coefficient_l1_limit)
    except (KeyError, TypeError, ValueError, OSError, ArithmeticError) as error:
        result = {"verification": "failed", "error": str(error)}
    args.output.write_text(json.dumps(result, indent=2, allow_nan=False)+"\n")
    print(json.dumps(result, sort_keys=True))
    return 0 if result["verification"] == "passed" else 1


if __name__ == "__main__":
    raise SystemExit(main())
