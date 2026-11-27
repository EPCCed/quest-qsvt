#!/usr/bin/env python3
"""Root-owned .17 acceptance/measurement; no setup-only or implicit rerun."""
import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys

SCRIPTS = Path(__file__).resolve().parent
from require_policy import require


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def write(path, value):
    path.write_text(json.dumps(value, sort_keys=True, indent=2) + "\n")


def git(*args):
    return subprocess.check_output(["git", *args], text=True).strip()


def inventory(root):
    return {str(path.relative_to(root)): {"sha256": digest(path), "bytes": path.stat().st_size}
            for path in sorted(root.rglob("*")) if path.is_file()
            and path.name != "artifacts.json"}


def physical_cpus():
    chosen, seen = [], set()
    for cpu in sorted(os.sched_getaffinity(0)):
        topology = Path(f"/sys/devices/system/cpu/cpu{cpu}/topology")
        key = tuple((topology / part).read_text().strip()
                    for part in ("physical_package_id", "core_id"))
        if key not in seen:
            chosen.append({"cpu": cpu, "package": key[0], "core": key[1]})
            seen.add(key)
        if len(chosen) == 4:
            return chosen
    raise RuntimeError("four distinct allowed physical cores required")


def ctest_artifacts(build):
    paths = [*(build / "Testing").rglob("*"),
             *(build / "test/qsp_tools").glob("unittests.*.xml")]
    return {path: (info.st_size, info.st_mtime_ns, info.st_ctime_ns)
            for path in paths if path.is_file() for info in (path.stat(),)}


