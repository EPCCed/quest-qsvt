#!/usr/bin/env python3
"""Validate and plan schema-0.4 NLFT campaign harness runs."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import shlex
import subprocess
import sys
import tempfile
from collections.abc import Callable
from pathlib import Path
from typing import Any

import campaign_validation as contract


_AMBIENT_BUILD_VARIABLES = {
    "AR",
    "CC",
    "CFLAGS",
    "CMAKE_PREFIX_PATH",
    "CMAKE_TOOLCHAIN_FILE",
    "COMPILER_PATH",
    "CXX",
    "CXXFLAGS",
    "CPPFLAGS",
    "LDFLAGS",
    "LIBRARY_PATH",
    "LD",
    "NM",
    "CPATH",
    "C_INCLUDE_PATH",
    "CPLUS_INCLUDE_PATH",
    "GCC_EXEC_PREFIX",
    "OBJC_INCLUDE_PATH",
    "PKG_CONFIG_LIBDIR",
    "PKG_CONFIG_PATH",
    "PKG_CONFIG_SYSROOT_DIR",
    "RANLIB",
    "SDKROOT",
    "STRIP",
    "MACOSX_DEPLOYMENT_TARGET",
    "VCPKG_ROOT",
    "VCPKG_OVERLAY_PORTS",
    "VCPKG_OVERLAY_TRIPLETS",
}
_UNSAFE_LOADER_VARIABLES = {
    "LD_AUDIT",
    "LD_PRELOAD",
    "DYLD_FORCE_FLAT_NAMESPACE",
    "DYLD_INSERT_LIBRARIES",
}

_BUILD_DESCRIPTION_KEYS = {
    "schema_version",
    "build_identity_sha256",
    "api_generation",
    "project_version",
    "openmp_compiled",
    "uses_openmp",
    "cutoffs",
    "cplusplus",
}
_BUILD_CUTOFF_KEYS = {
    "nlft_coefficients",
    "weiss_pointwise",
    "weiss_residual_pairs",
}
_BUILD_STAMP_KEYS = {
    "schema_version",
    "build_id",
    "implementation_id",
    "implementation_commit",
    "build_identity_sha256",
    "executable",
    "describe",
}
_EXECUTABLE_IDENTITY_KEYS = {"absolute_path", "sha256"}


class CampaignRunError(RuntimeError):
    """The live environment or requested run disagrees with the manifest."""


def inspect_live_host(
    *,
    platform_name: str | None = None,
    command_output: Callable[[list[str], str], str] | None = None,
    text_reader: Callable[[Path], str] | None = None,
    affinity_reader: Callable[[], set[int]] | None = None,
    cpu_count_reader: Callable[[], int | None] | None = None,
    machine_reader: Callable[[], str] | None = None,
    kernel_release_reader: Callable[[], str] | None = None,
) -> dict[str, Any]:
    """Derive a platform-native, allocation-aware host identity."""

    selected_platform = sys.platform if platform_name is None else platform_name

    def output(command: list[str], label: str) -> str:
        if command_output is not None:
            value = command_output(command, label).strip()
        else:
            try:
                value = subprocess.run(
                    command, check=True, capture_output=True, text=True
                ).stdout.strip()
            except (OSError, subprocess.CalledProcessError) as error:
                raise CampaignRunError(f"cannot inspect host {label}: {error}") from error
        if not value:
            raise CampaignRunError(f"host {label} is empty")
        return value

    kernel_release = (
        platform.uname().release
        if kernel_release_reader is None
        else kernel_release_reader()
    )
    if selected_platform == "darwin":
        logical_cores = (
            os.cpu_count() if cpu_count_reader is None else cpu_count_reader()
        )
        if logical_cores is None or logical_cores < 1:
            raise CampaignRunError("host logical core count is unavailable")
        return {
            "cpu_model": output(
                ["/usr/sbin/sysctl", "-n", "machdep.cpu.brand_string"], "CPU model"
            ),
            "cpu_arch": output(
                ["/usr/sbin/sysctl", "-n", "hw.machine"], "architecture"
            ),
            "logical_cores": logical_cores,
            "os_name": "macOS",
            "os_version": output(
                ["/usr/bin/sw_vers", "-productVersion"], "OS version"
            ),
            "kernel_version": kernel_release,
        }
    if selected_platform.startswith("linux"):
        read_text = (
            (lambda path: path.read_text(encoding="utf-8"))
            if text_reader is None
            else text_reader
        )
        try:
            cpuinfo = read_text(Path("/proc/cpuinfo"))
            os_release = read_text(Path("/etc/os-release"))
        except OSError as error:
            raise CampaignRunError(f"cannot inspect Linux host: {error}") from error
        cpu_fields = {
            key.strip(): value.strip()
            for line in cpuinfo.splitlines()
            for key, separator, value in [line.partition(":")]
            if separator and value.strip()
        }
        cpu_model = next(
            (
                cpu_fields[key]
                for key in ("model name", "Hardware", "Processor", "cpu", "model")
                if key in cpu_fields
            ),
            "",
        )
        release_fields: dict[str, str] = {}
        try:
            for line in os_release.splitlines():
                if not line or line.lstrip().startswith("#"):
                    continue
                key, separator, value = line.partition("=")
                if not separator:
                    continue
                parsed = shlex.split(value)
                if len(parsed) != 1:
                    raise ValueError(f"invalid os-release field {key}")
                release_fields[key] = parsed[0]
        except ValueError as error:
            raise CampaignRunError(f"cannot parse Linux os-release: {error}") from error
        affinity = (
            set(os.sched_getaffinity(0))
            if affinity_reader is None
            else set(affinity_reader())
        )
        if not affinity:
            raise CampaignRunError("Linux CPU affinity is empty")
        architecture = platform.machine() if machine_reader is None else machine_reader()
        os_name = release_fields.get("NAME", "")
        os_version = release_fields.get("VERSION_ID", "")
        if not all((cpu_model, architecture, os_name, os_version, kernel_release)):
            raise CampaignRunError("Linux host identity is incomplete")
        return {
            "cpu_model": cpu_model,
            "cpu_arch": architecture,
            "logical_cores": len(affinity),
            "os_name": os_name,
            "os_version": os_version,
            "kernel_version": kernel_release,
        }
    raise CampaignRunError(
        f"campaign host inspection is unsupported on {selected_platform}"
    )


def verify_live_identity(
    expected: dict[str, Any], *, inspector: Callable[[], dict[str, Any]]
) -> dict[str, Any]:
    actual = inspector()
    if actual != expected:
        raise CampaignRunError(
            f"live identity mismatch: expected={expected} actual={actual}"
        )
    return actual


def verify_live_host(
    expected: dict[str, Any],
    inspector: Callable[[], dict[str, Any]] = inspect_live_host,
) -> dict[str, Any]:
    try:
        return verify_live_identity(expected, inspector=inspector)
    except CampaignRunError as error:
        raise CampaignRunError(str(error).replace("live identity", "host identity")) from error


def _ambient_environment_keys(environment: dict[str, str]) -> set[str]:
    return {
        key
        for key in environment
        if key.startswith(("OMP_", "KMP_", "GOMP_", "HPX_"))
        or key in _AMBIENT_BUILD_VARIABLES
        or key in _UNSAFE_LOADER_VARIABLES
        or key.startswith(("LD_", "DYLD_"))
    }


def campaign_environment(
    inherited: dict[str, str], executor: dict[str, Any]
) -> dict[str, str]:
    unexpected = _ambient_environment_keys(inherited)
    if unexpected:
        raise CampaignRunError(
            f"inherited campaign environment is not clean: {sorted(unexpected)}"
        )
    result = dict(inherited)
    if executor["kind"] == "openmp":
        requested = executor["requested_workers"]
        if not isinstance(requested, int) or isinstance(requested, bool) or requested < 1:
            raise CampaignRunError("OpenMP requested worker count must be positive")
        result["OMP_DYNAMIC"] = "FALSE"
        result["OMP_NUM_THREADS"] = str(requested)
    return result


def _sha256_file(path: Path, label: str) -> str:
    digest = hashlib.sha256()
    try:
        with path.open("rb") as source:
            for block in iter(lambda: source.read(1024 * 1024), b""):
                digest.update(block)
    except OSError as error:
        raise CampaignRunError(f"cannot read {label} {path}: {error}") from error
    return digest.hexdigest()


def verify_build_artifacts(
    build: dict[str, Any], *, binary: Path, build_stamp: Path
) -> None:
    if _sha256_file(binary, "binary") != build["binary_sha256"]:
        raise CampaignRunError("binary SHA-256 disagrees with manifest build")
    if _sha256_file(build_stamp, "build stamp") != build["build_stamp_sha256"]:
        raise CampaignRunError("build-stamp SHA-256 disagrees with manifest build")


def _exact_object(value: Any, keys: set[str], where: str) -> dict[str, Any]:
    try:
        return contract._exact_keys(value, keys, where)
    except contract.ValidationError as error:
        raise CampaignRunError(str(error)) from error


def _nonempty_string(value: Any, where: str) -> str:
    if not isinstance(value, str) or not value:
        raise CampaignRunError(f"{where} must be a non-empty string")
    return value


def _sha256(value: Any, where: str) -> str:
    text = _nonempty_string(value, where)
    if re.fullmatch(r"[0-9a-f]{64}", text) is None:
        raise CampaignRunError(f"{where} must be a lowercase SHA-256")
    return text


def _integer(value: Any, where: str, minimum: int = 0) -> int:
    if isinstance(value, bool) or not isinstance(value, int) or value < minimum:
        raise CampaignRunError(f"{where} must be an integer >= {minimum}")
    return value


def _build_description_object(value: Any) -> dict[str, Any]:
    description = _exact_object(value, _BUILD_DESCRIPTION_KEYS, "described build")
    for key in ("schema_version", "api_generation", "project_version"):
        _nonempty_string(description[key], f"described build.{key}")
    _sha256(
        description["build_identity_sha256"],
        "described build.build_identity_sha256",
    )
    _integer(description["cplusplus"], "described build.cplusplus", 202302)
    for key in ("openmp_compiled", "uses_openmp"):
        if not isinstance(description[key], bool):
            raise CampaignRunError(f"described build.{key} must be a boolean")
    cutoffs = description["cutoffs"]
    if cutoffs is not None:
        cutoff_record = _exact_object(
            cutoffs, _BUILD_CUTOFF_KEYS, "described build.cutoffs"
        )
        for key in _BUILD_CUTOFF_KEYS:
            _integer(cutoff_record[key], f"described build.cutoffs.{key}", 1)
    return description


def parse_build_description(encoded: str) -> dict[str, Any]:
    """Parse one exact schema-0.4 harness self-description."""

    try:
        value = json.loads(encoded, object_pairs_hook=contract._strict_object)
    except (json.JSONDecodeError, contract.ValidationError) as error:
        raise CampaignRunError(f"cannot parse described build: {error}") from error
    return _build_description_object(value)


def run_build_description(
    executable: Path, environment: dict[str, str]
) -> dict[str, Any]:
    """Execute the supplied binary's fixed self-description endpoint."""

    try:
        completed = subprocess.run(
            [str(executable), "--describe-build"],
            env=environment,
            capture_output=True,
            text=True,
        )
    except OSError as error:
        raise CampaignRunError(f"cannot execute described build: {error}") from error
    if completed.returncode != 0:
        raise CampaignRunError(
            f"described build exited with status {completed.returncode}"
        )
    return parse_build_description(completed.stdout)


