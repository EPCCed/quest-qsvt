"""Build-tree approximation campaign input and orchestration contract."""
from fractions import Fraction
import hashlib
import json
import math
from pathlib import Path
from approximation_provenance import (load_build_receipt, verify_build_association,
                                     validate_source_build_association)

CONSTRUCTED_METHODS = frozenset({
    "certified_remez",
    "rule_gaussian_sign", "rule_gaussian_window", "erf_sign", "erf_window",
    "lin_tong_isolated", "jacobi_anger_fixed", "jacobi_anger_factorial",
    "jacobi_anger_kapteyn", "interpolation_extrema_fft", "interpolation_roots_fft",
    "constrained_lp", "constrained_exchange", "barycentric_remez",
    "sunderhauf_reciprocal", "windowed_inverse"})


def typed_parameters(value, group):
    """Convert declared parameters only; absent fields keep native defaults."""
    target = {"effective_time", "map_center", "map_radius", "center",
              "half_width", "transition_width", "gap"}
    floating = target if group == "target_parameters" else {
        "smoothing", "approximation_tolerance", "coefficient_tolerance", "global_bound", "optimizer_tolerance",
        "conversion_tolerance", "max_evaluation_condition"}
    integer = set() if group == "target_parameters" else {
        "sampling_nodes", "max_degree", "degree_step", "separation_nodes", "max_optimizer_iterations", "window_degree"}
    boolean = set() if group == "target_parameters" else {"retain_candidate_on_failure"}
    choices = {} if group == "target_parameters" else {
        "degree_mode": {"fixed", "tolerance"},
        "resolution_policy": {"sampled", "coefficient_envelope"},
        "degree_schedule": {"additive", "doubling"}}
    result = {}
    for key, item in value.items():
        if group == "constructor_parameters" and key == "initial_references":
            if not isinstance(item, list) or any(isinstance(x, bool) for x in item):
                raise ValueError("invalid reference points")
            points = [float(rational(x)) for x in item]
            if (any(not math.isfinite(x) or abs(x) > 1 for x in points)
                    or any(a >= b for a, b in zip(points, points[1:]))):
                raise ValueError("reference points must increase strictly within [-1,1]")
            result[key] = points
        elif key in boolean:
            if type(item) is not bool:
                raise ValueError("invalid Boolean constructor parameter: " + key)
            result[key] = item
        elif key in choices:
            if item not in choices[key]:
                raise ValueError("invalid constructor parameter choice: " + key)
            result[key] = item
        elif key in integer:
            minimum = 2 if key == "separation_nodes" else (1 if key in {"degree_step", "max_optimizer_iterations"} else 0)
            if type(item) is not int or item < minimum:
                raise ValueError("invalid integer constructor parameter: " + key)
            result[key] = item
        elif key in floating:
            if isinstance(item, bool):
                raise ValueError("invalid numeric constructor parameter: " + key)
            number = float(rational(item))
            if not math.isfinite(number):
                raise ValueError("nonfinite constructor parameter: " + key)
            if key in {"map_radius", "approximation_tolerance", "optimizer_tolerance", "global_bound", "conversion_tolerance"} and number <= 0:
                raise ValueError("nonpositive constructor parameter: " + key)
            if key == "max_evaluation_condition" and number < 1:
                raise ValueError("evaluation condition cap must be at least one")
            if key == "global_bound" and number >= 1:
                raise ValueError("global bound must be strictly below one")
            if key in {"half_width", "transition_width", "gap", "smoothing", "coefficient_tolerance"} and number < 0:
                raise ValueError("negative constructor parameter: " + key)
            result[key] = number
        else:
            raise ValueError("unknown constructor parameter: " + key)
    return result


def rational(value):
    return Fraction(value)


def digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(",", ":"),
                                     allow_nan=False).encode()).hexdigest()


