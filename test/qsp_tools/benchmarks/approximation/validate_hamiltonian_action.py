"""Execute saved phase artifacts coherently, outside all numerical timing runs."""
import argparse
import json
from pathlib import Path
import subprocess

from approximation_campaign import (artifact_identity, comparable_numerical,
                                     digest, file_sha256, load_manifest, rational)


def inputs(manifest, campaign):
    if campaign["manifest_sha256"] != manifest["sha256"]:
        raise ValueError("action campaign/manifest identity mismatch")
    cases = {case["case_id"]: case for case in manifest["cases"] + manifest["diagnostic_controls"]}
    for record in campaign["records"]:
        case = cases[record["case_id"]]
        rows = record.get("components", [])
        if case["family"] != "hamiltonian" or len(rows) != 2:
            continue
        if not all(comparable_numerical(row) and row["route"] == "phases" for row in rows):
            continue
        if any(row["artifact_sha256"] != artifact_identity(row) for row in rows):
            raise ValueError("action artifact identity mismatch")
        components = {row["name"]: row for row in rows}
        if set(components) != {"cosine", "sine"}:
            raise ValueError("Hamiltonian application requires explicit cosine and sine components")
        if components["cosine"]["output_scale_native"] != components["sine"]["output_scale_native"]:
            raise ValueError("Hamiltonian components have unequal scales")
        tau = rational(case["parameters"]["effective_time"])
        alpha = rational(case["parameters"]["encoding_alpha"])
        time = rational(case["parameters"]["physical_time"])
        if alpha <= 0 or alpha*time != tau:
            raise ValueError("Hamiltonian physical time is inconsistent with effective time")
        yield {"case_id": record["case_id"], "candidate_id": record["candidate_id"],
               "executor": record["executor"], "effective_time": float(tau),
               "physical_time": float(time), "encoding_alpha": float(alpha),
               "output_scale": float.fromhex(components["cosine"]["output_scale_native"]),
               "normalized_accuracy_threshold": float(rational(case["normalized_accuracy_threshold"])),
               "cosine_phases": components["cosine"]["phases"],
               "sine_phases": components["sine"]["phases"]}, digest(record)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--campaign", type=Path, required=True)
    parser.add_argument("--accuracy", type=Path, required=True)
    parser.add_argument("--harness", type=Path, required=True)
    parser.add_argument("--output-directory", type=Path, required=True)
    args = parser.parse_args()
    manifest = load_manifest(args.manifest)
    campaign = json.loads(args.campaign.read_text())
    accuracy = json.loads(args.accuracy.read_text())
    if accuracy["campaign_sha256"] != digest(campaign):
        raise ValueError("application accuracy/campaign identity mismatch")
    accepted = {row["numerical_record_sha256"]: row["analysis"]["accuracy_accepted"]
                for row in accuracy["records"]}
    destination = args.output_directory.resolve()
    destination.mkdir(parents=True, exist_ok=False)
    binary = args.harness.resolve(strict=True)
    binary_hash = file_sha256(binary)
    report = {"schema_version": "1.0.0", "manifest_sha256": manifest["sha256"],
              "campaign_sha256": digest(campaign), "binary_sha256": binary_hash,
              "validator_source_sha256": file_sha256(Path(__file__)),
              "native_source_sha256": file_sha256(Path(__file__).with_name("native_hamiltonian_action.cpp")),
              "scope": "independent_physical_application_and_component_combination_cost",
              "performance_claim": False, "records": []}
    for index, (request, identity) in enumerate(inputs(manifest, campaign)):
        source, result = destination/f"{index:04d}.input.json", destination/f"{index:04d}.output.json"
        source.write_text(json.dumps(request, indent=2)+"\n")
        argv = [str(binary), "--input", str(source), "--output", str(result)]
        completed = subprocess.run(argv, capture_output=True, text=True, check=False)
        (destination/f"{index:04d}.stdout.txt").write_text(completed.stdout)
        (destination/f"{index:04d}.stderr.txt").write_text(completed.stderr)
        row = {"numerical_record_sha256": identity, "input_sha256": file_sha256(source),
               "argv": argv, "exit_code": completed.returncode,
               "sampled_accuracy_accepted": accepted[identity]}
        if completed.returncode == 0:
            row["result"] = json.loads(result.read_text())
            row["output_sha256"] = file_sha256(result)
        report["records"].append(row)
        if file_sha256(binary) != binary_hash:
            raise ValueError("application validator binary changed during execution")
    (destination/"action.json").write_text(json.dumps(report, indent=2)+"\n")
    if not report["records"] or any(row["exit_code"] != 0 or
            (row["sampled_accuracy_accepted"] and not row["result"]["accuracy_accepted"])
            for row in report["records"]):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