def build_identity_sha256(
    manifest: dict[str, Any],
    implementation: dict[str, Any],
    build: dict[str, Any],
) -> str:
    """Bind one compiled harness to worker-independent build semantics."""

    semantic_build = {
        key: value
        for key, value in build.items()
        if key not in {"binary_sha256", "build_stamp_sha256"}
    }
    return contract.canonical_sha256(
        {
            "schema_version": manifest["schema_version"],
            "campaign_id": manifest["campaign_id"],
            "implementation": implementation,
            "build": semantic_build,
        }
    )


def expected_build_description(
    manifest: dict[str, Any],
    implementation: dict[str, Any],
    build: dict[str, Any],
) -> dict[str, Any]:
    generation = implementation["project_generation"]
    if re.fullmatch(r"\d+\.\d+", generation) is None:
        raise CampaignRunError(
            "implementation project_generation cannot identify project version"
        )
    api_generation = implementation["api_generation"]
    return {
        "api_generation": api_generation,
        "build_identity_sha256": build_identity_sha256(
            manifest, implementation, build
        ),
        "cplusplus": build["cplusplus"],
        "cutoffs": (
            {
                "nlft_coefficients": 2048,
                "weiss_pointwise": 16384,
                "weiss_residual_pairs": 65536,
            }
            if api_generation == "0.4"
            else None
        ),
        "openmp_compiled": build["provenance"]["build"]["openmp_enabled"],
        "project_version": f"{generation}.0",
        "schema_version": manifest["schema_version"],
        "uses_openmp": build["task_runtime"] == "openmp",
    }