def load_manifest(path):
    value = json.loads(Path(path).read_text())
    if value.get("schema_version") != "1.0.0":
        raise ValueError("unsupported approximation manifest version")
    if value.get("sha256") != digest({k: v for k, v in value.items() if k != "sha256"}):
        raise ValueError("manifest digest mismatch")
    ids = set()
    for case in value["cases"] + value["diagnostic_controls"]:
        if case["case_id"] in ids:
            raise ValueError("duplicate case id")
        ids.add(case["case_id"])
        if rational(case["output_scale"]) != (1-rational(case["strict_slack"]))/rational(case["normalization"]):
            raise ValueError("normalization identity mismatch")
        a, b = map(rational, case["physical_domain"])
        previous = None
        for piece in case["fitting_pieces"]:
            lo, hi = map(rational, piece["interval"])
            if not a <= lo <= hi <= b or (previous is not None and previous >= lo):
                raise ValueError("invalid fitting set")
            previous = hi
        for candidate in case["candidates"]:
            if candidate["sha256"] != digest({k: v for k, v in candidate.items() if k != "sha256"}):
                raise ValueError("candidate digest mismatch")
            for component in candidate["components"]:
                if candidate["method"] in CONSTRUCTED_METHODS:
                    if type(component.get("degree")) is not int or component["degree"] < 0:
                        raise ValueError("invalid requested constructor degree")
                    if component.get("raw_coefficients") or "actual_degree" in component:
                        raise ValueError("constructed candidate supplies fixture output")
                    for group in ("target_parameters", "constructor_parameters"):
                        parameters = case.get(group, {}) | candidate.get(group, {}) | component.get(group, {})
                        typed_parameters(parameters, group)
                    continue
                if candidate["method"] != "frozen_chebyshev_fixture":
                    raise ValueError("unknown constructor method")
                coefficients = [float.fromhex(x) for x in component["raw_coefficients"]]
                if not coefficients or not all(map(math.isfinite, coefficients)):
                    raise ValueError("invalid stored coefficients")
                if component["actual_degree"] != len(coefficients)-1 or (len(coefficients)>1 and coefficients[-1] == 0):
                    raise ValueError("actual degree includes zero padding")
    return value


def validate_child_record(row):
    if row.get("schema_version") != "1.0.0":
        raise ValueError("unsupported numerical record version")
    if row.get("analysis_requested") or row.get("analysis_outcomes_present"):
        raise ValueError("numerical process performed optional analysis")
    if row.get("status") == "completed" and row.get("execution_failure") is not None:
        raise ValueError("completed record carries execution failure")
    for key, values in row.items():
        if key.endswith("duration_samples_ns") and values is not None:
            if not isinstance(values, list) or any(type(v) is not int or v < 0 for v in values):
                raise ValueError("durations must be nonnegative integer nanoseconds")
        if key.endswith("_bytes") and values is not None:
            if type(values) is not int or values < 0:
                raise ValueError("memory must use nonnegative integer bytes")
    statuses = row.get("sample_statuses", [])
    if row.get("status") == "completed" and (not row.get("numerical_completed") or
                                              any(s != "completed" for s in statuses)):
        raise ValueError("completed record has an incomplete numerical execution")
    if len(statuses) != len(row.get("duration_samples_ns", [])):
        raise ValueError("sample status/duration count mismatch")
    return row


def comparable_numerical(row):
    return (row.get("status") == "completed" and row.get("numerical_completed") is True
            and row.get("execution_failure") is None
            and not row.get("analysis_requested") and not row.get("analysis_outcomes_present")
            and row.get("repeated_artifacts_identical", True)
            and all(status == "completed" for status in row.get("warmup_statuses", []))
            and all(status == "completed" for status in row.get("sample_statuses", [])))


