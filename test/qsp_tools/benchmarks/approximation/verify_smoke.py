"""Verify recorded approximation smoke evidence; launches no numerical process."""
import argparse
from decimal import Decimal
import json
from pathlib import Path
from approximation_campaign import artifact_identity, comparable_numerical, digest, load_manifest, validate_child_record
from approximation_accuracy import scalar


def require(condition, message):
    if not condition: raise ValueError(message)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--campaign", type=Path, required=True)
    parser.add_argument("--accuracy", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--require-rss", action="store_true")
    parser.add_argument("--require-stage-profile", action="store_true")
    args = parser.parse_args()
    manifest = load_manifest(args.manifest)
    campaign = json.loads(args.campaign.read_text())
    accuracy = json.loads(args.accuracy.read_text())
    require(campaign["manifest_sha256"] == manifest["sha256"], "manifest association")
    require(accuracy["campaign_sha256"] == digest(campaign), "accuracy campaign association")
    require(not campaign["performance_claim"] and not accuracy["performance_claim"], "smoke cannot claim performance")
    cases = {case["case_id"]: case for case in manifest["cases"] + manifest["diagnostic_controls"]}
    require({row["case_id"] for row in campaign["records"]} == set(cases), "missing case rows")
    observations = {row["numerical_record_sha256"]: row["analysis"] for row in accuracy["records"]}
    coverage, profiles, unsupported, completed, pairs = set(), set(), 0, 0, 0
    ordered_inputs = {}
    for item in campaign["records"]:
        case = cases[item["case_id"]]
        key = (item["case_id"], item["candidate_id"])
        ordered_inputs.setdefault(key, set()).add(item["numerical_input_sha256"])
        if item["status"] == "not_run_budget": continue
        for row in item["components"]:
            validate_child_record(row)
            require(row["artifact_sha256"] == artifact_identity(row), "artifact identity")
            if row["status"] == "unsupported_request":
                require(row["target_evaluations"] == 0, "unsupported adapter evaluated target")
                unsupported += 1
            if not comparable_numerical(row): continue
            completed += 1
            require(row["native_precision"] == "binary64" and row["scalar_format"] == "hex_binary64", "precision identity")
            require(scalar(row["admitted_gap_lower_bound"]) >= scalar(row["required_margin_native"]), "actual-target gap")
            require(row["admitted_target_sha256"] is not None and row["admitted_target"], "missing exact admitted target")
            require(row["admitted_target_analytic"] and row["admitted_target_offset"] >= 0, "analytic prepared support")
            require(row["admission_domain"] == "closed_unit_disc_of_exact_analytic_prepared_target", "admission domain")
            require(scalar(row["output_scale_native"]) > 0, "native normalization")
            if item["method"] == "frozen_chebyshev_fixture":
                candidate = next(c for c in case["candidates"] if c["candidate_id"] == item["candidate_id"])
                component = next(c for c in candidate["components"] if c["name"] == row["name"])
                scale = float.fromhex(row["output_scale_native"])
                expected = [float.fromhex(x)*scale for x in component["raw_coefficients"]]
                while len(expected)>1 and expected[-1] == 0: expected.pop()
                require([float.fromhex(x) for x in row["stored_coefficients"]] == expected, "stored normalized fixture changed")
                require(row["actual_degree"] == len(expected)-1, "actual stored degree")
            profile = row.get("stage_profile")
            if args.require_stage_profile:
                require(profile is not None and profile["status"] == "completed" and profile["artifact_matches_timing"], "profile association or completion")
                require(profile["dropped_events"] == 0 and profile["stages"] is not None, "incomplete profile events")
                profiles.update((item["executor"], stage) for stage in profile["stages"])
            if args.require_rss:
                require(row["rss_pairs"], "missing RSS pairs")
                for pair in row["rss_pairs"]:
                    require(pair["valid"], "invalid RSS pair")
                    values = pair["observations"]
                    require(pair["signed_case_minus_control_bytes"] == values["rss_case"]["receipt"]["process_peak_rss_bytes"]-values["rss_control"]["receipt"]["process_peak_rss_bytes"], "RSS delta changed")
                    pairs += 1
        if item["components"] and all(comparable_numerical(row) for row in item["components"]):
            observation = observations.get(digest(item))
            require(observation is not None and observation["application_status"] == "completed", "missing independent application observation")
            require(Decimal(observation["response_error"]) <= Decimal("1e-7"), "independent response mismatch")
            require(observation["uniform_upper_bound"] is None, "sampled error promoted to uniform proof")
            coverage.add((item["executor"], case["family"]))
    require(all(len(identities) == 1 for identities in ordered_inputs.values()), "executor input mismatch")
    for executor in ("sequenced", "hpx"):
        require(all((executor, family) in coverage for family in ("inverse", "sign", "spectral_filter", "hamiltonian")), "four-family executor coverage")
        if args.require_stage_profile:
            require(all((executor, stage) in profiles for stage in ("completion", "inverse_nlft", "lowering")), "missing measured stage")
    require(unsupported > 0 and completed > 0, "missing supported/unsupported protocol exercise")
    report = {"schema_version": "1.0.0", "campaign_sha256": digest(campaign), "accuracy_sha256": digest(accuracy),
              "verification": "passed", "clean_components": completed, "unsupported_components": unsupported,
              "valid_rss_pairs": pairs, "family_executor_coverage": sorted(coverage),
              "observed_stage_executor_coverage": sorted(profiles), "performance_claim": False}
    args.output.write_text(json.dumps(report, indent=2)+"\n")


if __name__ == "__main__": main()