def attest_build_contract(
    manifest: dict[str, Any],
    implementation: dict[str, Any],
    build: dict[str, Any],
    binary: Path,
    build_stamp: Path,
    environment: dict[str, str],
    *,
    description_runner: Callable[[Path, dict[str, str]], dict[str, Any]] = (
        run_build_description
    ),
) -> None:
    """Bind a hash-attested stamp and live binary description to the manifest."""

    verify_build_artifacts(build, binary=binary, build_stamp=build_stamp)
    try:
        stamp_value = contract._read_json(build_stamp)
    except contract.ValidationError as error:
        raise CampaignRunError(f"cannot parse build stamp: {error}") from error
    stamp = _exact_object(stamp_value, _BUILD_STAMP_KEYS, "build stamp")
    expected_description = expected_build_description(
        manifest, implementation, build
    )
    executable = _exact_object(
        stamp["executable"], _EXECUTABLE_IDENTITY_KEYS, "build stamp.executable"
    )
    expected_stamp = {
        "schema_version": manifest["schema_version"],
        "build_id": build["id"],
        "implementation_id": implementation["id"],
        "implementation_commit": implementation["git_commit"],
        "build_identity_sha256": expected_description["build_identity_sha256"],
        "executable": {
            "absolute_path": str(binary.resolve()),
            "sha256": build["binary_sha256"],
        },
        "describe": expected_description,
    }
    _nonempty_string(executable["absolute_path"], "build stamp executable path")
    _sha256(executable["sha256"], "build stamp executable SHA-256")
    _build_description_object(stamp["describe"])
    if stamp != expected_stamp:
        raise CampaignRunError("build stamp disagrees with manifest or binary")
    actual_description = _build_description_object(
        description_runner(binary, environment)
    )
    if actual_description != expected_description:
        raise CampaignRunError("described build disagrees with manifest build")
    verify_build_artifacts(build, binary=binary, build_stamp=build_stamp)