def plan_campaign(manifest, profile, executors, hpx_workers):
    if profile not in ("smoke", "baseline") or hpx_workers < 2:
        raise ValueError("invalid profile or HPX worker count")
    if not executors or len(set(executors)) != len(executors) or any(x not in ("sequenced", "hpx") for x in executors):
        raise ValueError("invalid executor selection")
    settings = manifest[profile]
    jobs = []
    for case in manifest["cases"] + manifest["diagnostic_controls"]:
        pseudo = {"candidate_id": "certified-remez", "method": "certified_remez",
                  "components": [{"name": "real", "route": "controls" if case["parity"] == "unrestricted" else "phases",
                                  "raw_coefficients": [], "actual_degree": case.get("remez_degree", 1)}]}
        # An explicit comparator can specify multiple application components.
        # Historical manifests without one retain the exact implicit request.
        candidates = case["candidates"] + ([] if any(
            candidate["method"] == "certified_remez" for candidate in case["candidates"])
            else [pseudo])
        for index, candidate in enumerate(candidates):
            selected = (profile in case.get("profiles", ["smoke", "baseline"]) and
                        (index < settings["candidate_limit"] or candidate["method"] == "certified_remez"))
            for executor in executors:
                components = []
                for component in candidate["components"]:
                    request = {"schema_version": "1.0.0", "case_id": case["case_id"],
                        "candidate_id": candidate["candidate_id"], "name": component["name"],
                        "method": candidate["method"], "route": component["route"], "executor": executor,
                        "workers": hpx_workers if executor == "hpx" else 1, "mode": "timing",
                        "warmups": settings["warmups"], "samples": settings["samples"],
                        "raw_coefficients": component.get("raw_coefficients", []),
                        # The manifest keeps the exact rational intent. Native
                        # construction uses these serialized binary64 inputs;
                        # record that arithmetic result, not a bound on error.
                        "output_scale": (1.0 - float(rational(case["strict_slack"]))) /
                                        float(rational(case["normalization"])),
                        "normalization": float(rational(case["normalization"])),
                        "strict_slack": float(rational(case["strict_slack"])),
                        "required_contractivity_margin": float(rational(case["required_contractivity_margin"])),
                        "physical_domain": [float(rational(x)) for x in case["physical_domain"]],
                        "fitting_set": [[float(rational(x)) for x in p["interval"]] for p in case["fitting_pieces"]],
                        "parity": component.get("parity", case["parity"]),
                        "target": component.get("target", case.get("target", case["family"])),
                        "degree": component["degree"] if "degree" in component else component["actual_degree"]}
                    for group in ("target_parameters", "constructor_parameters"):
                        parameters = case.get(group, {}) | candidate.get(group, {}) | component.get(group, {})
                        if parameters:
                            request[group] = typed_parameters(parameters, group)
                    request.update({k: v for k, v in manifest["numerical_profile"].items() if k != "analysis"})
                    request["request_sha256"] = digest(request)
                    components.append(request)
                jobs.append({"case_id": case["case_id"], "candidate_id": candidate["candidate_id"],
                    "method": candidate["method"], "executor": executor,
                    "status": "planned" if selected else "not_run_budget",
                    "declared_capability": case["remez_capability"]["status"] if candidate["method"] == "certified_remez" else "supported",
                    "numerical_input_sha256": digest({"case": case, "candidate": candidate,
                                                      "profile": manifest["numerical_profile"]}),
                    "components": components})
    return jobs


def file_sha256(path):
    h = hashlib.sha256()
    with Path(path).open("rb") as stream:
        for block in iter(lambda: stream.read(1024*1024), b""): h.update(block)
    return h.hexdigest()


def artifact_identity(row):
    return digest({key: row.get(key) for key in ("stored_coefficients", "admitted_target",
                   "admitted_target_offset", "phases", "controls", "native_precision", "scalar_format",
                   "output_scale_native", "normalization_native", "strict_slack_native", "required_margin_native")})


