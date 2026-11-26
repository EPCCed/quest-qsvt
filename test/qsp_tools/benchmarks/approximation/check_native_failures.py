"""Explicit native failure-publication regression; operator supplies guarded paths."""
import argparse
import json
from pathlib import Path
import subprocess
import approximation_campaign as campaign


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--harness", type=Path, required=True)
    parser.add_argument("--output-directory", type=Path, required=True)
    args = parser.parse_args()
    args.output_directory.mkdir(parents=True, exist_ok=False)
    manifest = campaign.load_manifest(Path(__file__).with_name("baseline-v1.json"))
    job = next(job for job in campaign.plan_campaign(manifest, "smoke", ["sequenced"], 2)
               if job["method"] == "certified_remez" and job["declared_capability"] == "supported")
    failures = []
    for name, cap, degree in (("result-storage", 1, 6), ("remez-workspace", 4096, 64)):
        request = {**job["components"][0], "max_workspace_bytes": cap, "degree": degree,
                   "warmups": 0, "samples": 1}
        request["request_sha256"] = campaign.digest({k: v for k, v in request.items() if k != "request_sha256"})
        input_path = args.output_directory/(name+".input.json")
        output_path = args.output_directory/(name+".output.json")
        input_path.write_text(json.dumps(request, indent=2)+"\n")
        argv = [str(args.harness.resolve()), "--input", str(input_path.resolve()),
                "--output", str(output_path.resolve())]
        process = subprocess.run(argv, capture_output=True, text=True, check=False)
        (args.output_directory/(name+".receipt.json")).write_text(json.dumps({
            "argv": argv, "exit_code": process.returncode, "stdout": process.stdout,
            "stderr": process.stderr, "input_sha256": campaign.file_sha256(input_path),
            "binary_sha256": campaign.file_sha256(args.harness)}, indent=2)+"\n")
        if process.returncode or not output_path.is_file():
            failures.append(name+": native process did not publish a record")
            continue
        row = campaign.validate_child_record(json.loads(output_path.read_text()))
        failure = row.get("failure") or {}
        if row.get("target_evaluations") != 0 or campaign.comparable_numerical(row):
            failures.append(name+": rejected construction executed or was comparable")
        if name == "result-storage":
            resource = failure.get("exhausted") or {}
            if (failure.get("code") != "resource_limit" or resource.get("unit") != "bytes"
                    or resource.get("available") != cap or resource.get("requested", 0) <= cap):
                failures.append(name+": available byte-unit exhaustion evidence was lost")
        elif failure.get("code") != "construction_failure" or failure.get("remez_cause") != "resource_limit":
            failures.append(name+": nested Remez resource limit was lost")
    if failures: raise AssertionError("; ".join(failures))


if __name__ == "__main__":
    main()