def _git_output(repository: Path, arguments: list[str], *, binary: bool = False) -> Any:
    try:
        completed = subprocess.run(
            ["git", *arguments],
            cwd=repository,
            check=True,
            capture_output=True,
            text=not binary,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect vcpkg repository: {error}") from error
    return completed.stdout if binary else completed.stdout.strip()


def _relative_file_records(
    root: Path, relative_paths: list[str]
) -> list[dict[str, str]]:
    records = []
    for relative in sorted(relative_paths):
        path = root / relative
        if (
            Path(relative).is_absolute()
            or ".." in Path(relative).parts
            or not path.is_file()
        ):
            raise CampaignRunError(f"vcpkg identity file is invalid: {relative}")
        records.append({"path": relative, "sha256": _sha256_file(path, "vcpkg file")})
    return records


def _relative_bundle_sha256(root: Path, records: list[dict[str, str]]) -> str:
    digest = hashlib.sha256()
    for record in records:
        path = root / record["path"]
        digest.update(record["path"].encode())
        digest.update(b"\0")
        digest.update(path.read_bytes())
    return digest.hexdigest()


def inspect_vcpkg_provenance(build: dict[str, Any]) -> dict[str, Any]:
    """Recompute the configured vcpkg repository and manifest identities."""

    toolchain = Path(build["vcpkg_toolchain_file"]).resolve()
    manifest_root = Path(build["dependency_manifest_dir"]).resolve()
    repository = Path(
        _git_output(toolchain.parent, ["rev-parse", "--show-toplevel"])
    ).resolve()
    if toolchain != repository / "scripts" / "buildsystems" / "vcpkg.cmake":
        raise CampaignRunError("vcpkg toolchain path does not identify repository root")
    commit = _git_output(repository, ["rev-parse", "HEAD"])
    status_bytes = _git_output(
        repository,
        ["status", "--porcelain=v1", "--untracked-files=all"],
        binary=True,
    )
    try:
        status_lines = status_bytes.decode().splitlines()
    except UnicodeDecodeError as error:
        raise CampaignRunError("vcpkg status is not UTF-8") from error
    if untracked := [line[3:] for line in status_lines if line.startswith("?? ")]:
        raise CampaignRunError(f"untracked vcpkg paths are unsupported: {untracked}")
    modified_paths = []
    for line in status_lines:
        if len(line) < 4 or " -> " in line[3:]:
            raise CampaignRunError("vcpkg status record is malformed")
        modified_paths.append(line[3:])
    modified_paths.sort()
    diff = _git_output(repository, ["diff", "--binary", "HEAD"], binary=True)
    if bool(modified_paths) != bool(diff):
        raise CampaignRunError("vcpkg dirty status and diff disagree")
    triplet_name = f"{build['vcpkg_target_triplet']}.cmake"
    candidates = [
        f"triplets/{triplet_name}",
        f"triplets/community/{triplet_name}",
    ]
    triplets = [relative for relative in candidates if (repository / relative).is_file()]
    if len(triplets) != 1:
        raise CampaignRunError("vcpkg target triplet must resolve to exactly one file")
    platform_toolchain = (
        "scripts/toolchains/osx.cmake"
        if sys.platform == "darwin"
        else "scripts/toolchains/linux.cmake"
        if sys.platform.startswith("linux")
        else None
    )
    if platform_toolchain is None:
        raise CampaignRunError(f"vcpkg platform is unsupported on {sys.platform}")
    platform_records = _relative_file_records(repository, [platform_toolchain])
    triplet_records = _relative_file_records(repository, triplets)
    manifest_names = [
        name
        for name in ("vcpkg.json", "vcpkg-configuration.json")
        if (manifest_root / name).is_file()
    ]
    if "vcpkg.json" not in manifest_names:
        raise CampaignRunError("dependency manifest bundle misses vcpkg.json")
    manifest_records = _relative_file_records(manifest_root, manifest_names)
    return {
        "repository_root": str(repository),
        "git_commit": commit,
        "git_dirty": bool(modified_paths),
        "git_diff_sha256": hashlib.sha256(diff).hexdigest() if diff else None,
        "modified_paths": modified_paths,
        "toolchain_sha256": _sha256_file(toolchain, "vcpkg toolchain"),
        "platform_toolchain_files": platform_records,
        "triplet_files": triplet_records,
        "triplet_bundle_sha256": _relative_bundle_sha256(repository, triplet_records),
        "overlay_ports": [],
        "overlay_triplets": [],
        "dependency_manifest_files": manifest_records,
        "dependency_manifest_bundle_sha256": _relative_bundle_sha256(
            manifest_root, manifest_records
        ),
    }


def inspect_compiler_provenance(expected: dict[str, Any]) -> dict[str, Any]:
    identities = []
    for key in ("c_executable", "cxx_executable"):
        executable = Path(expected[key])
        try:
            version_line = subprocess.run(
                [str(executable), "--version"],
                check=True,
                capture_output=True,
                text=True,
            ).stdout.splitlines()[0]
            target = subprocess.run(
                [str(executable), "-dumpmachine"],
                check=True,
                capture_output=True,
                text=True,
            ).stdout.strip()
        except (OSError, subprocess.CalledProcessError, IndexError) as error:
            raise CampaignRunError(f"cannot inspect compiler identity: {error}") from error
        lowered = version_line.lower()
        compiler_id = (
            "AppleClang"
            if "apple clang" in lowered
            else "Clang"
            if "clang" in lowered
            else "GNU"
            if "gcc" in lowered or "g++" in lowered
            else ""
        )
        match = re.search(r"(?:version\s+|\)\s+)(\d+\.\d+(?:\.\d+)?)", version_line)
        if not compiler_id or match is None or not target:
            raise CampaignRunError(f"unrecognized compiler identity: {version_line}")
        identities.append((compiler_id, match.group(1), target))
    expected_identity = (expected["id"], expected["version"], expected["target"])
    if any(identity != expected_identity for identity in identities):
        raise CampaignRunError("compiler identity mismatch")
    return expected.copy()


def inspect_runtime_provenance(expected: dict[str, Any]) -> dict[str, Any]:
    runtime = Path(expected["absolute_path"])
    if not runtime.is_absolute() or not runtime.is_file():
        raise CampaignRunError(f"task runtime is missing: {runtime}")
    actual = expected.copy()
    actual["absolute_path"] = str(runtime.resolve())
    actual["sha256"] = _sha256_file(runtime.resolve(), "task runtime")
    return actual


def attest_live_build(
    build: dict[str, Any],
    binary: Path,
    build_stamp: Path,
    *,
    host_inspector: Callable[[], dict[str, Any]] = inspect_live_host,
    compiler_inspector: Callable[[dict[str, Any]], dict[str, Any]] = (
        inspect_compiler_provenance
    ),
    vcpkg_inspector: Callable[[dict[str, Any]], dict[str, Any]] | None = None,
    runtime_inspector: Callable[[dict[str, Any]], dict[str, Any]] = (
        inspect_runtime_provenance
    ),
) -> None:
    """Re-attest mutable host/toolchain/runtime inputs and supplied artifacts."""

    verify_build_artifacts(build, binary=binary, build_stamp=build_stamp)
    provenance = build["provenance"]
    verify_live_host(provenance["host"], host_inspector)
    verify_live_identity(
        provenance["compiler"],
        inspector=lambda: compiler_inspector(provenance["compiler"]),
    )
    build_provenance = provenance["build"]
    expected_vcpkg = build_provenance["vcpkg_provenance"]
    verify_live_identity(
        expected_vcpkg,
        inspector=lambda: (
            inspect_vcpkg_provenance(build_provenance)
            if vcpkg_inspector is None
            else vcpkg_inspector(expected_vcpkg)
        ),
    )
    runtime = provenance["runtime"]
    if runtime is not None:
        verify_live_identity(runtime, inspector=lambda: runtime_inspector(runtime))


def load_validated_manifest(path: str | Path) -> dict[str, Any]:
    manifest_path = Path(path)
    try:
        return contract._validate_manifest(contract._read_json(manifest_path), manifest_path)
    except contract.ValidationError as error:
        raise CampaignRunError(str(error)) from error


def _indexed_manifest(
    manifest: dict[str, Any],
) -> tuple[dict[str, Any], dict[str, Any], dict[str, Any]]:
    implementations = {item["id"]: item for item in manifest["implementations"]}
    builds = {item["id"]: item for item in manifest["builds"]}
    runs = {item["id"]: item for item in manifest["runs"]}
    return implementations, builds, runs


def _harness_command(
    *,
    harness: Path,
    manifest_path: Path,
    manifest: dict[str, Any],
    implementation: dict[str, Any],
    build: dict[str, Any],
    run: dict[str, Any],
    case: dict[str, Any],
    scope: str,
    output: Path = Path("/dev/null"),
    dry_run: bool = True,
) -> list[str]:
    corpus_path = Path(manifest["corpus"]["path"])
    if not corpus_path.is_absolute():
        corpus_path = (manifest_path.parent / corpus_path).resolve()
    executor = run["executor"]
    command = [
        str(harness),
        f"--corpus={corpus_path}",
        f"--corpus-record-path={manifest['corpus']['path']}",
        f"--corpus-sha256={manifest['corpus']['sha256']}",
        f"--case-id={case['case_id']}",
        f"--scope={scope}",
        f"--run-id={run['id']}",
        f"--implementation-id={implementation['id']}",
        f"--build-id={build['id']}",
        f"--implementation-commit={implementation['git_commit']}",
        f"--binary-sha256={build['binary_sha256']}",
        f"--build-stamp-sha256={build['build_stamp_sha256']}",
        "--provenance-sha256="
        + contract.canonical_sha256(
            {"implementation": implementation, "build": build, "run": run}
        ),
        f"--executor-kind={executor['kind']}",
        f"--effective-workers={executor['effective_workers']}",
        f"--warmup-count={manifest['warmup_count']}",
        f"--sample-count={manifest['sample_count']}",
        "--mode=canonical",
        f"--output={output}",
    ]
    for name in ("requested_workers", "scheduler", "pool"):
        value = executor[name]
        if value is not None:
            command.append(f"--{name.replace('_', '-')}={value}")
    if dry_run:
        command.append("--dry-run")
    return command


def dry_run_plan(
    manifest_path: str | Path,
    harnesses: dict[str, Path],
    *,
    run_id: str | None = None,
    case_id: str | None = None,
    scope: str | None = None,
) -> list[list[str]]:
    path = Path(manifest_path)
    manifest = load_validated_manifest(path)
    implementations, builds, runs = _indexed_manifest(manifest)
    expected_builds = set(builds)
    supplied_builds = set(harnesses)
    if missing := expected_builds - supplied_builds:
        raise CampaignRunError(f"missing harness mapping for builds: {sorted(missing)}")
    if unknown := supplied_builds - expected_builds:
        raise CampaignRunError(f"harness mapping names unknown build IDs: {sorted(unknown)}")
    if run_id is not None and run_id not in runs:
        raise CampaignRunError(f"unknown run id: {run_id}")
    cases = {item["case_id"]: item for item in manifest["cases"]}
    if case_id is not None and case_id not in cases:
        raise CampaignRunError(f"unknown case id: {case_id}")
    if scope is not None and scope not in contract.SCOPES:
        raise CampaignRunError(f"unknown scope contract: {scope}")

    commands = []
    for run in manifest["runs"]:
        if run_id is not None and run["id"] != run_id:
            continue
        build = builds[run["build_id"]]
        implementation = implementations[build["implementation_id"]]
        for case in manifest["cases"]:
            if case_id is not None and case["case_id"] != case_id:
                continue
            for selected_scope in implementation["capabilities"][
                "scope_contract_ids"
            ]:
                if scope is not None and selected_scope != scope:
                    continue
                commands.append(
                    _harness_command(
                        harness=harnesses[build["id"]],
                        manifest_path=path,
                        manifest=manifest,
                        implementation=implementation,
                        build=build,
                        run=run,
                        case=case,
                        scope=selected_scope,
                    )
                )
    if not commands:
        raise CampaignRunError("selected run/case/scope has no supported measurement")
    return commands


def _command_option(command: list[str], name: str) -> str:
    prefix = f"--{name}="
    matches = [argument[len(prefix) :] for argument in command if argument.startswith(prefix)]
    if len(matches) != 1:
        raise CampaignRunError(f"internal harness command lacks one {prefix}")
    return matches[0]


def _existing_result_keys(
    manifest_path: Path, output: Path
) -> tuple[set[tuple[str, str, str]], contract.Campaign | None]:
    if not output.exists():
        return set(), None
    try:
        campaign = contract.load_campaign(manifest_path, output, allow_partial=True)
    except contract.ValidationError as error:
        raise CampaignRunError(f"existing output is invalid: {error}") from error
    return {
        (row["run_id"], row["case_id"], row["scope_contract_id"])
        for row in campaign.rows
    }, campaign


def _validate_delta(
    manifest_path: Path,
    delta: Path,
    expected_key: tuple[str, str, str],
) -> None:
    try:
        campaign = contract.load_campaign(manifest_path, delta, allow_partial=True)
    except contract.ValidationError as error:
        raise CampaignRunError(f"harness result delta is invalid: {error}") from error
    keys = {
        (row["run_id"], row["case_id"], row["scope_contract_id"])
        for row in campaign.rows
    }
    if keys != {expected_key}:
        raise CampaignRunError(
            f"harness delta does not contain expected measurement {expected_key}"
        )


def _publish_delta(
    manifest_path: Path,
    output: Path,
    delta: Path,
    expected_key: tuple[str, str, str],
    before_publish: Callable[[], None],
) -> None:
    observed, _ = _existing_result_keys(manifest_path, output)
    if expected_key in observed:
        raise CampaignRunError(f"refusing to overwrite existing measurement {expected_key}")
    output.parent.mkdir(parents=True, exist_ok=True)
    stage_name: str | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb",
            dir=output.parent,
            prefix=f".{output.name}.stage.",
            suffix=".jsonl",
            delete=False,
        ) as stage:
            stage_name = stage.name
            if output.exists():
                existing = output.read_bytes()
                stage.write(existing)
                if existing and not existing.endswith(b"\n"):
                    raise CampaignRunError("existing output lacks a final newline")
            stage.write(delta.read_bytes())
        stage_path = Path(stage_name)
        contract.load_campaign(manifest_path, stage_path, allow_partial=True)
        before_publish()
        os.replace(stage_path, output)
        stage_name = None
    except contract.ValidationError as error:
        raise CampaignRunError(f"merged output is invalid: {error}") from error
    finally:
        if stage_name is not None:
            Path(stage_name).unlink(missing_ok=True)