def capture_provenance(harness, build_directory, manifest_path, build_receipt):
    import os
    import platform
    import subprocess
    root = Path(__file__).resolve().parents[4]
    receipt_path = Path(build_receipt).resolve(strict=True)
    receipt = load_build_receipt(receipt_path, root, build_directory, harness)
    def command(argv):
        completed = subprocess.run(argv, cwd=root, capture_output=True, text=True, check=False)
        return {"argv": list(map(str, argv)), "exit_code": completed.returncode,
                "stdout": completed.stdout, "stderr": completed.stderr}
    description = command([str(harness), "--describe-build"])
    if description["exit_code"] != 0: raise ValueError("native build description failed")
    native_build = json.loads(description["stdout"])
    if native_build != receipt["native_build"]:
        raise ValueError("native build description changed after preflight")
    build_association = receipt["build_association"]
    build_files = {name: file_sha256(build_directory/name) for name in ("CMakeCache.txt", "compile_commands.json")
                   if (build_directory/name).is_file()}
    if "CMakeCache.txt" not in build_files or "compile_commands.json" not in build_files:
        raise ValueError("recorded native build requires CMakeCache.txt and compile_commands.json")
    source_files = {str(p.relative_to(root)): file_sha256(p) for p in sorted(Path(__file__).parent.iterdir())
                    if p.is_file() and p.suffix in (".py", ".cpp", ".hpp", ".json", ".txt")}
    return {"source_commit": command(["git", "rev-parse", "HEAD"]),
            "source_tree": command(["git", "rev-parse", "HEAD^{tree}"]),
            "source_status": command(["git", "status", "--porcelain", "--untracked-files=no"]),
            "harness_path": str(harness), "harness_sha256": file_sha256(harness),
            "build_directory": str(build_directory), "build_files": build_files,
            "native_build": native_build, "build_association": build_association, "source_files": source_files,
            "build_receipt": {"path": str(receipt_path), "file_sha256": file_sha256(receipt_path),
                              "content": receipt},
            "manifest_file_sha256": file_sha256(manifest_path), "platform": platform.uname()._asdict(),
            "cpuinfo": Path("/proc/cpuinfo").read_text() if Path("/proc/cpuinfo").is_file() else None,
            "affinity": sorted(os.sched_getaffinity(0)) if hasattr(os, "sched_getaffinity") else None,
            "environment": {key: os.environ.get(key) for key in ("OMP_NUM_THREADS", "HPX_NUM_THREADS", "OMP_PROC_BIND", "OMP_PLACES", "MALLOC_CONF")}}