def inspect_acceptance_cache(build, source):
    path = build / "CMakeCache.txt"
    if not path.exists():
        return {"reused": False, "cache": str(path)}
    cache = {}
    for line in path.read_text().splitlines():
        if line.startswith(("#", "//")) or "=" not in line:
            continue
        key, value = line.split("=", 1)
        cache[key.split(":", 1)[0]] = value
    for key, expected in (("CMAKE_HOME_DIRECTORY", str(source)),
                          ("quest_qsvt_ENABLE_QUEST", "OFF")):
        if cache.get(key) != expected:
            raise RuntimeError(f"acceptance cache {key} must be {expected!r}; "
                               f"found {cache.get(key)!r}")
    compilers = {}
    for key, variable in (("CMAKE_C_COMPILER", "CC"), ("CMAKE_CXX_COMPILER", "CXX")):
        active = os.environ.get(variable)
        executable = shutil.which(active) if active else None
        if executable is None:
            raise RuntimeError(f"acceptance cache reuse requires active {variable} to name an executable")
        expected = Path(executable).resolve()
        cached = cache.get(key)
        if not cached or not Path(cached).is_absolute() or Path(cached).resolve() != expected:
            raise RuntimeError(f"acceptance cache {key} must match active {variable} "
                               f"({expected}); found {cached!r}")
        compilers[key] = str(expected)
    return {"reused": True, "cache": str(path), "sha256": digest(path),
            "source": str(source), "compilers": compilers}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("phase", choices=("measure", "acceptance"))
    parser.add_argument("candidate")
    parser.add_argument("integration_base")
    parser.add_argument("output", type=Path)
    parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("--memory-high-gib", type=int, default=64)
    parser.add_argument("--memory-max-gib", type=int, default=80)
    parser.add_argument("--memory-swap-max-gib", type=int, default=2)
    parser.add_argument("--guard-tool", type=Path, required=True)
    parser.add_argument("--guard-receipt", type=Path, required=True)
    args = parser.parse_args()
    if not 1 <= args.jobs <= 2147483647:
        parser.error("--jobs must be in [1, 2147483647]")
    for sha in (args.candidate, args.integration_base):
        if re.fullmatch(r"[0-9a-f]{40}", sha) is None:
            raise RuntimeError("full exact commit hashes required")
    policy = require(args)
    source = Path.cwd().resolve()
    if git("rev-parse", "HEAD") != args.candidate or git("status", "--porcelain"):
        raise RuntimeError("candidate checkout must be exact and clean")
    subprocess.run(["git", "merge-base", "--is-ancestor", args.integration_base,
                    args.candidate], check=True)
    output = args.output
    if not output.is_absolute():
        raise RuntimeError("output must be a fresh absolute directory")
    if args.phase == "measure" and output.resolve().is_relative_to(source):
        raise RuntimeError("measurement evidence must be outside the attested source checkout")
    if output.exists() or output.is_symlink():
        raise RuntimeError("refusing to overwrite a prior run")
    if args.phase == "measure" and os.environ.get("QUEST_RELEASE_ITERATIVE_CACHE") != "0":
        raise RuntimeError("measurement setup requires cache disabled at launch")
    protocol = json.loads((SCRIPTS / "protocol.json").read_text())
    protocol["request"] = {"candidate": args.candidate, "integration_base": args.integration_base,
                           "phase": args.phase, "compile_jobs": args.jobs, "policy": policy}
    output.mkdir(parents=True)
    output = output.resolve()
    (output / "scripts").mkdir()
    for path in SCRIPTS.iterdir():
        if path.is_file():
            shutil.copy2(path, output / "scripts" / path.name)
    write(output / "protocol.json", protocol)
    receipt = {"candidate": args.candidate, "integration_base": args.integration_base,
               "phase": args.phase, "source": str(source), "output": str(output),
               "started_utc": datetime.now(timezone.utc).isoformat(), "policy": policy,
               "guard_receipt": str(args.guard_receipt),
               "guard_tool": {"path": str(args.guard_tool), "sha256": digest(args.guard_tool)},
               "compile_jobs": args.jobs, "commands": [], "exit": None}
    write(output / "receipt.json", receipt)

    def interrupted(signum, _frame):
        raise SystemExit(128 + signum)

    signal.signal(signal.SIGINT, interrupted)
    signal.signal(signal.SIGTERM, interrupted)

    def execute(label, argv, **kwargs):
        entry = {"label": label, "argv": list(map(str, argv)), "exit": None,
                 "cwd": str(kwargs.get("cwd", source))}
        receipt["commands"].append(entry)
        write(output / "receipt.json", receipt)
        print(f"{label}: {entry['argv']}", flush=True)
        with (output / (label + ".log")).open("w") as log:
            result = subprocess.run(entry["argv"], stdout=log, stderr=subprocess.STDOUT,
                                    check=False, **kwargs)
        entry["exit"] = result.returncode
        write(output / "receipt.json", receipt)
        if result.returncode:
            raise subprocess.CalledProcessError(result.returncode, entry["argv"])

    status = 1
    try:
        candidate_inputs = [source / "CMakePresets.json", source / "flake.lock", source / "devenv.lock"]
        candidate_inputs.extend(sorted((source / "test/qsp_tools/benchmarks/hpx_features").glob("*")))
        frozen = {"candidate": args.candidate, "integration_base": args.integration_base,
                  "protocol_sha256": digest(output / "protocol.json"),
                  "scripts": inventory(output / "scripts"),
                  "source_inputs": {str(p.relative_to(source)): digest(p) for p in candidate_inputs if p.is_file()},
                  "build_environment": {k: v for k, v in os.environ.items()
                                        if k.startswith("NIX_") or k in {
                                            "PATH", "CC", "CXX", "CMAKE_PREFIX_PATH", "TMPDIR",
                                            "CMAKE_BUILD_PARALLEL_LEVEL", "CTEST_PARALLEL_LEVEL",
                                            "QUEST_RELEASE_ITERATIVE_CACHE", "IN_NIX_SHELL", "DEVENV_ROOT",
                                            "CCACHE_DISABLE"}},
                  "policy": policy, "guard_tool": receipt["guard_tool"],
                  "allowed_affinity": sorted(os.sched_getaffinity(0)),
                  "physical_core_selection": physical_cpus()}
        write(output / "frozen-request.json", frozen)
        frozen_hash = digest(output / "frozen-request.json")
        if args.phase == "measure":
            prefix = args.candidate[:12]
            aliases = [(source / "out/ewh17-trials" / prefix, output / "trials"),
                       (source / "out/ewh17-campaign" / prefix, output / "campaign")]
            build_paths = [source / "out/build" / ("system-release-ewh17-" + name + "-" + prefix)
                           for name in ("trials", "campaign")]
            generator_root = output / "generator-build"
            for path in [*(a for a, _ in aliases), *build_paths]:
                if path.exists() or path.is_symlink():
                    raise RuntimeError(f"fresh candidate output/build path required: {path}")
            for alias, destination in aliases:
                destination.mkdir()
                alias.parent.mkdir(parents=True, exist_ok=True)
                alias.symlink_to(destination, target_is_directory=True)
                for name in ("protocol.json", "frozen-request.json"):
                    shutil.copy2(output / name, destination / name)
            # Generator outputs must stay outside the source checkout for its
            # closed source-attestation contract; root out/ is ignored by Git.
            environment = dict(os.environ, QUEST_HPX_TRIAL_GENERATOR_BUILD_ROOT=str(generator_root))
            execute("python-contracts", [sys.executable, "-m", "unittest", "discover", "-s",
                    "test/qsp_tools/benchmarks", "-p", "test_*.py", "-v"], env=environment)
            # Each committed full runner runs once: setup, validation, attestation,
            # then its measurements. Never call --setup-only first.
            for label, runner in (("trials", "run_trials.py"), ("campaign", "run_baseline_campaign.py")):
                execute(label, [sys.executable, source / "test/qsp_tools/benchmarks/hpx_features" / runner,
                                "--jobs", str(args.jobs)],
                        env=environment)
                complete = output / label / "completed.json"
                if json.loads(complete.read_text())["commit"] != args.candidate:
                    raise RuntimeError(f"{label} completion names a different commit")
        else:
            build = source / "out/build/system-debug-core"
            write(output / "acceptance-cache.json", inspect_acceptance_cache(build, source))
            targets = ["hpx_feature_trial_fault_tests", "hpx_feature_trial_tests",
                       "unit_tests_qsp_graph_execution", "unit_tests_qsp_graph_execution_runtime",
                       "unit_tests_nlft_executor_roots", "unit_tests_qsp_pipeline", "unit_tests_qsp_solvers"]
            execute("configure", ["cmake", "--preset", "system-debug", "-B", build,
                    "-U", "CMAKE_PROJECT*INCLUDE*", "-U", "MPI*",
                    "-U", "CMAKE_INTERPROCEDURAL_OPTIMIZATION*",
                    "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
                    "-Dquest_qsvt_TEMPLATE_TEST_COMPILE_JOBS=" + str(args.jobs),
                    "-Dquest_qsvt_ENABLE_CACHE=OFF",
                    "-Dquest_qsvt_ENABLE_PCH=OFF", "-Dquest_qsvt_ENABLE_UNITY_BUILD=OFF",
                    "-Dquest_qsvt_ENABLE_IPO=OFF", "-DCMAKE_UNITY_BUILD=OFF",
                    "-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF",
                    "-DCMAKE_C_COMPILER_LAUNCHER=", "-DCMAKE_CXX_COMPILER_LAUNCHER=",
                    "-Dquest_qsvt_ENABLE_QUEST=OFF",
                    "-DCMAKE_DISABLE_FIND_PACKAGE_QuEST=ON", "-DCMAKE_DISABLE_FIND_PACKAGE_MPI=ON",
                    "-Dquest_qsvt_ENABLE_MPI_TESTS=OFF", "-Dquest_qsvt_ENABLE_DOCS=OFF",
                    "-Dquest_qsvt_ENABLE_CALIPER_PROFILING=OFF",
                    "-Dquest_qsvt_ENABLE_INSTALL=OFF"])
            execute("build", ["cmake", "--build", build, "--parallel", str(args.jobs), "--target", *targets])
            for name in ("fault", "ordinary"):
                binary = targets[0 if name == "fault" else 1]
                execute(name, [build / "test/qsp_tools/benchmarks/hpx_features" / binary,
                        "--reporter", "xml", "--out", output / (name + ".xml")])
            prior_artifacts = ctest_artifacts(build)
            try:
                execute("public-tests", ["ctest", "--test-dir", build, "-j1", "--output-on-failure",
                        "--no-tests=error", "--output-junit", output / "public-tests.junit.xml",
                        "-R", r"^unittests\.(qsp_graph_execution|qsp_graph_execution_runtime|nlft_executor_roots|qsp_pipeline|qsp_solvers)\."])
            finally:
                raw = output / "ctest-raw"
                raw.mkdir()
                selection = []
                for path, identity in ctest_artifacts(build).items():
                    changed = prior_artifacts.get(path) != identity
                    selection.append({"source": str(path), "current_run": changed})
                    if changed:
                        destination = raw / path.relative_to(build)
                        destination.parent.mkdir(parents=True, exist_ok=True)
                        shutil.copy2(path, destination)
                write(output / "ctest-artifact-selection.json", selection)
            for name in ("CMakeCache.txt", "compile_commands.json"):
                shutil.copy2(build / name, output / name)
        if digest(output / "frozen-request.json") != frozen_hash:
            raise RuntimeError("frozen request changed during run")
        execute("whitespace", ["git", "diff", "--check"])
        if git("rev-parse", "HEAD") != args.candidate or git("status", "--porcelain"):
            raise RuntimeError("candidate checkout changed during run")
        status = 0
    except subprocess.CalledProcessError as error:
        status = error.returncode if error.returncode > 0 else 128 - error.returncode
        print(str(error), file=sys.stderr)
    except SystemExit as error:
        status = error.code if isinstance(error.code, int) else 1
        raise
    finally:
        receipt["exit"] = status
        receipt["finished_utc"] = datetime.now(timezone.utc).isoformat()
        write(output / "receipt.json", receipt)
        # Preserve guard-owned policy, lifecycle, and authoritative exit evidence
        # at its original path. The guard finishes after this recipe exits.
        write(output / "artifacts.json", inventory(output))
    return status


if __name__ == "__main__":
    raise SystemExit(main())