def run_campaign(
    manifest_path: str | Path,
    harnesses: dict[str, Path],
    build_stamps: dict[str, Path],
    output: str | Path,
    *,
    run_id: str | None = None,
    case_id: str | None = None,
    scope: str | None = None,
    inherited_environment: dict[str, str] | None = None,
    attestor: Callable[[dict[str, Any], Path, Path], None] = attest_live_build,
    description_runner: Callable[[Path, dict[str, str]], dict[str, Any]] = (
        run_build_description
    ),
    subprocess_runner: Callable[..., Any] = subprocess.run,
) -> int:
    """Execute missing attested leaves and atomically resume one timing JSONL."""

    path = Path(manifest_path)
    destination = Path(output)
    manifest = load_validated_manifest(path)
    implementations = {
        item["id"]: item for item in manifest["implementations"]
    }
    builds = {item["id"]: item for item in manifest["builds"]}
    runs = {item["id"]: item for item in manifest["runs"]}
    if set(build_stamps) != set(builds):
        missing = sorted(set(builds) - set(build_stamps))
        unknown = sorted(set(build_stamps) - set(builds))
        raise CampaignRunError(
            f"build-stamp mapping differs from builds: missing={missing} unknown={unknown}"
        )
    commands = dry_run_plan(
        path,
        harnesses,
        run_id=run_id,
        case_id=case_id,
        scope=scope,
    )
    observed, existing_campaign = _existing_result_keys(path, destination)

    def environment_for(run: dict[str, Any]) -> dict[str, str]:
        return campaign_environment(
            dict(os.environ) if inherited_environment is None else inherited_environment,
            run["executor"],
        )

    def reattest(build: dict[str, Any], run: dict[str, Any]) -> None:
        binary = harnesses[build["id"]]
        stamp = build_stamps[build["id"]]
        environment = environment_for(run)
        attestor(build, binary, stamp)
        attest_build_contract(
            manifest,
            implementations[build["implementation_id"]],
            build,
            binary,
            stamp,
            environment,
            description_runner=description_runner,
        )

    if existing_campaign is not None:
        existing_runs = {row["run_id"] for row in existing_campaign.rows}
        for existing_run_id in sorted(existing_runs):
            existing_run = runs[existing_run_id]
            reattest(builds[existing_run["build_id"]], existing_run)

    for dry_command in commands:
        key = (
            _command_option(dry_command, "run-id"),
            _command_option(dry_command, "case-id"),
            _command_option(dry_command, "scope"),
        )
        if key in observed:
            continue
        build_id = _command_option(dry_command, "build-id")
        build = builds[build_id]
        binary = harnesses[build_id]
        stamp = build_stamps[build_id]
        run = runs[key[0]]
        environment = environment_for(run)
        reattest(build, run)
        destination.parent.mkdir(parents=True, exist_ok=True)
        delta_name: str | None = None
        try:
            with tempfile.NamedTemporaryFile(
                mode="wb",
                dir=destination.parent,
                prefix=f".{destination.name}.delta.",
                suffix=".jsonl",
                delete=False,
            ) as delta_file:
                delta_name = delta_file.name
            delta = Path(delta_name)
            command = [
                argument
                for argument in dry_command
                if argument != "--dry-run" and not argument.startswith("--output=")
            ]
            command.append(f"--output={delta}")
            completed = subprocess_runner(command, env=environment)
            if completed.returncode != 0:
                return int(completed.returncode)
            _validate_delta(path, delta, key)
            _publish_delta(
                path,
                destination,
                delta,
                key,
                before_publish=lambda: reattest(build, run),
            )
            observed.add(key)
        finally:
            if delta_name is not None:
                Path(delta_name).unlink(missing_ok=True)
    return 0