def run_campaign(args):
    import shutil
    import subprocess
    import sys
    manifest = load_manifest(args.manifest)
    harness, build_directory = args.harness.resolve(), args.build_directory.resolve()
    jobs = plan_campaign(manifest, args.profile, args.executors.split(","), args.hpx_workers)
    provenance = capture_provenance(harness, build_directory, args.manifest, args.build_receipt)
    if provenance["source_status"]["exit_code"] != 0 or provenance["source_status"]["stdout"]:
        raise ValueError("campaign requires a clean committed implementation")
    provenance["invocation"] = sys.argv
    output = args.output_directory.resolve()
    output.mkdir(parents=True, exist_ok=False)
    (output/"provenance.json").write_text(json.dumps(provenance, indent=2)+"\n")
    (output/"manifest.json").write_bytes(args.manifest.read_bytes())
    (output/"plan.json").write_text(json.dumps(jobs, indent=2)+"\n")
    campaign = {"schema_version": "1.0.0", "manifest_sha256": manifest["sha256"],
                "profile": args.profile, "provenance_sha256": digest(provenance),
                "performance_claim": False, "independent_accuracy": "not_invoked", "records": []}
    expected_manifest = provenance["manifest_file_sha256"]
    def attest():
        receipt_record = provenance["build_receipt"]
        if file_sha256(receipt_record["path"]) != receipt_record["file_sha256"]:
            raise ValueError("build receipt changed during campaign")
        verify_build_association(provenance["build_association"])
        if file_sha256(harness) != provenance["harness_sha256"] or file_sha256(args.manifest) != expected_manifest:
            raise ValueError("immutable binary or manifest changed during campaign")
        for name, checksum in provenance["build_files"].items():
            if file_sha256(build_directory/name) != checksum: raise ValueError("build provenance changed during campaign")
    time_program = shutil.which("time") if args.rss else None
    if time_program:
        time_identity = subprocess.run([time_program, "--version"], capture_output=True, text=True, check=False)
        if time_identity.returncode != 0 or "GNU" not in time_identity.stdout:
            raise ValueError("RSS requires a recorded GNU time executable")
        campaign["rss_tool"] = {"path": time_program, "sha256": file_sha256(time_program), "version": time_identity.stdout}
    def invoke(request, stem, rss=False):
        attest()
        input_path, output_path = output/(stem+".input.json"), output/(stem+".output.json")
        input_path.write_text(json.dumps(request, indent=2)+"\n")
        argv = [str(harness), "--input", str(input_path), "--output", str(output_path)]
        rss_path = output/(stem+".rss-kib.txt")
        if rss: argv = [time_program, "-f", "%M", "-o", str(rss_path)] + argv
        completed = subprocess.run(argv, capture_output=True, text=True, check=False)
        (output/(stem+".stdout.txt")).write_text(completed.stdout)
        (output/(stem+".stderr.txt")).write_text(completed.stderr)
        receipt = {"argv": argv, "exit_code": completed.returncode, "input_file_sha256": file_sha256(input_path)}
        if completed.returncode == 0 and output_path.is_file():
            row = json.loads(output_path.read_text())
            validate_child_record(row)
            if row["request_sha256"] != request["request_sha256"]:
                raise ValueError("native request association mismatch")
            receipt["output_file_sha256"] = file_sha256(output_path)
        else:
            row = {"schema_version": "1.0.0", "status": "infrastructure_failure", "failure": receipt,
                   "name": request["name"], "route": request["route"], "request_sha256": request["request_sha256"]}
        if rss:
            raw = rss_path.read_text().strip().splitlines() if rss_path.is_file() else []
            receipt["process_peak_rss_bytes"] = int(raw[-1])*1024 if raw and raw[-1].isdigit() else None
            receipt["rss_scope"] = "whole_child_including_setup_serialization_and_retained_output_no_accuracy"
        attest()
        (output/(stem+".receipt.json")).write_text(json.dumps(receipt, indent=2)+"\n")
        return row, receipt
    for number, job in enumerate(jobs):
        item = {k: v for k, v in job.items() if k != "components"}
        item["components"] = []
        if job["status"] == "planned":
            for index, request in enumerate(job["components"]):
                stem = f"{number:04d}-{index}"
                row, receipt = invoke(request, stem)
                row["artifact_sha256"] = artifact_identity(row)
                row["admitted_target_sha256"] = digest({"offset": row.get("admitted_target_offset"), "coefficients": row["admitted_target"]}) if row.get("admitted_target") else None
                row["process_receipt"] = receipt
                row["rss_pairs"] = []
                row["stage_profile"] = None
                if args.stage_profile and comparable_numerical(row):
                    child = dict(request, mode="profile", warmups=0, samples=1)
                    child.pop("request_sha256")
                    child["request_sha256"] = digest(child)
                    profiled, profile_receipt = invoke(child, stem+"-profile")
                    match = artifact_identity(profiled) == row["artifact_sha256"]
                    status = profiled.get("profile_status", "unavailable")
                    costs, error = None, None
                    if status == "completed" and comparable_numerical(profiled) and match:
                        try: costs = profile_stage_costs(profiled["profile_events"])
                        except ValueError as failure: error = str(failure); status = "incomplete_events"
                    row["stage_profile"] = {"status": status, "artifact_matches_timing": match,
                        "construction_interpolation": profiled.get("construction_interpolation") if match else None,
                        "numerical_status": profiled["status"], "process_receipt": profile_receipt,
                        "instrumented_whole_call_ns": profiled.get("duration_samples_ns"),
                        "instrumented_admitted_solve_ns": profiled.get("synthesis_duration_samples_ns"),
                        "buffer_payload_bytes": profiled.get("profile_buffer_payload_bytes"),
                        "dropped_events": profiled.get("profile_dropped_events"), "stages": costs,
                        "error": error, "stage_spans_are_additive": False}

                if args.rss and time_program and comparable_numerical(row):
                    for repeat in range(manifest[args.profile]["rss_pairs"]):
                        paired = {}
                        order = ("rss_control", "rss_case") if repeat%2 == 0 else ("rss_case", "rss_control")
                        for role in order:
                            child = dict(request, mode=role, warmups=0, samples=1)
                            child.pop("request_sha256")
                            child["request_sha256"] = digest(child)
                            child_row, child_receipt = invoke(child, f"{stem}-rss{repeat}-{role}", rss=True)
                            paired[role] = {"status": child_row["status"], "artifact_sha256": artifact_identity(child_row),
                                            "receipt": child_receipt}
                        case_peak = paired["rss_case"]["receipt"]["process_peak_rss_bytes"]
                        control_peak = paired["rss_control"]["receipt"]["process_peak_rss_bytes"]
                        valid = (paired["rss_case"]["status"] == "completed" and
                                 paired["rss_control"]["status"] == "control_completed" and
                                 paired["rss_case"]["artifact_sha256"] == row["artifact_sha256"] and
                                 case_peak is not None and control_peak is not None)
                        row["rss_pairs"].append({"launch_order": list(order), "observations": paired, "valid": valid,
                            "signed_case_minus_control_bytes": case_peak-control_peak if valid else None})
                row["rss_unavailable_reason"] = None if row["rss_pairs"] else ("not_selected" if not args.rss else "tool_or_clean_numerical_result_unavailable")
                item["components"].append(row)
            statuses = [row["status"] for row in item["components"]]
            item["status"] = "completed" if all(x == "completed" for x in statuses) else next(x for x in statuses if x != "completed")
        campaign["records"].append(item)
        attest()
        temporary = output/"campaign.json.new"
        temporary.write_text(json.dumps(campaign, indent=2)+"\n")
        temporary.replace(output/"campaign.json")
    return campaign