def _harness_mappings(values: list[str]) -> dict[str, Path]:
    result: dict[str, Path] = {}
    for value in values:
        build_id, separator, raw_path = value.partition("=")
        if not separator or not build_id or not raw_path:
            raise CampaignRunError("--harness must use BUILD_ID=PATH")
        if build_id in result:
            raise CampaignRunError(f"duplicate --harness build ID: {build_id}")
        result[build_id] = Path(raw_path)
    return result


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="operation", required=True)
    validate = subparsers.add_parser("validate", help="validate one manifest")
    validate.add_argument("--manifest", type=Path, required=True)
    dry_run = subparsers.add_parser(
        "dry-run", help="print the exact harness DAG leaves without executing them"
    )
    dry_run.add_argument("--manifest", type=Path, required=True)
    dry_run.add_argument(
        "--harness", action="append", required=True, metavar="BUILD_ID=PATH"
    )
    dry_run.add_argument("--run-id")
    dry_run.add_argument("--case-id")
    dry_run.add_argument("--scope", choices=contract.SCOPES)
    run = subparsers.add_parser(
        "run", help="execute and atomically resume supplied attested harnesses"
    )
    run.add_argument("--manifest", type=Path, required=True)
    run.add_argument(
        "--harness", action="append", required=True, metavar="BUILD_ID=PATH"
    )
    run.add_argument(
        "--build-stamp", action="append", required=True, metavar="BUILD_ID=PATH"
    )
    run.add_argument("--output", type=Path, required=True)
    run.add_argument("--run-id")
    run.add_argument("--case-id")
    run.add_argument("--scope", choices=contract.SCOPES)
    return parser


def main(argv: list[str] | None = None) -> int:
    arguments = _parser().parse_args(argv)
    try:
        if arguments.operation == "validate":
            manifest = load_validated_manifest(arguments.manifest)
            print(
                f"validated schema {manifest['schema_version']} campaign "
                f"{manifest['campaign_id']}"
            )
            return 0
        harnesses = _harness_mappings(arguments.harness)
        if arguments.operation == "run":
            build_stamps = _harness_mappings(arguments.build_stamp)
            return run_campaign(
                arguments.manifest,
                harnesses,
                build_stamps,
                arguments.output,
                run_id=arguments.run_id,
                case_id=arguments.case_id,
                scope=arguments.scope,
            )
        plan = dry_run_plan(
            arguments.manifest,
            harnesses,
            run_id=arguments.run_id,
            case_id=arguments.case_id,
            scope=arguments.scope,
        )
        for command in plan:
            print(shlex.join(command))
        return 0
    except (CampaignRunError, OSError) as error:
        print(f"campaign runner: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