def profile_stage_costs(events):
    """Instrumented task-body intervals; not CPU time or whole async stage latency."""
    pending, intervals = {}, {}
    for event in events:
        if type(event["ns"]) is not int or event["ns"] < 0:
            raise ValueError("profile timestamp must use nonnegative integer nanoseconds")
        key = (event["stage"], event["task"])
        if event["kind"] == "start":
            if key in pending: raise ValueError("unmatched duplicate task start")
            pending[key] = event["ns"]
        elif event["kind"] == "finish":
            if key not in pending: raise ValueError("unmatched task finish")
            start = pending.pop(key)
            if event["ns"] < start: raise ValueError("unmatched negative task interval")
            intervals.setdefault(event["stage"], []).append((start, event["ns"]))
        else: raise ValueError("unknown profile event")
    if pending: raise ValueError("unmatched task start")
    result = {}
    for stage, spans in intervals.items():
        spans.sort()
        union, start, finish = 0, spans[0][0], spans[0][1]
        for left, right in spans[1:]:
            if left > finish:
                union += finish-start
                start, finish = left, right
            else: finish = max(finish, right)
        union += finish-start
        result[stage] = {"task_count": len(spans), "summed_task_service_ns": sum(b-a for a, b in spans),
                         "task_interval_union_ns": union,
                         "first_start_to_last_finish_ns": max(b for _, b in spans)-min(a for a, _ in spans),
                         "includes_all_submission_and_drainage": False,
                         "service_scope": "task_body_elapsed_including_waits_not_cpu_time",
                         "instrumented": True}
    return result


def main():
    import argparse
    parser = argparse.ArgumentParser(description="Run frozen approximation inputs; invoke accuracy separately.")
    parser.add_argument("--manifest", type=Path, default=Path(__file__).with_name("baseline-v1.json"))
    parser.add_argument("--harness", type=Path, required=True)
    parser.add_argument("--build-directory", type=Path, required=True)
    parser.add_argument("--build-receipt", type=Path, required=True)
    parser.add_argument("--output-directory", type=Path, required=True)
    parser.add_argument("--profile", choices=("smoke", "baseline"), default="smoke")
    parser.add_argument("--executors", default="sequenced,hpx")
    parser.add_argument("--hpx-workers", type=int, default=2)
    parser.add_argument("--rss", action="store_true")
    parser.add_argument("--stage-profile", action="store_true", help="launch a separate instrumented child per clean component")
    run_campaign(parser.parse_args())


if __name__ == "__main__":
    main()
