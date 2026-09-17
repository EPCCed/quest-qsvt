#!/usr/bin/env python3
"""Run one validated NLFT campaign configuration from a schema-0.4 manifest."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import json
import os
import platform
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import shlex
from typing import Any, Callable, Sequence

import campaign_validation as contract


HARNESS_SOURCES = (
    "nlft_bench_harness.cpp",
    "nlft_bench_campaign.hpp",
    "nlft_bench_io.hpp",
    "nlft_bench_models.hpp",
)
ADAPTER_CMAKE = Path("benchmarks/baseline_adapter/CMakeLists.txt.in")
BASELINE_OVERLAY = Path("benchmarks/baseline_overlay/CPM.cmake")

CANONICAL_CORPUS = contract.CANONICAL_CORPUS
QSVT_PAPER_COMMIT = contract.QSVT_PAPER_COMMIT
QSVT_PAPER_SNAPSHOT_DIRECTORY = Path(contract.QSVT_PAPER_SNAPSHOT_DIRECTORY)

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
}
_UNSAFE_LOADER_VARIABLES = {
    "LD_AUDIT",
    "LD_PRELOAD",
    "DYLD_FORCE_FLAT_NAMESPACE",
    "DYLD_INSERT_LIBRARIES",
}
def _is_captured_toolchain_variable(name: str) -> bool:
    """Treat every Nix wrapper control as explicit provenance or contamination."""

    return name.startswith("NIX_")


class CampaignRunError(RuntimeError):
    """The executable or source state disagrees with the campaign manifest."""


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
    """Derive the comparison host from platform-native, allocation-aware inputs."""

    selected_platform = sys.platform if platform_name is None else platform_name

    def output(command: list[str], label: str) -> str:
        if command_output is not None:
            value = command_output(command, label).strip()
            if not value:
                raise CampaignRunError(f"host {label} is empty")
            return value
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
                ["/usr/sbin/sysctl", "-n", "machdep.cpu.brand_string"],
                "CPU model",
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
        cpu_fields: dict[str, str] = {}
        for line in cpuinfo.splitlines():
            key, separator, value = line.partition(":")
            if separator and value.strip() and key.strip() not in cpu_fields:
                cpu_fields[key.strip()] = value.strip()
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
        architecture = (
            platform.machine() if machine_reader is None else machine_reader()
        )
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


def verify_live_host(
    expected: dict[str, Any],
    inspector: Callable[[], dict[str, Any]] = inspect_live_host,
) -> dict[str, Any]:
    actual = inspector()
    if actual != expected:
        raise CampaignRunError(
            f"host identity mismatch: expected={expected} actual={actual}"
        )
    return actual


def _parallel_environment_keys(environment: dict[str, str]) -> set[str]:
    return {
        key
        for key in environment
        if key.startswith(("OMP_", "KMP_", "GOMP_"))
        or key in _AMBIENT_BUILD_VARIABLES
        or key in _UNSAFE_LOADER_VARIABLES
        or key.startswith(("LD_", "DYLD_"))
        or key.startswith("CMAKE_")
        or key.startswith(("CCC_", "CLANG_", "GCC_"))
        or _is_captured_toolchain_variable(key)
    }


def campaign_environment(
    inherited: dict[str, str],
    requested_threads: int | None,
    toolchain_environment: dict[str, str] | None = None,
) -> dict[str, str]:
    declared = {} if toolchain_environment is None else dict(toolchain_environment)
    if any(not _is_captured_toolchain_variable(key) for key in declared):
        raise CampaignRunError("toolchain environment contains an unsupported variable")
    mismatched = {
        key for key in declared if inherited.get(key) not in (None, declared[key])
    }
    unexpected = _parallel_environment_keys(inherited) - set(declared)
    if unexpected or mismatched:
        raise CampaignRunError(
            "inherited campaign environment is not clean: "
            f"{sorted(unexpected | mismatched)}"
        )
    result = {key: value for key, value in inherited.items() if key not in declared}
    result.update(declared)
    result["OMP_DYNAMIC"] = "FALSE"
    if requested_threads is not None:
        if requested_threads < 1:
            raise CampaignRunError("requested thread count must be positive")
        result["OMP_NUM_THREADS"] = str(requested_threads)
    return result


def verify_campaign_environment(
    environment: dict[str, str], requested_threads: int | None
) -> None:
    expected = {"OMP_DYNAMIC": "FALSE"}
    if requested_threads is not None:
        expected["OMP_NUM_THREADS"] = str(requested_threads)
    observed = {
        key: value
        for key, value in environment.items()
        if key.startswith(("OMP_", "KMP_", "GOMP_"))
    }
    if observed != expected:
        if observed.get("OMP_NUM_THREADS") != expected.get("OMP_NUM_THREADS"):
            raise CampaignRunError(
                f"OMP_NUM_THREADS mismatch: expected={expected.get('OMP_NUM_THREADS')} "
                f"actual={observed.get('OMP_NUM_THREADS')}"
            )
        raise CampaignRunError(
            "unexpected OMP/KMP/GOMP environment: "
            f"expected={expected} actual={observed}"
        )


def inspect_openmp_runtime_identity(
    library: Path, *, platform_name: str | None = None
) -> dict[str, str]:
    resolved = library.resolve()
    if not resolved.is_file():
        raise CampaignRunError(f"OpenMP runtime is missing: {resolved}")
    selected_platform = sys.platform if platform_name is None else platform_name
    if selected_platform == "darwin":
        if resolved.name != "libomp.dylib":
            raise CampaignRunError(f"OpenMP runtime version is invalid: {resolved}")
        name = "libomp"
        version_match = next(
            (
                re.search(r"(?:^|[-_])(?:openmp|libomp)-?([0-9]+(?:\.[0-9]+)+)", part)
                for part in reversed(resolved.parts[:-1])
                if re.search(r"(?:^|[-_])(?:openmp|libomp)-?([0-9]+(?:\.[0-9]+)+)", part)
            ),
            None,
        )
        if version_match is None:
            # Homebrew keeps the bare version as the directory after Cellar/libomp.
            version_match = next(
                (re.fullmatch(r"([0-9]+(?:\.[0-9]+)+(?:_[0-9]+)?)", part) for part in reversed(resolved.parts[:-1]) if re.fullmatch(r"[0-9]+(?:\.[0-9]+)+(?:_[0-9]+)?", part)),
                None,
            )
        if version_match is None:
            raise CampaignRunError(f"OpenMP runtime version cannot be derived from {resolved}")
        version = version_match.group(1).replace("_", ".")
    elif selected_platform.startswith("linux"):
        match = re.fullmatch(
            r"(lib(?:gomp|omp))\.so(?:\.(\d+(?:\.\d+)*))?", resolved.name
        )
        if match is None:
            raise CampaignRunError(
                f"Linux OpenMP runtime identity is invalid: {resolved}"
            )
        name, version = match.groups()
        if version is None:
            version_match = next(
                (re.search(r"(?:^|[-_])(?:openmp|libomp|gcc)-?([0-9]+(?:\.[0-9]+)+)", part) for part in reversed(resolved.parts[:-1]) if re.search(r"(?:^|[-_])(?:openmp|libomp|gcc)-?([0-9]+(?:\.[0-9]+)+)", part)),
                None,
            )
            if version_match is None:
                raise CampaignRunError(f"OpenMP runtime version cannot be derived from {resolved}")
            version = version_match.group(1)
    else:
        raise CampaignRunError(
            f"OpenMP runtime inspection is unsupported on {selected_platform}"
        )
    return {
        "name": name,
        "version": version,
        "absolute_path": str(resolved),
        "sha256": _sha256_file(resolved),
    }


def inspect_dependency_provenance(build: dict[str, Any]) -> dict[str, Any]:
    """Rehash every declared dependency input under its ordered prefix root."""

    expected = build["dependency_provenance"]
    roots = expected["roots"]
    root_map = {record["id"]: Path(record["absolute_path"]) for record in roots}
    if list(root_map) != [record["id"] for record in roots]:
        raise CampaignRunError("dependency root identifiers are not unique")
    files: list[dict[str, str]] = []
    for record in expected["identity_files"]:
        relative = Path(record["path"])
        if relative.is_absolute() or ".." in relative.parts:
            raise CampaignRunError("dependency identity path escapes its root")
        try:
            path = root_map[record["root_id"]] / relative
        except KeyError as error:
            raise CampaignRunError("dependency identity uses an unknown root") from error
        if not path.is_file():
            raise CampaignRunError(f"dependency identity file is missing: {path}")
        files.append({**record, "sha256": _sha256_file(path)})
    payload = {"roots": roots, "identity_files": files}
    return {**payload, "canonical_sha256": _canonical_sha256(payload)}


def verify_dependency_provenance(
    build: dict[str, Any],
    inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_dependency_provenance,
) -> dict[str, Any]:
    actual = inspector(build)
    expected = build["dependency_provenance"]
    if actual != expected or actual["canonical_sha256"] != build["dependency_set_sha256"]:
        raise CampaignRunError(
            f"dependency provenance mismatch: expected={expected} actual={actual}"
        )
    return actual


def inspect_toolchain_provenance(build: dict[str, Any]) -> dict[str, Any]:
    """Rehash invoked wrappers, resolved compilers, and wrapper support inputs."""

    expected = build["toolchain_provenance"]
    compilers: dict[str, Any] = {}
    for language, record in expected["compilers"].items():
        checked = dict(record)
        for path_key, hash_key in (
            ("invoked_path", "invoked_sha256"),
            ("resolved_path", "resolved_sha256"),
        ):
            path = Path(record[path_key])
            if not path.is_file():
                raise CampaignRunError(f"{language} compiler input is missing: {path}")
            checked[hash_key] = _sha256_file(path)
        for group in ("configuration_files", "support_files"):
            checked[group] = [
                {"absolute_path": item["absolute_path"], "sha256": _sha256_file(Path(item["absolute_path"]))}
                for item in record[group]
            ]
        compilers[language] = checked
    environment = dict(expected["environment"])
    payload = {"environment": environment, "compilers": compilers}
    return {
        **payload,
        "environment_sha256": _canonical_sha256(environment),
        "canonical_sha256": _canonical_sha256(payload),
    }


def verify_toolchain_provenance(
    build: dict[str, Any],
    inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_toolchain_provenance,
) -> dict[str, Any]:
    actual = inspector(build)
    if actual != build["toolchain_provenance"]:
        raise CampaignRunError("toolchain provenance mismatch")
    return actual


def _git_output(repository: Path, arguments: list[str], *, binary: bool = False) -> Any:
    try:
        completed = subprocess.run(
            ["git", *arguments], cwd=repository, check=True,
            capture_output=True, text=not binary,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect git repository: {error}") from error
    return completed.stdout if binary else completed.stdout.strip()


def _verify_host_toolchain_environment(
    *,
    host: dict[str, Any],
    build: dict[str, Any],
    host_inspector: Callable[[], dict[str, Any]],
    dependency_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_dependency_provenance,
    toolchain_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_toolchain_provenance,
    inherited_environment: dict[str, str] | None,
) -> None:
    """Recheck the live host, sanitized environment, and pinned toolchain."""

    verify_live_host(host, host_inspector)
    campaign_environment(
        dict(os.environ) if inherited_environment is None else inherited_environment,
        None,
        build["toolchain_provenance"]["environment"],
    )
    verify_dependency_provenance(build, dependency_inspector)
    verify_toolchain_provenance(build, toolchain_inspector)


def validate_canonical_corpus_contract(
    document: dict[str, Any],
    *,
    sha256: str,
    byte_count: int,
    expected: dict[str, Any] = CANONICAL_CORPUS,
) -> dict[str, Any]:
    try:
        case_ids = [item["case_id"] for item in document["cases"]]
        observed = {
            "sha256": sha256,
            "bytes": byte_count,
            "schema_version": document["schema_version"],
            "profile": document["campaign_profile"],
            "seed": document["seed"],
            "case_count": len(case_ids),
            "ordered_case_ids_sha256": hashlib.sha256(
                json.dumps(case_ids, separators=(",", ":")).encode()
            ).hexdigest(),
        }
    except (KeyError, TypeError) as error:
        raise CampaignRunError(f"canonical corpus is malformed: {error}") from error
    if observed["ordered_case_ids_sha256"] != expected[
        "ordered_case_ids_sha256"
    ]:
        raise CampaignRunError(
            "canonical corpus ordered case IDs disagree with the pinned method"
        )
    expected_observed = {key: expected[key] for key in observed}
    if observed != expected_observed:
        raise CampaignRunError(
            "canonical corpus mismatch: "
            f"expected={expected_observed} actual={observed}"
        )
    return observed


def _tracked_file_matches_head(repository: Path, relative: str, path: Path) -> bool:
    try:
        head = subprocess.run(
            ["git", "show", f"HEAD:{relative}"],
            cwd=repository,
            check=True,
            capture_output=True,
        ).stdout
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(
            f"tracked reference is absent from qsvt-paper HEAD: {relative}"
        ) from error
    return head == path.read_bytes()


def inspect_qsvt_paper_snapshot(
    repository: str | Path,
    *,
    corpus_path: str | Path,
    expected_commit: str = QSVT_PAPER_COMMIT,
    tracked_reference_paths: list[Path] | None = None,
) -> dict[str, Any]:
    root = Path(repository).resolve()
    actual_root = Path(_git_output(root, ["rev-parse", "--show-toplevel"])).resolve()
    if root != actual_root:
        raise CampaignRunError("qsvt-paper path is not the canonical repository root")
    commit = _git_output(root, ["rev-parse", "HEAD"])
    if commit != expected_commit:
        raise CampaignRunError(
            f"qsvt-paper commit mismatch: expected={expected_commit} actual={commit}"
        )
    corpus = Path(corpus_path).resolve()
    try:
        corpus_relative = corpus.relative_to(root).as_posix()
    except ValueError as error:
        raise CampaignRunError("canonical corpus is outside qsvt-paper") from error
    if not corpus.is_file():
        raise CampaignRunError("canonical corpus is missing")
    tracked_check = subprocess.run(
        ["git", "ls-files", "--error-unmatch", corpus_relative],
        cwd=root,
        check=False,
        capture_output=True,
        text=True,
    )
    if tracked_check.returncode == 0:
        raise CampaignRunError("canonical corpus must be the pinned untracked input")
    tracked = tracked_reference_paths or [
        root / QSVT_PAPER_SNAPSHOT_DIRECTORY / "cpp_results.jsonl",
        root / QSVT_PAPER_SNAPSHOT_DIRECTORY / "python_results.jsonl",
    ]
    records = []
    for path in tracked:
        resolved = Path(path).resolve()
        try:
            relative = resolved.relative_to(root).as_posix()
        except ValueError as error:
            raise CampaignRunError("tracked reference is outside qsvt-paper") from error
        if not resolved.is_file() or not _tracked_file_matches_head(root, relative, resolved):
            raise CampaignRunError(f"tracked reference is dirty: {relative}")
        records.append(
            {
                "path": relative,
                "sha256": _sha256_file(resolved),
                "bytes": resolved.stat().st_size,
            }
        )
    status = _git_output(
        root, ["status", "--porcelain=v1", "--untracked-files=all"], binary=True
    ).decode()
    status_records: list[dict[str, Any]] = []
    allowed_untracked = {corpus_relative}
    for line in status.splitlines():
        if not line.startswith("?? ") or line[3:] not in allowed_untracked:
            raise CampaignRunError(f"unexpected qsvt-paper dirty path: {line}")
        relative = line[3:]
        path = root / relative
        if not path.is_file():
            raise CampaignRunError(f"qsvt-paper dirty path is not a file: {relative}")
        status_records.append(
            {
                "status": "untracked",
                "path": relative,
                "sha256": _sha256_file(path),
                "bytes": path.stat().st_size,
            }
        )
    status_records.sort(key=lambda item: item["path"])
    return {
        "repository_root": str(root),
        "git_commit": commit,
        "repository_dirty": bool(status.splitlines()),
        "repository_status": status_records,
        "input_files_dirty": False,
        "access_mode": "read_only",
        "tracked_reference_files": records,
        "untracked_corpus": {
            "path": corpus_relative,
            "sha256": _sha256_file(corpus),
            "bytes": corpus.stat().st_size,
            "git_tracked": False,
        },
    }


def _snapshot_corpus_path(corpus: dict[str, Any]) -> Path:
    """Resolve the recorded corpus identity inside its pinned repository."""

    recorded_path = corpus["path"]
    record_path = Path(recorded_path)
    if record_path.is_absolute():
        raise CampaignRunError("corpus record path must be repository-relative")
    if recorded_path != record_path.as_posix():
        raise CampaignRunError("corpus record path is not canonical")
    recorded_untracked_path = corpus["snapshot"]["untracked_corpus"]["path"]
    if record_path.as_posix() != recorded_untracked_path:
        raise CampaignRunError(
            "corpus record path disagrees with the pinned snapshot input"
        )
    repository = Path(corpus["snapshot"]["repository_root"]).resolve()
    resolved = (repository / record_path).resolve()
    try:
        relative = resolved.relative_to(repository)
    except ValueError as error:
        raise CampaignRunError("canonical corpus is outside qsvt-paper") from error
    if relative.as_posix() != record_path.as_posix():
        raise CampaignRunError("corpus record path is not canonical")
    return resolved


def _inspect_run_snapshot(
    manifest_path: str | Path,
    snapshot_inspector: Callable[..., dict[str, Any]],
) -> tuple[Path, dict[str, Any], Path, dict[str, Any], str]:
    """Verify the declared snapshot before full validation reads its corpus."""

    manifest_file = Path(manifest_path).resolve()
    try:
        manifest_bytes = manifest_file.read_bytes()
        document = json.loads(
            manifest_bytes,
            object_pairs_hook=contract._strict_object,
        )
    except (OSError, json.JSONDecodeError, contract.ValidationError) as error:
        raise CampaignRunError(f"invalid campaign manifest: {error}") from error
    if not isinstance(document, dict) or set(document) != contract._MANIFEST_KEYS:
        raise CampaignRunError("campaign manifest has unexpected top-level keys")
    corpus = document.get("corpus")
    if not isinstance(corpus, dict) or set(corpus) != contract._CORPUS_KEYS:
        raise CampaignRunError("campaign manifest has invalid corpus metadata")
    snapshot_record = corpus.get("snapshot")
    if (
        not isinstance(snapshot_record, dict)
        or set(snapshot_record) != contract._SNAPSHOT_KEYS
    ):
        raise CampaignRunError("campaign manifest has invalid snapshot metadata")
    repository_root = snapshot_record.get("repository_root")
    if not isinstance(repository_root, str):
        raise CampaignRunError("snapshot repository root must be a string")
    try:
        corpus_path = _snapshot_corpus_path(corpus)
    except (KeyError, TypeError) as error:
        raise CampaignRunError("campaign manifest has invalid corpus path") from error
    snapshot = snapshot_inspector(
        repository_root,
        corpus_path=corpus_path,
        expected_commit=QSVT_PAPER_COMMIT,
    )
    if snapshot != snapshot_record:
        raise CampaignRunError("qsvt-paper snapshot disagrees with manifest")
    return (
        manifest_file,
        document,
        corpus_path,
        snapshot,
        hashlib.sha256(manifest_bytes).hexdigest(),
    )


@dataclass(frozen=True)
class BuildLocation:
    stamp_path: Path
    build_directory: Path
    executable: Path
    baseline_install_prefix: Path | None


@dataclass(frozen=True)
class RunContext:
    manifest_path: Path
    manifest: dict[str, Any]
    configuration: dict[str, Any]
    corpus_path: Path
    harness: Path
    build_directory: Path
    baseline_install_prefix: Path | None
    build_stamp: Path
    build_stamp_sha256: str
    compile_contract_index: Path
    compile_contract_index_sha256: str
    output: Path
    environment: dict[str, str]
    qsvt_paper_snapshot: dict[str, Any]


@dataclass(frozen=True)
class BuildContext:
    manifest_path: Path
    manifest: dict[str, Any]
    configuration: dict[str, Any]
    implementation_source: Path
    method_source: Path


def _canonical_sha256(value: Any) -> str:
    encoded = json.dumps(value, sort_keys=True, separators=(",", ":")).encode()
    return hashlib.sha256(encoded).hexdigest()


def build_identity_sha256(
    manifest: dict[str, Any], configuration: dict[str, Any]
) -> str:
    """Bind a compiled harness to one complete manifest configuration."""

    identity = {
        "schema_version": manifest["schema_version"],
        "campaign_id": manifest["campaign_id"],
        "configuration": configuration,
        "source_commits": manifest["source_commits"],
        "method": configuration["provenance"]["method"],
    }
    return _canonical_sha256(identity)


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    try:
        with path.open("rb") as source:
            for block in iter(lambda: source.read(1024 * 1024), b""):
                digest.update(block)
    except OSError as error:
        raise CampaignRunError(f"cannot hash {path}: {error}") from error
    return digest.hexdigest()


def _sha256_tree(path: Path) -> str:
    digest = hashlib.sha256()
    try:
        files = sorted(item for item in path.rglob("*") if item.is_file())
        if not files:
            raise CampaignRunError(f"package directory is empty: {path}")
        for item in files:
            relative = item.relative_to(path).as_posix()
            digest.update(relative.encode())
            digest.update(b"\0")
            digest.update(item.read_bytes())
    except OSError as error:
        raise CampaignRunError(f"cannot hash package directory {path}: {error}") from error
    return digest.hexdigest()


def _sha256_paths(paths: list[Path]) -> str:
    digest = hashlib.sha256()
    for path in sorted(item.resolve() for item in paths):
        if not path.is_file():
            raise CampaignRunError(f"package identity file is missing: {path}")
        digest.update(str(path).encode())
        digest.update(b"\0")
        digest.update(path.read_bytes())
    return digest.hexdigest()


def _atomic_write_text(destination: Path, content: str) -> None:
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary_name: str | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="w",
            encoding="utf-8",
            dir=destination.parent,
            prefix=f".{destination.name}.",
            suffix=".tmp",
            delete=False,
        ) as temporary:
            temporary_name = temporary.name
            temporary.write(content)
            temporary.flush()
            os.fsync(temporary.fileno())
        os.replace(temporary_name, destination)
        directory = os.open(destination.parent, os.O_RDONLY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
    except OSError as error:
        if temporary_name is not None:
            Path(temporary_name).unlink(missing_ok=True)
        raise CampaignRunError(f"cannot publish {destination}: {error}") from error


_SEMANTIC_FLAG_PREFIXES = (
    "-O",
    "-std=",
    "-mmacosx-version-min=",
    "-g",
    "-f",
    "-m",
    "-stdlib=",
    "-nostdinc",
    "-pthread",
    "-pipe",
)
_NON_SEMANTIC_FLAG_PREFIXES = (
    "-fcolor-diagnostics",
    "-fno-color-diagnostics",
    "-fdiagnostics-",
    "-fansi-escape-codes",
)

_BASELINE_PROJECT_INCLUDE_LAYOUT = (
    ("-I", "harness", "."),
    ("-isystem", "install", "include/quest_qsvt"),
    ("-isystem", "install", "include/quest_qsvt/third_party"),
    ("-isystem", "install", "include/quest_qsvt/utilities"),
    ("-isystem", "install", "include/quest_qsvt/qsp_tools"),
    ("-isystem", "install", "include/quest_qsvt/intervals"),
    ("-isystem", "install", "include/quest_qsvt/qsvt_tools"),
    ("-isystem", "install", "include"),
)
_CANDIDATE_PROJECT_INCLUDE_LAYOUT = (
    ("-I", "harness", "."),
    ("-I", "build", "configured_files/include"),
    ("-I", "source", "src/utils/include"),
    ("-I", "source", "src/qsp_tools/solvers/include"),
    ("-I", "source", "src/qsp_tools/utils/include"),
    ("-I", "build", "src/qsp_tools/utils/include"),
    ("-I", "source", "src/intervals/include"),
    ("-I", "source", "src/qsp_tools/conventions/include"),
    ("-I", "source", "src/qsvt_tools/include"),
)


def validate_compile_argv(
    argv: list[str],
    *,
    expected_release_flags: list[str],
    expected_compiler: Path,
    openmp_enabled: bool,
) -> dict[str, Any]:
    """Reject any compile command whose effective semantics drift."""

    if not argv:
        raise CampaignRunError("compile command is empty")
    observed_compiler = Path(argv[0]).resolve()
    expected_compiler = expected_compiler.resolve()
    if observed_compiler != expected_compiler:
        raise CampaignRunError(
            f"compiler mismatch: expected={expected_compiler} actual={observed_compiler}"
        )
    semantic: list[str] = []
    definitions: list[str] = []
    include_search: list[list[str]] = []
    forced_inputs: list[list[str]] = []
    diagnostics: list[str] = []
    dependency_options: list[list[str]] = []
    source: str | None = None
    output: str | None = None
    compile_only = False
    index = 1
    while index < len(argv):
        token = argv[index]
        if token.startswith("@"):
            raise CampaignRunError(
                "compile response files must be expanded and verified before validation"
            )
        if token.startswith(_NON_SEMANTIC_FLAG_PREFIXES):
            index += 1
            continue
        if token in {"-D", "-U"}:
            if index + 1 >= len(argv):
                raise CampaignRunError(f"compile flag {token} has no value")
            value = argv[index + 1]
            definitions.append(value if token == "-D" else f"U:{value}")
            if value == "NDEBUG":
                semantic.extend([token, value])
            index += 2
            continue
        if token.startswith("-D") and len(token) > 2:
            value = token[2:]
            definitions.append(value)
            if value == "NDEBUG":
                semantic.append(token)
            index += 1
            continue
        if token.startswith("-U") and len(token) > 2:
            value = token[2:]
            definitions.append(f"U:{value}")
            if value == "NDEBUG":
                semantic.append(token)
            index += 1
            continue
        include_kind: str | None = None
        include_value: str | None = None
        for prefix in ("-isystem", "-iquote", "-idirafter", "-iframework", "-I", "-F"):
            if token == prefix:
                if index + 1 >= len(argv):
                    raise CampaignRunError(f"compile flag {token} has no value")
                include_kind = prefix
                include_value = argv[index + 1]
                index += 2
                break
            if token.startswith(prefix) and len(token) > len(prefix):
                include_kind = prefix
                include_value = token[len(prefix) :]
                index += 1
                break
        if include_kind is not None:
            include_search.append([include_kind, include_value or ""])
            continue
        if token in {"-include", "-include-pch", "-imacros"}:
            if index + 1 >= len(argv):
                raise CampaignRunError(f"compile flag {token} has no value")
            forced_inputs.append([token, argv[index + 1]])
            index += 2
            continue
        if token in {
            "-arch",
            "-target",
            "--target",
            "-isysroot",
            "--sysroot",
            "-resource-dir",
            "-B",
            "-mllvm",
            "-Xclang",
            "-Xpreprocessor",
            "-x",
        }:
            if index + 1 >= len(argv):
                raise CampaignRunError(f"compile flag {token} has no value")
            semantic.extend([token, argv[index + 1]])
            index += 2
            continue
        if token in {"-MD", "-MMD", "-MP"}:
            dependency_options.append([token])
            index += 1
            continue
        if token in {"-MF", "-MT", "-MQ"}:
            if index + 1 >= len(argv):
                raise CampaignRunError(f"compile flag {token} has no value")
            dependency_options.append([token, argv[index + 1]])
            index += 2
            continue
        if token == "-c":
            if compile_only:
                raise CampaignRunError("compile command contains duplicate -c")
            compile_only = True
            index += 1
            continue
        if token == "-o":
            if output is not None or index + 1 >= len(argv):
                raise CampaignRunError("compile command has invalid -o")
            output = argv[index + 1]
            index += 2
            continue
        if token.startswith("-W"):
            diagnostics.append(token)
            index += 1
            continue
        if token == "-DNDEBUG" or token == "-UNDEBUG" or token.startswith(
            _SEMANTIC_FLAG_PREFIXES
        ):
            semantic.append(token)
            index += 1
            continue
        if token.startswith("-"):
            raise CampaignRunError(f"unclassified compile option: {token}")
        if source is not None:
            raise CampaignRunError(f"unexpected positional compile argument: {token}")
        source = token
        index += 1
    if not compile_only or source is None or output is None:
        raise CampaignRunError("compile command must contain one input, -c, and -o")
    openmp_indexes = {
        index
        for index, item in enumerate(semantic)
        if item.startswith("-fopenmp")
    }
    openmp_indexes.update(
        index - 1
        for index in tuple(openmp_indexes)
        if index > 0 and semantic[index - 1] == "-Xpreprocessor"
    )
    openmp_flags = [
        item for index, item in enumerate(semantic) if index in openmp_indexes
    ]
    release = [item for index, item in enumerate(semantic) if index not in openmp_indexes]
    if release != expected_release_flags:
        raise CampaignRunError(
            f"effective Release flags disagree: expected={expected_release_flags} "
            f"actual={release}"
        )
    if openmp_enabled:
        if openmp_flags not in (
            ["-fopenmp"],
            ["-fopenmp=libomp"],
            ["-fopenmp=libgomp"],
            ["-Xpreprocessor", "-fopenmp"],
        ):
            raise CampaignRunError("OpenMP build requires one supported compile-flag group")
    elif openmp_flags:
        raise CampaignRunError("OpenMP-off build contains an OpenMP compile flag")
    return {
        "argv_sha256": _canonical_sha256(argv),
        "contract_version": "0.2.0",
        "semantic_flags": semantic,
        "effective_release_flags": release,
        "openmp_flags": openmp_flags,
        "definitions": definitions,
        "include_search": include_search,
        "forced_inputs": forced_inputs,
        "diagnostics": diagnostics,
        "dependency_options": dependency_options,
        "operation": {"input": source, "output": output},
    }


def compare_compile_contracts(
    stamps: dict[str, dict[str, Any]], *, expected_configuration_ids: list[str]
) -> str:
    """Require one identical normalized compile and link contract for every route."""

    if set(stamps) != set(expected_configuration_ids) or len(stamps) != len(
        expected_configuration_ids
    ):
        raise CampaignRunError("compile-contract configuration set is incomplete")
    reference_id = expected_configuration_ids[0]
    reference = stamps[reference_id]
    if reference.get("configuration_id") != reference_id:
        raise CampaignRunError("compile-contract stamp configuration mismatch")
    try:
        compile_contract = reference["compile"]["normalized_contract"]
        link_contract = reference["link"]["normalized_contract"]
    except (KeyError, TypeError) as error:
        raise CampaignRunError("compile-contract stamp is incomplete") from error
    expected_openmp = {
        configuration_id: available
        for configuration_id, available, _ in contract.CONFIGURATIONS
    }
    enabled_runtime: dict[str, Any] | None = None
    for configuration_id in expected_configuration_ids[1:]:
        stamp = stamps[configuration_id]
        if stamp.get("configuration_id") != configuration_id:
            raise CampaignRunError("compile-contract stamp configuration mismatch")
        if stamp.get("compile", {}).get("normalized_contract") != compile_contract:
            raise CampaignRunError(
                f"compile contract differs for {configuration_id}"
            )
        if stamp.get("link", {}).get("normalized_contract") != link_contract:
            raise CampaignRunError(f"link contract differs for {configuration_id}")
    for configuration_id in expected_configuration_ids:
        runtime = stamps[configuration_id].get("link", {}).get("openmp_runtime")
        if not expected_openmp[configuration_id]:
            if runtime is not None:
                raise CampaignRunError(
                    f"OpenMP runtime is present for disabled {configuration_id}"
                )
            continue
        if not isinstance(runtime, dict):
            raise CampaignRunError(
                f"OpenMP runtime is missing for enabled {configuration_id}"
            )
        if enabled_runtime is None:
            enabled_runtime = runtime
        elif runtime != enabled_runtime:
            raise CampaignRunError(
                f"OpenMP runtime differs for enabled {configuration_id}"
            )
    return _canonical_sha256(
        {
            "compile": compile_contract,
            "link": link_contract,
            "openmp_runtime": enabled_runtime,
        }
    )


def _attest_indexed_builds(
    manifest_path: Path,
    manifest: dict[str, Any],
    build_locations: dict[str, BuildLocation],
    build_stamp_verifier: Callable[..., dict[str, Any]] | None,
) -> dict[str, dict[str, Any]]:
    """Recompute every live input bound by each indexed build stamp."""

    verifier = build_stamp_verifier or verify_build_stamp
    configurations = {item["id"]: item for item in manifest["configurations"]}
    expected_ids = [item[0] for item in contract.CONFIGURATIONS]
    if set(build_locations) != set(expected_ids):
        raise CampaignRunError("compile-contract configuration set is incomplete")
    manifest_sha = _sha256_file(manifest_path)
    stamps: dict[str, dict[str, Any]] = {}
    for configuration_id in expected_ids:
        configuration = configurations[configuration_id]
        location = build_locations[configuration_id]
        provenance = configuration["provenance"]
        stamp = verifier(
            location.stamp_path,
            configuration_id=configuration_id,
            executable=location.executable,
            compiler=Path(provenance["compiler"]["cxx_executable"]),
            c_compiler=Path(provenance["compiler"]["c_executable"]),
            expected_compiler_identity={
                key: provenance["compiler"][key]
                for key in ("id", "version", "target")
            },
            compiler_identity_inspector=_compiler_identity,
            compiler_configuration_discoverer=_compiler_configuration_files,
            build_directory=location.build_directory,
            baseline_install_prefix=location.baseline_install_prefix,
            build_provenance=provenance["build"],
            manifest_sha256=manifest_sha,
            build_identity_sha256=build_identity_sha256(manifest, configuration),
            expected_release_flags=provenance["build"]["release_flags"],
            openmp_enabled=provenance["build"]["openmp_enabled"],
            expected_openmp_runtime=provenance["runtime"]["openmp_runtime"],
            expected_baseline_overlay=(
                provenance["method"]["baseline_build_overlay"]
                if configuration_id == "baseline"
                else None
            ),
        )
        if stamp.get("configuration_id") != configuration_id:
            raise CampaignRunError("build stamp configuration mismatch")
        if stamp.get("manifest_sha256") != manifest_sha:
            raise CampaignRunError("build stamp manifest mismatch")
        if stamp.get("build_identity_sha256") != build_identity_sha256(
            manifest, configuration
        ):
            raise CampaignRunError("build stamp identity mismatch")
        stamps[configuration_id] = stamp
    return stamps


def _build_location_record(location: BuildLocation) -> dict[str, Any]:
    return {
        "stamp": {
            "absolute_path": str(location.stamp_path.resolve()),
            "sha256": _sha256_file(location.stamp_path.resolve()),
        },
        "build_directory": str(location.build_directory.resolve()),
        "executable": str(location.executable.resolve()),
        "baseline_install_prefix": (
            None
            if location.baseline_install_prefix is None
            else str(location.baseline_install_prefix.resolve())
        ),
    }


def _build_location_from_record(record: dict[str, Any]) -> BuildLocation:
    if set(record) != {
        "stamp",
        "build_directory",
        "executable",
        "baseline_install_prefix",
    }:
        raise CampaignRunError("compile-contract build location is malformed")
    stamp = record["stamp"]
    if not isinstance(stamp, dict) or set(stamp) != {"absolute_path", "sha256"}:
        raise CampaignRunError("compile-contract stamp record is malformed")
    stamp_path = Path(stamp["absolute_path"]).resolve()
    if stamp != {
        "absolute_path": str(stamp_path),
        "sha256": _sha256_file(stamp_path),
    }:
        raise CampaignRunError("indexed build stamp changed")
    install = record["baseline_install_prefix"]
    return BuildLocation(
        stamp_path=stamp_path,
        build_directory=Path(record["build_directory"]).resolve(),
        executable=Path(record["executable"]).resolve(),
        baseline_install_prefix=(None if install is None else Path(install).resolve()),
    )


def publish_compile_contract_index(
    *,
    manifest_path: str | Path,
    build_locations: dict[str, BuildLocation],
    destination: str | Path,
    build_stamp_verifier: Callable[..., dict[str, Any]] | None = None,
    host_inspector: Callable[[], dict[str, Any]] = inspect_live_host,
    dependency_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_dependency_provenance,
    toolchain_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_toolchain_provenance,
    inherited_environment: dict[str, str] | None = None,
) -> dict[str, Any]:
    """Publish the all-route compile/link parity preflight as one immutable index."""

    manifest_file, manifest = _load_validated_manifest(manifest_path)
    baseline_provenance = manifest["configurations"][0]["provenance"]
    _verify_host_toolchain_environment(
        host=baseline_provenance["host"],
        build=baseline_provenance["build"],
        host_inspector=host_inspector,
        dependency_inspector=dependency_inspector,
        toolchain_inspector=toolchain_inspector,
        inherited_environment=inherited_environment,
    )
    configuration_ids = [item[0] for item in contract.CONFIGURATIONS]
    manifest_sha = _sha256_file(manifest_file)
    stamps = _attest_indexed_builds(
        manifest_file, manifest, build_locations, build_stamp_verifier
    )
    common_sha = compare_compile_contracts(
        stamps, expected_configuration_ids=configuration_ids
    )
    _verify_host_toolchain_environment(
        host=baseline_provenance["host"],
        build=baseline_provenance["build"],
        host_inspector=host_inspector,
        dependency_inspector=dependency_inspector,
        toolchain_inspector=toolchain_inspector,
        inherited_environment=inherited_environment,
    )
    final_stamps = _attest_indexed_builds(
        manifest_file, manifest, build_locations, build_stamp_verifier
    )
    if compare_compile_contracts(
        final_stamps, expected_configuration_ids=configuration_ids
    ) != common_sha:
        raise CampaignRunError("normalized compile contract changed during preflight")
    result = {
        "schema_version": "0.1.0",
        "manifest_sha256": manifest_sha,
        "normalized_contract_sha256": common_sha,
        "build_stamps": {
            configuration_id: _build_location_record(
                build_locations[configuration_id]
            )
            for configuration_id in configuration_ids
        },
    }
    _atomic_write_text(
        Path(destination).resolve(),
        json.dumps(result, indent=2, sort_keys=True) + "\n",
    )
    return result


def verify_compile_contract_index(
    *,
    index_path: str | Path,
    manifest_path: str | Path,
    configuration_id: str,
    build_location: BuildLocation,
    build_stamp_verifier: Callable[..., dict[str, Any]] | None = None,
) -> dict[str, Any]:
    """Recheck every indexed stamp and the current configuration binding."""

    index = _load_object(Path(index_path).resolve(), "compile-contract index")
    if set(index) != {
        "schema_version",
        "manifest_sha256",
        "normalized_contract_sha256",
        "build_stamps",
    } or index.get("schema_version") != "0.1.0":
        raise CampaignRunError("compile-contract index shape is invalid")
    manifest_file = Path(manifest_path).resolve()
    if index["manifest_sha256"] != _sha256_file(manifest_file):
        raise CampaignRunError("compile-contract manifest changed")
    records = index["build_stamps"]
    expected_ids = [item[0] for item in contract.CONFIGURATIONS]
    if set(records) != set(expected_ids):
        raise CampaignRunError("compile-contract configuration set is incomplete")
    build_locations = {
        config_id: _build_location_from_record(records[config_id])
        for config_id in expected_ids
    }
    if configuration_id not in records or build_locations[configuration_id] != BuildLocation(
        stamp_path=build_location.stamp_path.resolve(),
        build_directory=build_location.build_directory.resolve(),
        executable=build_location.executable.resolve(),
        baseline_install_prefix=(
            None
            if build_location.baseline_install_prefix is None
            else build_location.baseline_install_prefix.resolve()
        ),
    ):
        raise CampaignRunError("current build stamp is absent from compile-contract index")
    manifest = _load_object(manifest_file, "campaign manifest")
    stamps = _attest_indexed_builds(
        manifest_file, manifest, build_locations, build_stamp_verifier
    )
    observed = compare_compile_contracts(
        stamps, expected_configuration_ids=expected_ids
    )
    if observed != index["normalized_contract_sha256"]:
        raise CampaignRunError("normalized compile contract changed")
    return index


def _path_role(value: str, roots: dict[str, Path]) -> tuple[str, str]:
    candidate = Path(value)
    if not candidate.is_absolute():
        candidate = roots["build"] / candidate
    candidate = candidate.resolve()
    ordered_roles = ["harness", "build", "install", "source"] + (
        ["dependencies"] if "dependencies" in roots else []
    ) + sorted(
        role for role in roots if role.startswith("dependency_")
    )
    for role in ordered_roles:
        root = roots[role].resolve()
        try:
            relative = candidate.relative_to(root)
        except ValueError:
            continue
        return role, relative.as_posix()
    return "external", str(candidate)


def _render_role_path(value: str, roots: dict[str, Path]) -> str:
    role, relative = _path_role(value, roots)
    label = {
        "harness": "<HARNESS>",
        "dependencies": "<DEPENDENCIES>",
        "build": "<BUILD>",
        "install": "<INSTALL>",
        "source": "<SOURCE>",
    }.get(role)
    if role.startswith("dependency_"):
        label = f"<{role.upper()}>"
    if label is None:
        return relative
    return label if relative in ("", ".") else f"{label}/{relative}"


def _dependency_roots(build: dict[str, Any]) -> dict[str, Path]:
    """Return every ordered dependency prefix under its stable placeholder id."""

    records = build["dependency_provenance"]["roots"]
    roots = {record["id"]: Path(record["absolute_path"]) for record in records}
    if list(roots) != [record["id"] for record in records]:
        raise CampaignRunError("dependency root identifiers are not unique")
    return roots


_AUTODIFF_PROXY_DIRECTORY = "nlft_bench_external_autodiff_include"


def _external_autodiff_proxy_identity(
    path: str | Path, roots: dict[str, Path]
) -> str | None:
    """Validate the one-entry proxy and return its external dependency role."""

    proxy = Path(path)
    if not proxy.is_absolute():
        proxy = roots["build"] / proxy
    proxy = proxy.parent.resolve() / proxy.name
    if proxy.name != _AUTODIFF_PROXY_DIRECTORY:
        return None
    if proxy.is_symlink() or not proxy.is_dir():
        raise CampaignRunError("compile autodiff compatibility proxy is missing")
    try:
        proxy.relative_to(roots["build"].resolve())
    except ValueError as error:
        raise CampaignRunError(
            "compile autodiff compatibility proxy is outside the build tree"
        ) from error
    entries = list(proxy.iterdir())
    if len(entries) != 1 or entries[0].name != "autodiff" or not entries[0].is_symlink():
        raise CampaignRunError("compile autodiff compatibility proxy inventory is invalid")
    external_autodiff = entries[0].resolve()
    if not (external_autodiff / "forward/dual.hpp").is_file():
        raise CampaignRunError("compile autodiff compatibility target is invalid")
    role, _ = _path_role(str(external_autodiff), roots)
    if role != "dependencies" and not role.startswith("dependency_"):
        raise CampaignRunError("compile autodiff compatibility target is unattested")
    return _render_role_path(str(external_autodiff), roots)


def normalize_compile_contract(
    record: dict[str, Any],
    *,
    configuration_id: str,
    expected_build_identity: str,
    roots: dict[str, Path],
) -> dict[str, Any]:
    """Normalize only the declared API/build/path/OpenMP command differences."""

    required_roots = {"harness", "source", "build", "install"}
    dependency_roles = {
        key for key in roots if key.startswith("dependency_") or key == "dependencies"
    }
    if not dependency_roles or set(roots) != required_roots | dependency_roles:
        raise CampaignRunError("compile normalization roots are incomplete")
    identity_prefix = "QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256="
    identity_values = [
        item[len(identity_prefix) :]
        for item in record["definitions"]
        if item.startswith(identity_prefix)
    ]
    normalized_identity = [item.strip('\\""') for item in identity_values]
    if normalized_identity != [expected_build_identity]:
        raise CampaignRunError("compile build-identity definition mismatch")
    api_definition = "QUEST_QSVT_BENCH_API_0_3=1"
    has_api_definition = api_definition in record["definitions"]
    if has_api_definition != (configuration_id == "baseline"):
        raise CampaignRunError("compile API-generation definition mismatch")
    autodiff_override_definition = (
        "QUEST_QSVT_BENCH_EXTERNAL_AUTODIFF_OVERRIDE=1"
    )
    has_autodiff_override = autodiff_override_definition in record["definitions"]
    if not has_autodiff_override:
        raise CampaignRunError("compile autodiff compatibility override mismatch")
    definitions = [
        item
        for item in record["definitions"]
        if not item.startswith(identity_prefix)
        and item not in {api_definition, autodiff_override_definition}
    ]
    if "H5_BUILT_AS_STATIC_LIB" in definitions:
        raise CampaignRunError(
            "HDF5 compile definition polluted the benchmark harness contract"
        )
    include_search: list[list[str]] = []
    project_include_layout: list[tuple[str, str, str]] = []
    project_placeholder_emitted = False
    autodiff_override_paths: list[str] = []
    for kind, value in record["include_search"]:
        override_identity = (
            _external_autodiff_proxy_identity(value, roots)
            if kind == "-I"
            else None
        )
        if override_identity is not None:
            autodiff_override_paths.append(override_identity)
            include_search.append(["-I_AUTODIFF_PROXY", override_identity])
            continue
        role, relative = _path_role(value, roots)
        if role in {"harness", "source", "build", "install"}:
            project_include_layout.append((kind, role, relative))
            if not project_placeholder_emitted:
                include_search.append(["-I", "<QUEST_QSVT_HEADERS>"])
                project_placeholder_emitted = True
            continue
        if role not in dependency_roles:
            raise CampaignRunError(
                f"compile include is outside declared project/dependency roots: {value}"
            )
        include_search.append([kind, _render_role_path(value, roots)])
    if len(autodiff_override_paths) != 1:
        raise CampaignRunError("compile autodiff compatibility include mismatch")
    expected_layout = (
        _BASELINE_PROJECT_INCLUDE_LAYOUT
        if configuration_id == "baseline"
        else _CANDIDATE_PROJECT_INCLUDE_LAYOUT
    )
    if tuple(project_include_layout) != expected_layout:
        raise CampaignRunError(
            "project include layout disagrees with the API generation: "
            f"expected={expected_layout} actual={tuple(project_include_layout)}"
        )
    forced_inputs = [
        [kind, _render_role_path(value, roots)]
        for kind, value in record["forced_inputs"]
    ]
    input_role = _render_role_path(record["operation"]["input"], roots)
    output_role, _ = _path_role(record["operation"]["output"], roots)
    if not input_role.startswith("<HARNESS>/") or output_role != "build":
        raise CampaignRunError("compile input/output escapes declared roots")
    dependency_options = []
    for option in record["dependency_options"]:
        normalized = list(option)
        if len(normalized) == 2 and normalized[0] == "-MF":
            role, _ = _path_role(normalized[1], roots)
            if role != "build":
                raise CampaignRunError("compile dependency output escapes build root")
            normalized[1] = "<DEPENDENCY_FILE>"
        dependency_options.append(normalized)
    return {
        "contract_version": record["contract_version"],
        "semantic_flags": record["effective_release_flags"],
        "definitions": definitions,
        "include_search": include_search,
        "forced_inputs": forced_inputs,
        "diagnostics": record["diagnostics"],
        "dependency_options": dependency_options,
        "operation": {"input": input_role, "output": "<OBJECT>"},
    }


def normalize_link_contract(
    argv: list[str],
    *,
    expected_compiler: Path,
    roots: dict[str, Path],
    expected_object: Path,
    openmp_runtime: Path | None = None,
) -> dict[str, Any]:
    """Classify every harness link-driver argument and normalize declared roots."""

    if not argv or Path(argv[0]).resolve() != expected_compiler.resolve():
        raise CampaignRunError("link compiler disagrees with compile contract")
    runtime_family: str | None = None
    if openmp_runtime is not None:
        match = re.fullmatch(
            r"(libomp|libgomp)(?:\.so(?:\.\d+(?:\.\d+)*)?|(?:\.\d+)*\.dylib)",
            openmp_runtime.name,
        )
        if match is None:
            raise CampaignRunError("OpenMP link runtime has an unsupported name")
        runtime_family = match.group(1)

    def is_runtime_directory(value: str) -> bool:
        if openmp_runtime is None:
            return False
        candidate = Path(value)
        return (
            candidate.is_absolute()
            and candidate.resolve() == openmp_runtime.resolve().parent
        )

    saw_openmp_identity = False
    semantic_flags: list[str] = []
    object_inputs: list[Path] = []
    libraries: list[str] = []
    output: str | None = None
    index = 1
    while index < len(argv):
        token = argv[index]
        if token in {"-fopenmp", "-fopenmp=libomp", "-fopenmp=libgomp"}:
            if runtime_family is None:
                raise CampaignRunError("OpenMP link flag is present without a runtime")
            explicit_family = (
                token.removeprefix("-fopenmp=") if "=" in token else None
            )
            if explicit_family is not None and explicit_family != runtime_family:
                raise CampaignRunError("OpenMP link flag disagrees with the runtime")
            saw_openmp_identity = True
            index += 1
            continue
        if token == "-pthread" and runtime_family is not None:
            index += 1
            continue
        if token == "-L":
            if index + 1 >= len(argv):
                raise CampaignRunError("link option -L has no value")
            directory = argv[index + 1]
            if is_runtime_directory(directory):
                index += 2
                continue
            semantic_flags.extend(["-L", _render_role_path(directory, roots)])
            index += 2
            continue
        if token.startswith("-L") and len(token) > 2:
            directory = token[2:]
            if is_runtime_directory(directory):
                index += 1
                continue
            semantic_flags.append(f"-L{_render_role_path(directory, roots)}")
            index += 1
            continue
        if token.startswith("-Wl,-rpath,"):
            directory = token.removeprefix("-Wl,-rpath,")
            if is_runtime_directory(directory):
                index += 1
                continue
        if (
            token == "-Xlinker"
            and index + 3 < len(argv)
            and argv[index + 1] == "-rpath"
            and argv[index + 2] == "-Xlinker"
            and is_runtime_directory(argv[index + 3])
        ):
            index += 4
            continue
        if token in {"-lomp", "-lgomp"}:
            expected_library = f"-l{runtime_family.removeprefix('lib')}" if runtime_family else None
            if token != expected_library:
                raise CampaignRunError("OpenMP link library disagrees with the runtime")
            saw_openmp_identity = True
            index += 1
            continue
        if token == "-o":
            if output is not None or index + 1 >= len(argv):
                raise CampaignRunError("link command has invalid -o")
            role, _ = _path_role(argv[index + 1], roots)
            if role != "build":
                raise CampaignRunError("link output escapes build root")
            output = "<EXECUTABLE>"
            index += 2
            continue
        if token in {
            "-arch",
            "-target",
            "--target",
            "-isysroot",
            "--sysroot",
            "-syslibroot",
            "-Xlinker",
        }:
            if index + 1 >= len(argv):
                raise CampaignRunError(f"link option {token} has no value")
            semantic_flags.extend([token, argv[index + 1]])
            index += 2
            continue
        if token in {"-framework", "-weak_framework"}:
            if index + 1 >= len(argv):
                raise CampaignRunError(f"link option {token} has no value")
            libraries.extend([token, argv[index + 1]])
            index += 2
            continue
        if token in {"-DNDEBUG", "-UNDEBUG"}:
            semantic_flags.append(token)
            index += 1
            continue
        if token in {"-D", "-U"}:
            if index + 1 >= len(argv) or argv[index + 1] != "NDEBUG":
                raise CampaignRunError(f"unclassified link definition: {token}")
            semantic_flags.extend([token, "NDEBUG"])
            index += 2
            continue
        if token.startswith(("-Wl,", "-O", "-g", "-f", "-m", "-stdlib=", "-pthread")):
            semantic_flags.append(token)
            index += 1
            continue
        if token.startswith("-F") and len(token) > 2:
            semantic_flags.append(f"{token[:2]}{_render_role_path(token[2:], roots)}")
            index += 1
            continue
        if token.startswith("-l") and len(token) > 2:
            libraries.append(token)
            index += 1
            continue
        if token.startswith("-") or token.startswith("@"):
            raise CampaignRunError(f"unclassified link option: {token}")
        role, relative = _path_role(token, roots)
        if (
            openmp_runtime is not None
            and Path(token).resolve() == openmp_runtime.resolve()
        ):
            saw_openmp_identity = True
            index += 1
            continue
        suffix = Path(token).suffix
        if suffix == ".o":
            if role != "build":
                raise CampaignRunError("link object escapes build root")
            candidate = Path(token)
            object_inputs.append(
                candidate.resolve()
                if candidate.is_absolute()
                else (roots["build"] / candidate).resolve()
            )
        elif suffix in {".a", ".dylib", ".so", ".tbd"}:
            if Path(token).name == "libqsp_tools.a":
                raise CampaignRunError(
                    "aggregate qsp_tools archive polluted the benchmark link contract"
                )
            if role in {"source", "build", "install"}:
                libraries.append(f"<QUEST_QSVT_LIBRARY>/{Path(relative).name}")
            elif role == "dependencies":
                libraries.append(f"<DEPENDENCY_LIBRARY>/{relative}")
            elif role.startswith("dependency_"):
                libraries.append(f"<{role.upper()}_LIBRARY>/{relative}")
            else:
                libraries.append(relative)
        else:
            raise CampaignRunError(f"unclassified link input: {token}")
        index += 1
    harness_object = expected_object
    if not harness_object.is_absolute():
        harness_object = roots["build"] / harness_object
    if object_inputs != [harness_object.resolve()]:
        raise CampaignRunError(
            "link command must contain exactly the validated harness object"
        )
    if output is None:
        raise CampaignRunError("link command must contain an output")
    if runtime_family is not None and not saw_openmp_identity:
        raise CampaignRunError("OpenMP link command does not name its runtime")
    return {
        "contract_version": "0.1.0",
        "driver": "c++",
        "semantic_flags": semantic_flags,
        "objects": ["<HARNESS_OBJECT>"],
        "libraries": libraries,
        "output": output,
    }


def inspect_harness_link_argv(
    build_directory: Path, executable: Path
) -> list[str]:
    """Read the one final harness link command from Ninja's target graph."""

    build_root = build_directory.resolve()
    binary = executable.resolve()
    try:
        completed = subprocess.run(
            [
                "ninja",
                "-C",
                str(build_root),
                "-t",
                "commands",
                executable.name,
            ],
            check=True,
            capture_output=True,
            text=True,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect harness link command: {error}") from error
    matches: list[list[str]] = []
    for line in completed.stdout.splitlines():
        for segment in line.split(" && "):
            stripped = segment.strip()
            if not stripped or stripped == ":":
                continue
            try:
                argv = shlex.split(stripped)
            except ValueError as error:
                raise CampaignRunError(f"invalid harness link command: {error}") from error
            for index, token in enumerate(argv[:-1]):
                if token != "-o":
                    continue
                output = Path(argv[index + 1])
                resolved = (
                    output.resolve()
                    if output.is_absolute()
                    else (build_root / output).resolve()
                )
                if resolved == binary:
                    matches.append(argv)
    if len(matches) != 1:
        raise CampaignRunError(
            f"expected exactly one harness link command, found {len(matches)}"
        )
    return matches[0]


def _run_build_description(executable: Path) -> dict[str, Any]:
    try:
        completed = subprocess.run(
            [str(executable), "--describe-build"],
            check=True,
            capture_output=True,
            text=True,
        )
        value = json.loads(completed.stdout)
    except (OSError, subprocess.CalledProcessError, json.JSONDecodeError) as error:
        raise CampaignRunError(f"cannot describe build {executable}: {error}") from error
    if not isinstance(value, dict):
        raise CampaignRunError("described build must be a JSON object")
    return value


def inspect_openmp_linkage(
    executable: Path, *, platform_name: str | None = None
) -> Path | None:
    """Discover exactly one resolved OpenMP runtime dependency."""

    selected_platform = sys.platform if platform_name is None else platform_name
    command = (
        ["otool", "-L", str(executable)]
        if selected_platform == "darwin"
        else ["ldd", str(executable)]
        if selected_platform.startswith("linux")
        else None
    )
    if command is None:
        raise CampaignRunError(
            f"OpenMP linkage inspection is unsupported on {selected_platform}"
        )
    try:
        completed = subprocess.run(
            command,
            check=True,
            capture_output=True,
            text=True,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect OpenMP linkage: {error}") from error
    matches: list[str] = []
    unresolved = False
    lines = (
        completed.stdout.splitlines()[1:]
        if selected_platform == "darwin"
        else completed.stdout.splitlines()
    )
    for line in lines:
        stripped = line.strip()
        if not stripped:
            continue
        if selected_platform == "darwin":
            candidate = stripped.split(" ", maxsplit=1)[0]
            if "libomp" in Path(candidate).name:
                matches.append(candidate)
            continue
        soname, separator, resolution = stripped.partition("=>")
        soname = soname.strip()
        if not re.fullmatch(r"lib(?:gomp|omp)\.so(?:\.\d+)*", soname):
            continue
        if not separator or resolution.strip().startswith("not found"):
            unresolved = True
            continue
        candidate = resolution.strip().split(maxsplit=1)[0]
        if not Path(candidate).is_absolute():
            unresolved = True
            continue
        matches.append(candidate)
    if unresolved:
        raise CampaignRunError("OpenMP linkage is unresolved")
    if not matches:
        return None
    if len(matches) != 1 or matches[0].startswith("@"):
        raise CampaignRunError("OpenMP linkage is ambiguous or unresolved")
    return Path(matches[0]).resolve()


def inspect_linked_library_inputs(
    executable: Path, *, platform_name: str | None = None
) -> list[Path]:
    """Return every existing non-virtual dynamic library loaded by the harness."""

    selected_platform = sys.platform if platform_name is None else platform_name
    command = (
        ["otool", "-L", str(executable)]
        if selected_platform == "darwin"
        else ["ldd", str(executable)]
        if selected_platform.startswith("linux")
        else None
    )
    if command is None:
        raise CampaignRunError(
            f"dynamic linkage inspection is unsupported on {selected_platform}"
        )
    try:
        output = subprocess.run(
            command, check=True, capture_output=True, text=True
        ).stdout
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect dynamic linkage: {error}") from error
    libraries: set[Path] = set()
    lines = output.splitlines()[1:] if selected_platform == "darwin" else output.splitlines()
    for line in lines:
        stripped = line.strip()
        if not stripped:
            continue
        if selected_platform == "darwin":
            value = stripped.split(" ", maxsplit=1)[0]
            if value.startswith("@"):
                raise CampaignRunError(f"dynamic linkage is unresolved: {value}")
        else:
            soname, separator, resolution = stripped.partition("=>")
            if separator:
                value = resolution.strip().split(maxsplit=1)[0]
                if value == "not":
                    raise CampaignRunError(f"dynamic linkage is unresolved: {soname.strip()}")
            else:
                value = stripped.split(maxsplit=1)[0]
        path = Path(value)
        if path.is_absolute() and path.is_file():
            libraries.add(path.resolve())
    return sorted(libraries)


def _file_records(paths: list[Path], label: str) -> list[dict[str, str]]:
    records = []
    for path in paths:
        resolved = path.resolve()
        if not resolved.is_file():
            raise CampaignRunError(f"{label} file is missing: {resolved}")
        records.append({"absolute_path": str(resolved), "sha256": _sha256_file(resolved)})
    return records


def expected_build_description(
    *, configuration_id: str, build_identity: str, openmp_enabled: bool
) -> dict[str, Any]:
    return {
        "schema_version": "0.1.0",
        "build_identity_sha256": build_identity,
        "api_generation": "0.3" if configuration_id == "baseline" else "0.4",
        "project_version": "0.3.0" if configuration_id == "baseline" else "0.4.0",
        "openmp_compiled": openmp_enabled,
        "uses_openmp": openmp_enabled,
        "cutoffs": (
            None
            if configuration_id == "baseline"
            else {
                "nlft_coefficients": 2048,
                "weiss_pointwise": 16384,
                "weiss_residual_pairs": 65536,
            }
        ),
    }


def publish_build_stamp(
    *,
    destination: str | Path,
    configuration_id: str,
    manifest_sha256: str,
    build_identity_sha256: str,
    implementation_commit: str,
    method_commit: str,
    harness_source_sha256: str,
    executable: str | Path,
    build_directory: str | Path,
    baseline_install_prefix: str | Path | None,
    expected_release_flags: list[str],
    openmp_enabled: bool,
    compiler: str | Path,
    c_compiler: str | Path,
    expected_compiler_identity: dict[str, str],
    compiler_identity_inspector: Callable[[Path], dict[str, str]] = (
        lambda compiler: _compiler_identity(compiler)
    ),
    compiler_configuration_discoverer: Callable[[Path], list[Path]] = (
        lambda compiler: _compiler_configuration_files(compiler)
    ),
    build_provenance: dict[str, Any],
    expected_openmp_runtime: dict[str, str] | None,
    dependency_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_dependency_provenance,
    toolchain_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_toolchain_provenance,
    linkage_inspector: Callable[[Path], Path | None] = inspect_openmp_linkage,
    linked_library_inspector: Callable[[Path], list[Path]] = inspect_linked_library_inputs,
    link_command_inspector: Callable[[Path, Path], list[str]] = (
        lambda build, executable: inspect_harness_link_argv(build, executable)
    ),
    dependency_input_inspector: Callable[[Path, Path], list[Path]] | None = None,
    description_runner: Callable[[Path], dict[str, Any]] = _run_build_description,
    baseline_pristine_source: str | Path | None = None,
    baseline_materialized_source: str | Path | None = None,
    baseline_overlay: dict[str, Any] | None = None,
) -> dict[str, Any]:
    """Publish an external, non-self-referential identity stamp."""

    binary = Path(executable).resolve()
    compiler_path = Path(compiler).resolve()
    c_compiler_path = Path(c_compiler).resolve()
    build_root = Path(build_directory).resolve()
    install_root = (
        Path(baseline_install_prefix).resolve()
        if baseline_install_prefix is not None
        else build_root.parent / f"{build_root.name}-install"
    )
    source_build = build_root.parent / f"{build_root.name}-source"
    package_path = install_root if configuration_id == "baseline" else build_root
    if not binary.is_file():
        raise CampaignRunError(f"executable is missing: {binary}")
    if build_identity_sha256 == "0" * 64:
        raise CampaignRunError("zero build identity is forbidden for campaign evidence")
    compile_argv, response_files = _harness_compile_argv(build_root)
    compile_record = validate_compile_argv(
        compile_argv,
        expected_release_flags=expected_release_flags,
        expected_compiler=compiler_path,
        openmp_enabled=openmp_enabled,
    )
    compile_record["response_files"] = response_files
    harness_root = Path(compile_record["operation"]["input"]).resolve().parent
    project_source = (
        source_build
        if configuration_id == "baseline"
        else harness_root.parent.parent
    )
    compile_record["normalized_contract"] = normalize_compile_contract(
        compile_record,
        configuration_id=configuration_id,
        expected_build_identity=build_identity_sha256,
        roots={
            "harness": harness_root,
            "source": project_source,
            "build": build_root,
            "install": install_root,
            **_dependency_roots(build_provenance),
        },
    )
    dependency_identity = verify_dependency_provenance(
        build_provenance, dependency_inspector
    )
    toolchain_identity = verify_toolchain_provenance(
        build_provenance, toolchain_inspector
    )
    description = description_runner(binary)
    linked = linkage_inspector(binary)
    expected_openmp = openmp_enabled
    expected_description = expected_build_description(
        configuration_id=configuration_id,
        build_identity=build_identity_sha256,
        openmp_enabled=expected_openmp,
    )
    for key, expected in expected_description.items():
        if description.get(key) != expected:
            raise CampaignRunError(
                f"described build {key} mismatch: expected={expected!r} "
                f"actual={description.get(key)!r}"
            )
    if expected_openmp != (linked is not None):
        raise CampaignRunError("OpenMP linkage disagrees with compiled route")
    runtime_identity = (
        None if linked is None else inspect_openmp_runtime_identity(linked)
    )
    if runtime_identity is not None and runtime_identity != expected_openmp_runtime:
        raise CampaignRunError("linked OpenMP runtime identity disagrees with manifest")
    if runtime_identity is None and expected_openmp_runtime is not None:
        raise CampaignRunError("manifest OpenMP runtime is not linked")
    link_argv = link_command_inspector(build_root, binary)
    normalized_link = normalize_link_contract(
        link_argv,
        expected_compiler=compiler_path,
        roots={
            "harness": harness_root,
            "source": project_source,
            "build": build_root,
            "install": install_root,
            **_dependency_roots(build_provenance),
        },
        expected_object=Path(compile_record["operation"]["output"]),
        openmp_runtime=linked,
    )
    input_inspector = dependency_input_inspector or inspect_compilation_dependency_inputs
    consumed_dependency_inputs = verify_dependency_usage_attested(
        build=build_provenance,
        compilation_inputs=input_inspector(
            build_root, Path(compile_record["operation"]["output"])
        ),
        link_argv=link_argv,
        linked_libraries=linked_library_inspector(binary),
        project_roots=[harness_root, project_source, build_root, install_root],
        link_working_directory=build_root,
    )
    compiler_files = _file_records(
        compiler_configuration_discoverer(compiler_path),
        "compiler configuration",
    )
    toolchain = {
        "c": _compiler_record(
            c_compiler_path,
            expected_compiler_identity,
            compiler_identity_inspector,
        ),
        "cxx": _compiler_record(
            compiler_path,
            expected_compiler_identity,
            compiler_identity_inspector,
        ),
    }
    package_identity = _package_identity(
        configuration_id, build_root, source_build, install_root
    )
    source_overlay = None
    if configuration_id == "baseline":
        if (
            baseline_pristine_source is None
            or baseline_materialized_source is None
            or baseline_overlay is None
        ):
            raise CampaignRunError("baseline build stamp requires source overlay inputs")
        source_overlay = {
            "pristine_source": str(Path(baseline_pristine_source).resolve()),
            "materialized_source": str(Path(baseline_materialized_source).resolve()),
            "overlay": baseline_overlay,
        }
        _verify_stamped_baseline_overlay(
            source_overlay,
            build_root=build_root,
            expected_overlay=baseline_overlay,
        )
    elif any(
        item is not None
        for item in (
            baseline_pristine_source,
            baseline_materialized_source,
            baseline_overlay,
        )
    ):
        raise CampaignRunError("candidate build stamp cannot contain a baseline overlay")
    record = {
        "schema_version": "0.1.0",
        "configuration_id": configuration_id,
        "manifest_sha256": manifest_sha256,
        "build_identity_sha256": build_identity_sha256,
        "implementation_commit": implementation_commit,
        "method_commit": method_commit,
        "harness_source_sha256": harness_source_sha256,
        "executable": {
            "absolute_path": str(binary),
            "sha256": _sha256_file(binary),
        },
        "toolchain": {"compiler_identity": toolchain, "provenance": toolchain_identity},
        "compile": {
            "compiler_realpath": str(compiler_path),
            "compiler_sha256": _sha256_file(compiler_path),
            "compiler_configuration_files": compiler_files,
            **compile_record,
        },
        "dependency": {
            "provenance": dependency_identity,
            "consumed_inputs": consumed_dependency_inputs,
        },
        "package": {
            "root": str(package_path),
            "identity_files": [label for label, _ in package_identity],
            "sha256": _identity_sha256(package_identity),
        },
        "source_overlay": source_overlay,
        "link": {
            "openmp_runtime": runtime_identity,
            "normalized_contract": normalized_link,
        },
        "describe": description,
    }
    _atomic_write_text(
        Path(destination).resolve(),
        json.dumps(record, indent=2, sort_keys=True) + "\n",
    )
    return record


def verify_build_stamp(
    stamp_path: str | Path,
    *,
    configuration_id: str,
    executable: str | Path,
    compiler: str | Path,
    c_compiler: str | Path,
    expected_compiler_identity: dict[str, str],
    compiler_identity_inspector: Callable[[Path], dict[str, str]],
    compiler_configuration_discoverer: Callable[[Path], list[Path]],
    build_directory: str | Path,
    baseline_install_prefix: str | Path | None,
    build_provenance: dict[str, Any],
    manifest_sha256: str,
    build_identity_sha256: str,
    expected_release_flags: list[str],
    openmp_enabled: bool,
    expected_openmp_runtime: dict[str, str] | None,
    dependency_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_dependency_provenance,
    toolchain_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_toolchain_provenance,
    linkage_inspector: Callable[[Path], Path | None] = inspect_openmp_linkage,
    linked_library_inspector: Callable[[Path], list[Path]] = inspect_linked_library_inputs,
    link_command_inspector: Callable[[Path, Path], list[str]] = (
        lambda build, executable: inspect_harness_link_argv(build, executable)
    ),
    dependency_input_inspector: Callable[[Path, Path], list[Path]] | None = None,
    description_runner: Callable[[Path], dict[str, Any]] = _run_build_description,
    expected_baseline_overlay: dict[str, Any] | None = None,
) -> dict[str, Any]:
    """Recompute every mutable stamp input before campaign execution."""

    stamp = _load_object(Path(stamp_path).resolve(), "build stamp")
    if stamp.get("configuration_id") != configuration_id:
        raise CampaignRunError("configuration disagrees with build stamp")
    if stamp.get("manifest_sha256") != manifest_sha256:
        raise CampaignRunError("manifest disagrees with build stamp")
    if stamp.get("build_identity_sha256") != build_identity_sha256:
        raise CampaignRunError("build identity disagrees with build stamp")
    binary = Path(executable).resolve()
    if stamp.get("executable") != {
        "absolute_path": str(binary),
        "sha256": _sha256_file(binary),
    }:
        raise CampaignRunError("executable disagrees with build stamp")
    compiler_path = Path(compiler).resolve()
    c_compiler_path = Path(c_compiler).resolve()
    expected_toolchain = {
        "c": _compiler_record(
            c_compiler_path,
            expected_compiler_identity,
            compiler_identity_inspector,
        ),
        "cxx": _compiler_record(
            compiler_path,
            expected_compiler_identity,
            compiler_identity_inspector,
        ),
    }
    current_toolchain_provenance = verify_toolchain_provenance(
        build_provenance, toolchain_inspector
    )
    if stamp.get("toolchain") != {
        "compiler_identity": expected_toolchain,
        "provenance": current_toolchain_provenance,
    }:
        raise CampaignRunError("compiler toolchain disagrees with build stamp")
    compile_record = stamp.get("compile", {})
    if compile_record.get("compiler_realpath") != str(compiler_path) or compile_record.get(
        "compiler_sha256"
    ) != _sha256_file(compiler_path):
        raise CampaignRunError("compiler disagrees with build stamp")
    current_configs = _file_records(
        compiler_configuration_discoverer(compiler_path),
        "compiler configuration",
    )
    if compile_record.get("compiler_configuration_files") != current_configs:
        raise CampaignRunError("compiler configuration disagrees with build stamp")
    current_dependency = verify_dependency_provenance(
        build_provenance, dependency_inspector
    )
    if stamp.get("dependency", {}).get("provenance") != current_dependency:
        raise CampaignRunError("dependency disagrees with build stamp")
    build_root = Path(build_directory).resolve()
    if configuration_id == "baseline":
        if expected_baseline_overlay is None:
            raise CampaignRunError("baseline overlay expectation is missing")
        _verify_stamped_baseline_overlay(
            stamp.get("source_overlay"),
            build_root=build_root,
            expected_overlay=expected_baseline_overlay,
        )
    elif stamp.get("source_overlay") is not None:
        raise CampaignRunError("candidate build stamp contains a baseline overlay")
    install_root = (
        Path(baseline_install_prefix).resolve()
        if baseline_install_prefix is not None
        else build_root.parent / f"{build_root.name}-install"
    )
    source_build = build_root.parent / f"{build_root.name}-source"
    current_argv, current_responses = _harness_compile_argv(
        build_root
    )
    current_compile = validate_compile_argv(
        current_argv,
        expected_release_flags=expected_release_flags,
        expected_compiler=compiler_path,
        openmp_enabled=openmp_enabled,
    )
    current_compile["response_files"] = current_responses
    harness_root = Path(current_compile["operation"]["input"]).resolve().parent
    project_source = (
        source_build
        if configuration_id == "baseline"
        else harness_root.parent.parent
    )
    current_compile["normalized_contract"] = normalize_compile_contract(
        current_compile,
        configuration_id=configuration_id,
        expected_build_identity=build_identity_sha256,
        roots={
            "harness": harness_root,
            "source": project_source,
            "build": build_root,
            "install": install_root,
            **_dependency_roots(build_provenance),
        },
    )
    for key in (
        "argv_sha256",
        "semantic_flags",
        "effective_release_flags",
        "openmp_flags",
        "response_files",
        "normalized_contract",
    ):
        if compile_record.get(key) != current_compile[key]:
            raise CampaignRunError("compile command disagrees with build stamp")
    package_identity = _package_identity(
        configuration_id, build_root, source_build, install_root
    )
    package_path = install_root if configuration_id == "baseline" else build_root
    expected_package = {
        "root": str(package_path),
        "identity_files": [label for label, _ in package_identity],
        "sha256": _identity_sha256(package_identity),
    }
    if stamp.get("package") != expected_package:
        raise CampaignRunError("package disagrees with build stamp")
    linked = linkage_inspector(binary)
    runtime_identity = (
        None if linked is None else inspect_openmp_runtime_identity(linked)
    )
    if runtime_identity is not None and runtime_identity != expected_openmp_runtime:
        raise CampaignRunError("linked OpenMP runtime identity disagrees with manifest")
    if runtime_identity is None and expected_openmp_runtime is not None:
        raise CampaignRunError("manifest OpenMP runtime is not linked")
    current_link_argv = link_command_inspector(build_root, binary)
    input_inspector = dependency_input_inspector or inspect_compilation_dependency_inputs
    consumed_dependency_inputs = verify_dependency_usage_attested(
        build=build_provenance,
        compilation_inputs=input_inspector(
            build_root, Path(current_compile["operation"]["output"])
        ),
        link_argv=current_link_argv,
        linked_libraries=linked_library_inspector(binary),
        project_roots=[harness_root, project_source, build_root, install_root],
        link_working_directory=build_root,
    )
    if stamp.get("dependency", {}).get("consumed_inputs") != consumed_dependency_inputs:
        raise CampaignRunError("dependency usage disagrees with build stamp")
    current_link = {
        "openmp_runtime": runtime_identity,
        "normalized_contract": normalize_link_contract(
            current_link_argv,
            expected_compiler=compiler_path,
            roots={
                "harness": harness_root,
                "source": project_source,
                "build": build_root,
                "install": install_root,
                **_dependency_roots(build_provenance),
            },
            expected_object=Path(current_compile["operation"]["output"]),
            openmp_runtime=linked,
        ),
    }
    if stamp.get("link") != current_link:
        raise CampaignRunError("OpenMP linkage disagrees with build stamp")
    if stamp.get("describe") != description_runner(binary):
        raise CampaignRunError("described build disagrees with build stamp")
    return stamp


def materialize_baseline_adapter(
    method_source: str | Path, destination: str | Path
) -> Path:
    """Copy the hash-pinned standalone CMake template into a temporary project."""

    method_root = Path(method_source).resolve()
    output_directory = Path(destination).resolve()
    template = method_root / ADAPTER_CMAKE
    try:
        content = template.read_bytes()
        output_directory.mkdir(parents=True, exist_ok=False)
        cmake_file = output_directory / "CMakeLists.txt"
        cmake_file.write_bytes(content)
    except OSError as error:
        raise CampaignRunError(f"cannot materialize baseline adapter: {error}") from error
    return cmake_file


def _tracked_source_paths(root: Path) -> list[str]:
    try:
        raw = subprocess.run(
            ["git", "ls-files", "-z"], cwd=root, check=True, capture_output=True
        ).stdout
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot enumerate baseline tracked files: {error}") from error
    paths = [item.decode() for item in raw.split(b"\0") if item]
    if not paths or len(paths) != len(set(paths)):
        raise CampaignRunError("baseline tracked file inventory is invalid")
    return paths


def _source_file_map(root: Path, paths: list[str] | None = None) -> dict[str, str]:
    records: dict[str, str] = {}
    selected = _tracked_source_paths(root) if paths is None else paths
    for relative in selected:
        path = root / relative
        if not path.is_file() and not path.is_symlink():
            raise CampaignRunError(f"baseline tracked file is missing: {relative}")
        mode = stat.S_IMODE(path.lstat().st_mode)
        content_identity = (
            f"symlink:{os.readlink(path)}"
            if path.is_symlink()
            else f"file:{_sha256_file(path)}"
        )
        records[relative] = f"{mode:o}:{content_identity}"
    return records


def verify_baseline_source_overlay(
    *, pristine_source: Path, materialized_source: Path, overlay: dict[str, Any]
) -> None:
    """Prove that the materialized baseline differs only by the hashed overlay."""

    _require_clean_commit(pristine_source, overlay["base_commit"], "baseline")
    patch = materialized_source / "cmake" / "CPM.cmake"
    expected_patch = overlay["patch_sha256"]
    if _sha256_file(patch) != expected_patch:
        raise CampaignRunError("baseline overlay patch hash mismatch")
    tracked = _tracked_source_paths(pristine_source)
    pristine = _source_file_map(pristine_source, tracked)
    actual_paths = sorted(
        path.relative_to(materialized_source).as_posix()
        for path in materialized_source.rglob("*") if path.is_file() or path.is_symlink()
    )
    if actual_paths != sorted(tracked):
        raise CampaignRunError("baseline overlay changed the source file inventory")
    materialized = _source_file_map(materialized_source, tracked)
    if set(pristine) != set(materialized):
        raise CampaignRunError("baseline overlay changed the source file inventory")
    changed = sorted(
        path for path in pristine if pristine[path] != materialized[path]
    )
    if changed != overlay["allowed_modified_paths"]:
        raise CampaignRunError(
            f"baseline overlay changed forbidden paths: {changed}"
        )


def _verify_stamped_baseline_overlay(
    source_overlay: Any,
    *,
    build_root: Path,
    expected_overlay: dict[str, Any],
) -> dict[str, Any]:
    """Recheck the exact historical source overlay recorded by a build stamp."""

    if not isinstance(source_overlay, dict) or set(source_overlay) != {
        "pristine_source",
        "materialized_source",
        "overlay",
    }:
        raise CampaignRunError("baseline source overlay stamp is invalid")
    if source_overlay["overlay"] != expected_overlay:
        raise CampaignRunError("baseline source overlay disagrees with manifest")
    pristine = Path(source_overlay["pristine_source"])
    materialized = Path(source_overlay["materialized_source"])
    expected_materialized = (
        build_root.resolve().parent
        / f"{build_root.resolve().name}-materialized-source"
    )
    if (
        not pristine.is_absolute()
        or pristine.resolve() != pristine
        or not materialized.is_absolute()
        or materialized.resolve() != expected_materialized
    ):
        raise CampaignRunError("baseline source overlay paths are invalid")
    verify_baseline_source_overlay(
        pristine_source=pristine,
        materialized_source=materialized,
        overlay=expected_overlay,
    )
    return source_overlay


def materialize_baseline_source_overlay(
    *, pristine_source: Path, method_source: Path, destination: Path,
    overlay: dict[str, Any]
) -> Path:
    """Copy a clean historical checkout and apply the one attested CMake stub."""

    pristine = pristine_source.resolve()
    output = destination.resolve()
    _require_clean_commit(pristine, overlay["base_commit"], "baseline")
    patch_source = (method_source.resolve() / overlay["patch_path"]).resolve()
    if patch_source != (method_source.resolve() / BASELINE_OVERLAY).resolve():
        raise CampaignRunError("baseline overlay path is not the campaign-owned stub")
    if _sha256_file(patch_source) != overlay["patch_sha256"]:
        raise CampaignRunError("baseline overlay source hash mismatch")
    try:
        output.mkdir(parents=True, exist_ok=False)
        for relative in _tracked_source_paths(pristine):
            source_path = pristine / relative
            destination_path = output / relative
            destination_path.parent.mkdir(parents=True, exist_ok=True)
            if source_path.is_symlink():
                destination_path.symlink_to(os.readlink(source_path))
            else:
                shutil.copy2(source_path, destination_path)
        (output / "cmake" / "CPM.cmake").write_bytes(patch_source.read_bytes())
    except OSError as error:
        raise CampaignRunError(f"cannot materialize baseline overlay: {error}") from error
    verify_baseline_source_overlay(
        pristine_source=pristine,
        materialized_source=output,
        overlay=overlay,
    )
    return output


def build_baseline_adapter_configure_command(
    *,
    adapter_source: Path,
    build_directory: Path,
    install_prefix: Path,
    method_source: Path,
    provenance: dict[str, Any],
    build_identity: str,
) -> list[str]:
    """Return the pinned configure command for the standalone 0.3 adapter."""

    compiler = provenance["compiler"]
    build = provenance["build"]
    return [
        "cmake",
        "-S",
        str(adapter_source),
        "-B",
        str(build_directory),
        "-G",
        build["cmake_generator"],
        "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_INSTALL_LIBDIR=lib",
        f"-DCMAKE_C_COMPILER={compiler['c_executable']}",
        f"-DCMAKE_CXX_COMPILER={compiler['cxx_executable']}",
        f"-DCMAKE_PREFIX_PATH={';'.join([*build['dependency_prefixes'], str(install_prefix)])}",
        "-DCMAKE_FIND_PACKAGE_PREFER_CONFIG=ON",
        f"-Dquest_qsvt_DIR={install_prefix / 'lib/cmake/quest_qsvt'}",
        "-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=TRUE",
        f"-DQUEST_QSVT_BENCH_SOURCE_DIR={method_source}",
        f"-DQUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256={build_identity}",
        "-DCMAKE_DISABLE_FIND_PACKAGE_MPI=TRUE",
        "-DCMAKE_CXX_SCAN_FOR_MODULES=OFF",
        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
        f"-DCMAKE_C_FLAGS_RELEASE={' '.join(build['configure_release_flags'])}",
        f"-DCMAKE_CXX_FLAGS_RELEASE={' '.join(build['configure_release_flags'])}",
    ]


def build_candidate_configure_command(
    *,
    implementation_source: Path,
    build_directory: Path,
    provenance: dict[str, Any],
    build_identity: str,
) -> list[str]:
    """Return the pinned configure command for one candidate build route."""

    compiler = provenance["compiler"]
    build = provenance["build"]
    disable_openmp = "TRUE" if not build["openmp_enabled"] else "FALSE"
    return [
        "cmake",
        "-S",
        str(implementation_source),
        "-B",
        str(build_directory),
        "-G",
        build["cmake_generator"],
        "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_INSTALL_LIBDIR=lib",
        f"-DCMAKE_C_COMPILER={compiler['c_executable']}",
        f"-DCMAKE_CXX_COMPILER={compiler['cxx_executable']}",
        f"-DCMAKE_PREFIX_PATH={';'.join(build['dependency_prefixes'])}",
        "-DCMAKE_FIND_PACKAGE_PREFER_CONFIG=ON",
        "-Dquest_qsvt_FETCH_DEPS=OFF",
        f"-DQUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256={build_identity}",
        f"-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP={disable_openmp}",
        "-DCMAKE_DISABLE_FIND_PACKAGE_MPI=TRUE",
        "-DCMAKE_CXX_SCAN_FOR_MODULES=OFF",
        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
        "-DBUILD_TESTING=ON",
        "-Dquest_qsvt_ENABLE_QUEST=OFF",
        "-Dquest_qsvt_ENABLE_DOCS=OFF",
        "-Dquest_qsvt_ENABLE_IO_TESTS=OFF",
        "-Dquest_qsvt_ENABLE_BENCHMARKS=OFF",
        "-Dquest_qsvt_ENABLE_MPI_TESTS=OFF",
        "-Dquest_qsvt_ENABLE_IPO=OFF",
        "-Dquest_qsvt_ENABLE_CACHE=OFF",
        f"-DCMAKE_C_FLAGS_RELEASE={' '.join(build['configure_release_flags'])}",
        f"-DCMAKE_CXX_FLAGS_RELEASE={' '.join(build['configure_release_flags'])}",
    ]


def source_bundle_sha256(source_directory: str | Path) -> str:
    """Hash the ordered relative names and bytes of the shared harness sources."""

    root = Path(source_directory)
    digest = hashlib.sha256()
    for relative_name in HARNESS_SOURCES:
        path = root / relative_name
        try:
            content = path.read_bytes()
        except OSError as error:
            raise CampaignRunError(f"cannot read harness source {path}: {error}") from error
        digest.update(relative_name.encode())
        digest.update(b"\0")
        digest.update(content)
    return digest.hexdigest()


def _load_object(path: Path, label: str) -> dict[str, Any]:
    try:
        value = json.loads(path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise CampaignRunError(f"cannot read {label} {path}: {error}") from error
    if not isinstance(value, dict):
        raise CampaignRunError(f"{label} must be a JSON object")
    return value


def _exact_keys(value: dict[str, Any], expected: set[str], label: str) -> None:
    actual = set(value)
    if actual != expected:
        missing = sorted(expected - actual)
        extra = sorted(actual - expected)
        raise CampaignRunError(f"{label} keys differ: missing={missing} extra={extra}")


def validate_provenance_context(context: dict[str, Any]) -> dict[str, Any]:
    """Validate the shared, pre-manifest provenance input without trusting hashes."""

    keys = {
        "schema_version",
        "campaign_id",
        "candidate_commit",
        "openmp_runtime",
        "host",
        "compiler",
        "build_common",
        "timing_scopes",
        "tolerances",
    }
    _exact_keys(context, keys, "provenance context")
    if context["schema_version"] != "0.2.0":
        raise CampaignRunError("provenance context schema_version must be 0.2.0")
    if not isinstance(context["campaign_id"], str) or not context["campaign_id"]:
        raise CampaignRunError("provenance context campaign_id must not be empty")
    candidate_commit = context["candidate_commit"]
    if (
        not isinstance(candidate_commit, str)
        or re.fullmatch(r"[0-9a-f]{40,64}", candidate_commit) is None
        or candidate_commit == contract.BASELINE_COMMIT
    ):
        raise CampaignRunError("provenance context candidate_commit is invalid")
    if context["timing_scopes"] != contract.TIMING_SCOPE_DEFINITIONS:
        raise CampaignRunError("provenance context timing scopes are not canonical")
    if context["tolerances"] != contract.CORRECTNESS_TOLERANCES:
        raise CampaignRunError("provenance context tolerances are not canonical")

    zero_hash = "0" * 64
    build = {
        **context["build_common"],
        "openmp_enabled": False,
        "openmp_cmake_flag": "CMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON",
    }
    method = {
        "corpus_sha256": zero_hash,
        "harness_source_sha256": zero_hash,
        "baseline_adapter_cmake_sha256": zero_hash,
        "baseline_build_overlay": {
            "base_commit": contract.BASELINE_COMMIT,
            "patch_path": BASELINE_OVERLAY.as_posix(),
            "patch_sha256": zero_hash,
            "allowed_modified_paths": ["cmake/CPM.cmake"],
        },
        "timing_scopes": context["timing_scopes"],
        "timing_scopes_sha256": _canonical_sha256(context["timing_scopes"]),
        "tolerances": context["tolerances"],
        "tolerances_sha256": _canonical_sha256(context["tolerances"]),
    }
    try:
        contract._validate_openmp_runtime(
            context["openmp_runtime"], "provenance context.openmp_runtime"
        )
        contract._validate_provenance(
            {
                "host": context["host"],
                "compiler": context["compiler"],
                "build": build,
                "runtime": {
                    "openmp_runtime": None,
                    "omp_dynamic": "FALSE",
                    "omp_num_threads": None,
                },
                "method": method,
            },
            "provenance_context",
            False,
            None,
            zero_hash,
            context["openmp_runtime"],
        )
    except contract.ValidationError as error:
        raise CampaignRunError(f"invalid provenance context: {error}") from error
    return context


def _corpus_solver_route(case: dict[str, Any], index: int) -> str:
    """Mirror the C++ real definite-parity route selection exactly."""

    try:
        real = case["canonical_coefficients_real"]
        imag = case["canonical_coefficients_imag"]
        minimum_order = case["canonical_minimum_order"]
    except KeyError as error:
        raise CampaignRunError(
            f"corpus case {index} misses {error.args[0]}"
        ) from error
    if (
        not isinstance(real, list)
        or not isinstance(imag, list)
        or len(real) != len(imag)
        or not isinstance(minimum_order, int)
        or isinstance(minimum_order, bool)
    ):
        return "controls"
    parity: int | None = None
    for offset, (real_value, imag_value) in enumerate(zip(real, imag)):
        if (
            not isinstance(real_value, (int, float))
            or isinstance(real_value, bool)
            or not isinstance(imag_value, (int, float))
            or isinstance(imag_value, bool)
        ):
            return "controls"
        if imag_value != 0.0:
            return "controls"
        if real_value == 0.0:
            continue
        coefficient_parity = (minimum_order + offset) % 2
        if parity is not None and parity != coefficient_parity:
            return "controls"
        parity = coefficient_parity
    return "phases" if parity is not None else "controls"


def materialize_manifest(
    *,
    corpus_path: str | Path,
    corpus_record_path: str,
    context_path: str | Path,
    method_source: str | Path,
    output: str | Path,
    qsvt_paper_repository: str | Path,
    host_inspector: Callable[[], dict[str, Any]] = inspect_live_host,
    dependency_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_dependency_provenance,
    toolchain_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_toolchain_provenance,
    inherited_environment: dict[str, str] | None = None,
    canonical_corpus_expected: dict[str, Any] = CANONICAL_CORPUS,
    snapshot_inspector: Callable[..., dict[str, Any]] = inspect_qsvt_paper_snapshot,
    enforce_canonical_snapshot_paths: bool = True,
) -> dict[str, Any]:
    """Create the exact seven-configuration manifest from corpus and provenance."""

    corpus_file = Path(corpus_path).resolve()
    context_file = Path(context_path).resolve()
    method_root = Path(method_source).resolve()
    context = _load_object(context_file, "provenance context")
    validate_provenance_context(context)
    _verify_host_toolchain_environment(
        host=context["host"],
        build=context["build_common"],
        host_inspector=host_inspector,
        dependency_inspector=dependency_inspector,
        toolchain_inspector=toolchain_inspector,
        inherited_environment=inherited_environment,
    )

    candidate_commit = context["candidate_commit"]
    _require_clean_commit(method_root, candidate_commit, "method harness")
    corpus_document = _load_object(corpus_file, "corpus")
    corpus_bytes = corpus_file.stat().st_size
    corpus_hash = _sha256_file(corpus_file)
    corpus_contract = validate_canonical_corpus_contract(
        corpus_document,
        sha256=corpus_hash,
        byte_count=corpus_bytes,
        expected=canonical_corpus_expected,
    )
    canonical_record_path = canonical_corpus_expected.get("path")
    if canonical_record_path is not None and corpus_record_path != canonical_record_path:
        raise CampaignRunError(
            "corpus record path must be the canonical qsvt-paper relative path"
        )
    snapshot = snapshot_inspector(
        qsvt_paper_repository,
        corpus_path=corpus_file,
        expected_commit=QSVT_PAPER_COMMIT,
    )
    if snapshot["untracked_corpus"]["sha256"] != corpus_hash or snapshot[
        "untracked_corpus"
    ]["bytes"] != corpus_bytes:
        raise CampaignRunError("qsvt-paper snapshot disagrees with canonical corpus")
    if enforce_canonical_snapshot_paths:
        expected_directory = QSVT_PAPER_SNAPSHOT_DIRECTORY.as_posix()
        expected_references = [
            f"{expected_directory}/cpp_results.jsonl",
            f"{expected_directory}/python_results.jsonl",
        ]
        if [item["path"] for item in snapshot["tracked_reference_files"]] != expected_references:
            raise CampaignRunError("qsvt-paper tracked reference paths are not canonical")
        if snapshot["untracked_corpus"]["path"] != f"{expected_directory}/corpus_full.json":
            raise CampaignRunError("qsvt-paper corpus path is not canonical")
    required_corpus_keys = {
        "schema_version",
        "campaign_profile",
        "seed",
        "generation_timestamp_utc",
        "cases",
    }
    _exact_keys(corpus_document, required_corpus_keys, "corpus")
    cases = corpus_document["cases"]
    if not isinstance(cases, list) or len(cases) != contract.FULL_CASE_COUNT:
        raise CampaignRunError(
            f"campaign corpus must contain exactly {contract.FULL_CASE_COUNT} cases"
        )
    case_metadata: list[dict[str, Any]] = []
    expected_invalid: dict[str, str] = {}
    for index, case in enumerate(cases):
        if not isinstance(case, dict):
            raise CampaignRunError(f"corpus case {index} must be an object")
        try:
            metadata = {
                key: case[key]
                for key in contract._CASE_KEYS
                if key != "solver_route"
            }
            sup_norm = case["sup_norm_estimate"]
        except KeyError as error:
            raise CampaignRunError(f"corpus case {index} misses {error.args[0]}") from error
        metadata["solver_route"] = _corpus_solver_route(case, index)
        if "solver_route" in case and case["solver_route"] != metadata["solver_route"]:
            raise CampaignRunError(
                f"corpus case {index} solver_route disagrees with coefficients"
            )
        case_metadata.append(metadata)
        if not isinstance(sup_norm, (int, float)) or isinstance(sup_norm, bool):
            raise CampaignRunError(f"corpus case {index} sup_norm_estimate is invalid")
        if sup_norm > 1.0:
            expected_invalid[metadata["case_id"]] = "analytic_noncontractive"

    corpus = {
        "path": corpus_record_path,
        "sha256": corpus_hash,
        "bytes": corpus_bytes,
        "schema_version": corpus_document["schema_version"],
        "profile": corpus_document["campaign_profile"],
        "seed": corpus_document["seed"],
        "ordered_case_ids_sha256": corpus_contract["ordered_case_ids_sha256"],
        "snapshot": snapshot,
    }
    harness_hash = source_bundle_sha256(method_root)
    adapter_hash = _sha256_file(method_root / ADAPTER_CMAKE)
    overlay_hash = _sha256_file(method_root / BASELINE_OVERLAY)
    timing_scopes = context["timing_scopes"]
    tolerances = context["tolerances"]
    if tolerances.get("solver_response_linf") != 5.0e-8:
        raise CampaignRunError(
            "solver_response_linf tolerance must equal the empirical 5e-8 control bound"
        )
    method = {
        "corpus_sha256": corpus_hash,
        "harness_source_sha256": harness_hash,
        "baseline_adapter_cmake_sha256": adapter_hash,
        "baseline_build_overlay": {
            "base_commit": contract.BASELINE_COMMIT,
            "patch_path": BASELINE_OVERLAY.as_posix(),
            "patch_sha256": overlay_hash,
            "allowed_modified_paths": ["cmake/CPM.cmake"],
        },
        "timing_scopes": timing_scopes,
        "timing_scopes_sha256": _canonical_sha256(timing_scopes),
        "tolerances": tolerances,
        "tolerances_sha256": _canonical_sha256(tolerances),
    }

    configurations = []
    for config_id, available, requested in contract.CONFIGURATIONS:
        enabled = available and requested is not None
        build = {
            **context["build_common"],
            "openmp_enabled": enabled,
            "openmp_cmake_flag": (
                "CMAKE_DISABLE_FIND_PACKAGE_OpenMP=OFF"
                if enabled
                else "CMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON"
            ),
        }
        provenance = {
            "host": context["host"],
            "compiler": context["compiler"],
            "build": build,
            "runtime": {
                "openmp_runtime": context["openmp_runtime"] if enabled else None,
                "omp_dynamic": "FALSE",
                "omp_num_threads": requested,
            },
            "method": method,
        }
        commit = contract.BASELINE_COMMIT if config_id == "baseline" else candidate_commit
        configurations.append(
            {
                "id": config_id,
                "run_id": f"{context['campaign_id']}-{config_id}",
                "implementation": {
                    "label": config_id,
                    "git_commit": commit,
                    "git_dirty": False,
                },
                "openmp_available": available,
                "requested_threads": requested,
                "provenance": provenance,
                "provenance_sha256": _canonical_sha256(provenance),
            }
        )

    manifest = {
        "schema_version": contract.SCHEMA_VERSION,
        "campaign_id": context["campaign_id"],
        "corpus": corpus,
        "source_commits": {
            "baseline": contract.BASELINE_COMMIT,
            "candidate": candidate_commit,
        },
        "openmp_runtime": context["openmp_runtime"],
        "scopes": list(contract.SCOPES),
        "mode": "canonical",
        "warmup_count": 1,
        "sample_count": 5,
        "configurations": configurations,
        "cases": case_metadata,
        "expected_invalid": expected_invalid,
    }
    destination = Path(output).resolve()
    destination.parent.mkdir(parents=True, exist_ok=True)
    try:
        expected_manifest_corpus = {
            **canonical_corpus_expected,
            "path": corpus_record_path,
        }
        if canonical_corpus_expected == CANONICAL_CORPUS:
            validated = contract._validate_manifest(manifest, destination)
        else:
            # Synthetic unit fixtures use an explicit test-only seam. The
            # production path above always applies the pinned canonical contract.
            validated = contract._validate_manifest(
                manifest,
                destination,
                expected_corpus=expected_manifest_corpus,
                expected_snapshot=snapshot,
            )
    except contract.ValidationError as error:
        raise CampaignRunError(f"materialized manifest is invalid: {error}") from error
    final_document = _load_object(corpus_file, "corpus")
    validate_canonical_corpus_contract(
        final_document,
        sha256=_sha256_file(corpus_file),
        byte_count=corpus_file.stat().st_size,
        expected=canonical_corpus_expected,
    )
    if snapshot_inspector(
        qsvt_paper_repository,
        corpus_path=corpus_file,
        expected_commit=QSVT_PAPER_COMMIT,
    ) != snapshot:
        raise CampaignRunError("qsvt-paper snapshot changed during materialization")
    _verify_host_toolchain_environment(
        host=context["host"],
        build=context["build_common"],
        host_inspector=host_inspector,
        dependency_inspector=dependency_inspector,
        toolchain_inspector=toolchain_inspector,
        inherited_environment=inherited_environment,
    )
    encoded = json.dumps(validated, indent=2, sort_keys=True) + "\n"
    _atomic_write_text(destination, encoded)
    return validated


def _git(source: Path, *arguments: str) -> str:
    try:
        completed = subprocess.run(
            ["git", "-C", str(source), *arguments],
            check=True,
            capture_output=True,
            text=True,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        detail = getattr(error, "stderr", "") or str(error)
        raise CampaignRunError(f"cannot inspect Git source {source}: {detail.strip()}") from error
    return completed.stdout.strip()


def _require_clean_commit(source: Path, expected_commit: str, label: str) -> None:
    actual = _git(source, "rev-parse", "HEAD")
    if actual != expected_commit:
        raise CampaignRunError(
            f"{label} commit mismatch: manifest={expected_commit} actual={actual}"
        )
    if _git(source, "status", "--porcelain", "--untracked-files=all"):
        raise CampaignRunError(f"{label} source is dirty: {source}")


def _load_validated_manifest(path: str | Path) -> tuple[Path, dict[str, Any]]:
    manifest_file = Path(path).resolve()
    try:
        document = json.loads(manifest_file.read_text())
        return manifest_file, contract._validate_manifest(document, manifest_file)
    except (OSError, json.JSONDecodeError, contract.ValidationError) as error:
        raise CampaignRunError(f"invalid campaign manifest: {error}") from error


def load_build_context(
    *,
    manifest_path: str | Path,
    configuration_id: str,
    implementation_source: str | Path,
    method_source: str | Path,
) -> BuildContext:
    """Validate source and method state before creating a build directory."""

    manifest_file, manifest = _load_validated_manifest(manifest_path)
    configurations = {item["id"]: item for item in manifest["configurations"]}
    if configuration_id not in configurations:
        raise CampaignRunError(f"unknown campaign configuration: {configuration_id}")
    configuration = configurations[configuration_id]
    implementation_root = Path(implementation_source).resolve()
    method_root = Path(method_source).resolve()
    _require_clean_commit(
        implementation_root,
        configuration["implementation"]["git_commit"],
        "implementation",
    )
    _require_clean_commit(
        method_root, manifest["source_commits"]["candidate"], "method harness"
    )
    method = configuration["provenance"]["method"]
    if source_bundle_sha256(method_root) != method["harness_source_sha256"]:
        raise CampaignRunError("shared harness source hash disagrees with manifest")
    if _sha256_file(method_root / ADAPTER_CMAKE) != method[
        "baseline_adapter_cmake_sha256"
    ]:
        raise CampaignRunError("baseline adapter CMake hash disagrees with manifest")
    overlay = method["baseline_build_overlay"]
    if overlay["patch_path"] != BASELINE_OVERLAY.as_posix() or _sha256_file(
        method_root / BASELINE_OVERLAY
    ) != overlay["patch_sha256"]:
        raise CampaignRunError("baseline build overlay disagrees with manifest")
    return BuildContext(
        manifest_path=manifest_file,
        manifest=manifest,
        configuration=configuration,
        implementation_source=implementation_root,
        method_source=method_root,
    )


def build_configuration_commands(
    context: BuildContext,
    *,
    build_directory: str | Path,
    adapter_source: str | Path | None = None,
    baseline_install_prefix: str | Path | None = None,
) -> tuple[list[str], ...]:
    """Build configure and serialized compile commands from manifest provenance."""

    build_root = Path(build_directory).resolve()
    configuration_id = context.configuration["id"]
    provenance = context.configuration["provenance"]
    identity = build_identity_sha256(context.manifest, context.configuration)
    if configuration_id == "baseline":
        adapter_root = (
            Path(adapter_source).resolve()
            if adapter_source is not None
            else build_root.parent / f"{build_root.name}-adapter-source"
        )
        install_root = (
            Path(baseline_install_prefix).resolve()
            if baseline_install_prefix is not None
            else build_root.parent / f"{build_root.name}-install"
        )
        source_build = build_root.parent / f"{build_root.name}-source"
        materialized_source = build_root.parent / f"{build_root.name}-materialized-source"
        source_configure = build_candidate_configure_command(
            implementation_source=materialized_source,
            build_directory=source_build,
            provenance=provenance,
            build_identity=identity,
        )
        source_configure = [
            item
            for item in source_configure
            if item
            not in {
                "-DBUILD_TESTING=ON",
                "-Dquest_qsvt_ENABLE_INSTALL=OFF",
            }
        ]
        source_configure.extend(
            [
                "-DBUILD_TESTING=OFF",
                "-Dquest_qsvt_ENABLE_INSTALL=ON",
                f"-DCMAKE_INSTALL_PREFIX={install_root}",
            ]
        )
        source_install = [
            "cmake",
            "--build",
            str(source_build),
            "--target",
            "install",
            "--parallel",
            "1",
        ]
        configure = build_baseline_adapter_configure_command(
            adapter_source=adapter_root,
            build_directory=build_root,
            install_prefix=install_root,
            method_source=context.method_source,
            provenance=provenance,
            build_identity=identity,
        )
        target = "nlft_bench_harness_0_3"
    else:
        configure = build_candidate_configure_command(
            implementation_source=context.implementation_source,
            build_directory=build_root,
            provenance=provenance,
            build_identity=identity,
        )
        target = "nlft_bench_harness"
    build = [
        "cmake",
        "--build",
        str(build_root),
        "--target",
        target,
        "--parallel",
        "1",
    ]
    if configuration_id == "baseline":
        return source_configure, source_install, configure, build
    return configure, build


def _require_fresh_directories(
    directories: tuple[tuple[str, str | Path], ...],
) -> None:
    for label, value in directories:
        path = Path(value).resolve()
        if path.exists():
            try:
                occupied = path.is_file() or next(path.iterdir(), None) is not None
            except OSError as error:
                raise CampaignRunError(f"cannot inspect {label} directory: {error}") from error
            if occupied:
                raise CampaignRunError(f"{label} directory must be fresh: {path}")


def require_fresh_baseline_directories(
    *,
    build_directory: str | Path,
    adapter_source: str | Path,
    install_prefix: str | Path,
    source_build: str | Path | None = None,
    materialized_source: str | Path | None = None,
) -> None:
    """Reject reuse of any baseline evidence directory."""

    _require_fresh_directories(
        (
            ("baseline build", build_directory),
            ("baseline adapter", adapter_source),
            ("baseline install", install_prefix),
            *(
                (("baseline source build", source_build),)
                if source_build is not None
                else ()
            ),
            *(
                (("baseline materialized source", materialized_source),)
                if materialized_source is not None
                else ()
            ),
        )
    )


def require_fresh_candidate_directory(build_directory: str | Path) -> None:
    """Reject reuse of a candidate evidence build directory."""

    _require_fresh_directories((("candidate build", build_directory),))


def _compiler_configuration_files(compiler: Path) -> list[Path]:
    try:
        completed = subprocess.run(
            [str(compiler), "-###", "-x", "c++", "-c", "/dev/null"],
            check=True,
            capture_output=True,
            text=True,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect compiler configuration: {error}") from error
    prefix = "Configuration file: "
    files = [
        Path(line[len(prefix) :]).resolve()
        for line in completed.stderr.splitlines()
        if line.startswith(prefix)
    ]
    return [Path(item["absolute_path"]) for item in _file_records(files, "compiler configuration")]


def _compiler_identity(compiler: Path) -> dict[str, str]:
    try:
        version = subprocess.run(
            [str(compiler), "--version"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.splitlines()[0]
        target = subprocess.run(
            [str(compiler), "-dumpmachine"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()
    except (OSError, subprocess.CalledProcessError, IndexError) as error:
        raise CampaignRunError(f"cannot inspect compiler identity: {error}") from error
    lowered = version.lower()
    compiler_id = (
        "AppleClang"
        if "apple clang" in lowered
        else "Clang"
        if "clang" in lowered
        else "GNU"
        if "gcc" in lowered or "g++" in lowered
        else ""
    )
    match = re.search(r"(?:version\s+|\)\s+)(\d+\.\d+(?:\.\d+)?)", version)
    if not compiler_id or match is None or not target:
        raise CampaignRunError(f"unrecognized compiler identity: {version}")
    return {"id": compiler_id, "version": match.group(1), "target": target}


def _compiler_wrapper_inputs(invoked: Path) -> tuple[Path, list[Path]]:
    """Resolve a Nix cc-wrapper to its real compiler and complete support tree."""

    resolved_invoked = invoked.resolve()
    wrapper_root = resolved_invoked.parent.parent
    support_root = wrapper_root / "nix-support"
    original_record = support_root / "orig-cc"
    if not original_record.is_file():
        return invoked.resolve(), []
    try:
        original = Path(original_record.read_text().strip())
    except OSError as error:
        raise CampaignRunError(f"cannot read Nix compiler wrapper metadata: {error}") from error
    if original.is_dir():
        underlying = original / "bin" / resolved_invoked.name
    else:
        underlying = original
    if not underlying.is_file():
        raise CampaignRunError("Nix compiler wrapper underlying compiler is missing")
    support = sorted(path for path in support_root.rglob("*") if path.is_file())
    if original_record not in support:
        raise CampaignRunError("Nix compiler wrapper support inventory is incomplete")
    return underlying.resolve(), support


def materialize_provenance_context(
    *,
    campaign_id: str,
    candidate_source: str | Path,
    c_executable: str | Path,
    cxx_executable: str | Path,
    dependency_roots: list[tuple[str, str | Path]],
    dependency_identity_files: list[tuple[str, str, str]],
    toolchain_environment: dict[str, str],
    compiler_support_files: dict[str, list[str | Path]],
    openmp_runtime_library: str | Path,
    configure_release_flags: list[str],
    release_flags: list[str],
    output: str | Path,
    host_inspector: Callable[[], dict[str, Any]] = inspect_live_host,
    compiler_identity_inspector: Callable[[Path], dict[str, str]] = _compiler_identity,
    compiler_configuration_discoverer: Callable[[Path], list[Path]] = _compiler_configuration_files,
    runtime_inspector: Callable[[Path], dict[str, str]] = (
        inspect_openmp_runtime_identity
    ),
    inherited_environment: dict[str, str] | None = None,
) -> dict[str, Any]:
    """Derive, validate, and atomically publish one provenance context."""

    destination = Path(output).resolve()
    source = Path(candidate_source).resolve()
    candidate_repository = Path(
        _git(source, "rev-parse", "--show-toplevel")
    ).resolve()
    candidate_commit = _git(source, "rev-parse", "HEAD")
    _require_clean_commit(source, candidate_commit, "candidate")
    c_compiler = Path(c_executable).absolute()
    cxx_compiler = Path(cxx_executable).absolute()
    for label, compiler in (("C", c_compiler), ("C++", cxx_compiler)):
        if not compiler.is_file():
            raise CampaignRunError(f"{label} compiler is missing: {compiler}")
    c_identity = compiler_identity_inspector(c_compiler)
    cxx_identity = compiler_identity_inspector(cxx_compiler)
    if c_identity != cxx_identity:
        raise CampaignRunError("C and C++ compiler identities differ")
    runtime_path = Path(openmp_runtime_library).resolve()
    runtime_record = runtime_inspector(runtime_path)
    expected_runtime_record = {
        "name": runtime_record.get("name"),
        "version": runtime_record.get("version"),
        "absolute_path": str(runtime_path),
        "sha256": _sha256_file(runtime_path),
    }
    if runtime_record != expected_runtime_record:
        raise CampaignRunError("OpenMP runtime inspector returned incomplete identity")

    root_records = [
        {"id": root_id, "absolute_path": str(Path(path).resolve())}
        for root_id, path in dependency_roots
    ]
    root_map = {record["id"]: Path(record["absolute_path"]) for record in root_records}
    if len(root_map) != len(root_records) or not root_records:
        raise CampaignRunError("dependency roots must have unique identifiers")
    identity_records: list[dict[str, str]] = []
    for root_id, kind, relative_path in dependency_identity_files:
        relative = Path(relative_path)
        if root_id not in root_map or relative.is_absolute() or ".." in relative.parts:
            raise CampaignRunError("dependency identity path is invalid")
        file_path = root_map[root_id] / relative
        if not file_path.is_file():
            raise CampaignRunError(f"dependency identity file is missing: {file_path}")
        identity_records.append(
            {
                "root_id": root_id,
                "path": relative.as_posix(),
                "kind": kind,
                "sha256": _sha256_file(file_path),
            }
        )
    dependency_payload = {
        "roots": root_records,
        "identity_files": identity_records,
    }
    dependency_provenance = {
        **dependency_payload,
        "canonical_sha256": _canonical_sha256(dependency_payload),
    }

    def compiler_input(path: Path, language: str) -> dict[str, Any]:
        resolved, discovered_support = _compiler_wrapper_inputs(path)
        support = sorted({
            *discovered_support,
            *(Path(item).resolve() for item in compiler_support_files.get(language, [])),
        })
        return {
            "invoked_path": str(path),
            "invoked_sha256": _sha256_file(path),
            "resolved_path": str(resolved),
            "resolved_sha256": _sha256_file(resolved),
            "configuration_files": _file_records(
                compiler_configuration_discoverer(path), "compiler configuration"
            ),
            "support_files": _file_records(support, "compiler support"),
        }

    compiler_inputs = {
        "c": compiler_input(c_compiler, "c"),
        "cxx": compiler_input(cxx_compiler, "cxx"),
    }
    toolchain_payload = {
        "environment": dict(toolchain_environment),
        "compilers": compiler_inputs,
    }
    toolchain_provenance = {
        **toolchain_payload,
        "environment_sha256": _canonical_sha256(toolchain_environment),
        "canonical_sha256": _canonical_sha256(toolchain_payload),
    }
    build_common: dict[str, Any] = {
        "build_type": "Release",
        "configure_release_flags": list(configure_release_flags),
        "release_flags": list(release_flags),
        "dependency_set_sha256": dependency_provenance["canonical_sha256"],
        "cmake_generator": "Ninja",
        "dependency_prefixes": [record["absolute_path"] for record in root_records],
        "dependency_provenance": dependency_provenance,
        "toolchain_provenance": toolchain_provenance,
    }
    attested_roots = (
        candidate_repository,
        *(Path(record["absolute_path"]) for record in root_records),
    )
    attested_files = tuple(path.resolve() for path in (c_compiler, cxx_compiler, runtime_path))
    if destination in attested_files or any(
        destination == root or destination.is_relative_to(root)
        for root in attested_roots
    ):
        raise CampaignRunError(
            f"context output overlaps an attested input: {destination}"
        )
    context = {
        "schema_version": "0.2.0",
        "campaign_id": campaign_id,
        "candidate_commit": candidate_commit,
        "openmp_runtime": runtime_record,
        "host": host_inspector(),
        "compiler": {
            **cxx_identity,
            "c_executable": str(c_compiler),
            "cxx_executable": str(cxx_compiler),
        },
        "build_common": build_common,
        "timing_scopes": dict(contract.TIMING_SCOPE_DEFINITIONS),
        "tolerances": dict(contract.CORRECTNESS_TOLERANCES),
    }
    validate_provenance_context(context)

    environment = dict(os.environ) if inherited_environment is None else inherited_environment
    _verify_host_toolchain_environment(
        host=context["host"],
        build=build_common,
        host_inspector=host_inspector,
        dependency_inspector=inspect_dependency_provenance,
        toolchain_inspector=inspect_toolchain_provenance,
        inherited_environment=environment,
    )
    if compiler_identity_inspector(c_compiler) != c_identity or compiler_identity_inspector(
        cxx_compiler
    ) != cxx_identity:
        raise CampaignRunError("compiler identity changed during context materialization")
    if runtime_inspector(runtime_path) != runtime_record:
        raise CampaignRunError("OpenMP runtime changed during context materialization")
    verify_dependency_provenance(build_common)
    verify_toolchain_provenance(build_common)
    _require_clean_commit(source, candidate_commit, "candidate")
    _atomic_write_text(
        destination,
        json.dumps(context, indent=2, sort_keys=True) + "\n",
    )
    return context


def _compiler_record(
    compiler: Path,
    expected: dict[str, str],
    inspector: Callable[[Path], dict[str, str]],
) -> dict[str, Any]:
    resolved = compiler.resolve()
    if not resolved.is_file():
        raise CampaignRunError(f"compiler is missing: {resolved}")
    actual = inspector(resolved)
    if actual != expected:
        raise CampaignRunError(
            f"compiler identity mismatch: expected={expected} actual={actual}"
        )
    return {
        "absolute_path": str(resolved),
        "sha256": _sha256_file(resolved),
        "identity": actual,
    }


def _harness_compile_argv(
    build_directory: Path,
) -> tuple[list[str], list[dict[str, Any]]]:
    commands_path = build_directory / "compile_commands.json"
    try:
        entries = json.loads(commands_path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise CampaignRunError(f"cannot read compile commands: {error}") from error
    matches = [
        entry
        for entry in entries
        if Path(entry.get("file", "")).name == "nlft_bench_harness.cpp"
    ]
    if len(matches) != 1:
        raise CampaignRunError(
            f"expected exactly one harness compile command, found {len(matches)}"
        )
    entry = matches[0]
    if "arguments" in entry:
        argv = list(entry["arguments"])
    else:
        try:
            argv = shlex.split(entry["command"])
        except (KeyError, ValueError) as error:
            raise CampaignRunError(f"invalid harness compile command: {error}") from error
    working_directory = Path(entry.get("directory", build_directory)).resolve()
    build_root = build_directory.resolve()
    expanded: list[str] = []
    responses: list[dict[str, Any]] = []
    for token in argv:
        if not token.startswith("@"):
            expanded.append(token)
            continue
        raw_path = Path(token[1:])
        response_path = (
            raw_path if raw_path.is_absolute() else working_directory / raw_path
        )
        if response_path.is_symlink():
            raise CampaignRunError("compile response file must not be a symlink")
        resolved = response_path.resolve()
        try:
            relative = resolved.relative_to(build_root)
        except ValueError as error:
            raise CampaignRunError("compile response file is outside build root") from error
        if resolved.suffix != ".modmap" or not resolved.is_file():
            raise CampaignRunError("compile response file is not a CMake module map")
        content = resolved.read_bytes()
        if content:
            raise CampaignRunError("non-empty compile response file is forbidden")
        responses.append(
            {
                "path": relative.as_posix(),
                "sha256": hashlib.sha256(content).hexdigest(),
                "bytes": len(content),
            }
        )
    return expanded, responses


def inspect_compilation_dependency_inputs(
    build_directory: Path, object_path: Path
) -> list[Path]:
    """Read Ninja's retained dependency database for the harness object."""
    build_root = build_directory.resolve()
    resolved_object = (
        object_path.resolve()
        if object_path.is_absolute()
        else (build_root / object_path).resolve()
    )
    try:
        ninja_object = resolved_object.relative_to(build_root).as_posix()
    except ValueError as error:
        raise CampaignRunError("compilation object is outside the Ninja build root") from error
    try:
        output = subprocess.run(
            ["ninja", "-C", str(build_root), "-t", "deps", ninja_object],
            check=True, capture_output=True, text=True,
        ).stdout
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect compilation dependency inputs: {error}") from error
    paths = []
    for line in output.splitlines()[1:]:
        if not line.startswith("    "):
            continue
        path = Path(line.strip())
        paths.append(path.resolve() if path.is_absolute() else (build_root / path).resolve())
    if not paths:
        raise CampaignRunError("compilation dependency input set is empty")
    return paths


def verify_dependency_usage_attested(
    *,
    build: dict[str, Any],
    compilation_inputs: list[Path],
    link_argv: list[str],
    linked_libraries: Sequence[Path] = (),
    project_roots: Sequence[Path] = (),
    link_working_directory: Path | None = None,
) -> list[str]:
    """Reject every consumed non-project input absent from exact provenance."""
    roots = _dependency_roots(build)
    dependency_inputs = {
        (roots[item["root_id"]] / item["path"]).resolve()
        for item in build["dependency_provenance"]["identity_files"]
        if item["kind"] in {"header", "library"}
    }
    toolchain_inputs: set[Path] = set()
    for compiler in build["toolchain_provenance"]["compilers"].values():
        toolchain_inputs.update(
            Path(compiler[key]).resolve()
            for key in ("invoked_path", "resolved_path")
        )
        for group in ("configuration_files", "support_files"):
            toolchain_inputs.update(
                Path(item["absolute_path"]).resolve() for item in compiler[group]
            )
    attested = dependency_inputs | toolchain_inputs
    project = [path.resolve() for path in project_roots]
    consumed: set[Path] = set()

    def record(path: Path) -> None:
        resolved = path.resolve()
        if any(resolved.is_relative_to(root) for root in project):
            return
        if resolved not in attested:
            raise CampaignRunError(
                f"unattested dependency/toolchain input was consumed: {resolved}"
            )
        consumed.add(resolved)

    for path in compilation_inputs:
        record(path)

    working_directory = (
        Path.cwd().resolve()
        if link_working_directory is None
        else link_working_directory.resolve()
    )

    def link_directory(value: str) -> Path:
        path = Path(value)
        return path.resolve() if path.is_absolute() else (working_directory / path).resolve()

    search_directories: list[Path] = []
    link_tokens = list(link_argv[1:])
    toolchain_environment = build["toolchain_provenance"]["environment"]
    for name, value in toolchain_environment.items():
        if name.startswith("NIX_LDFLAGS"):
            link_tokens.extend(shlex.split(value))
    index = 0
    while index < len(link_tokens):
        token = link_tokens[index]
        if token == "-L" and index + 1 < len(link_tokens):
            search_directories.append(link_directory(link_tokens[index + 1]))
            index += 2
            continue
        if token.startswith("-L") and len(token) > 2:
            search_directories.append(link_directory(token[2:]))
        index += 1

    for token in link_argv:
        if token.startswith("-"):
            continue
        path = Path(token)
        candidate = path if path.is_absolute() else working_directory / path
        if candidate.is_file() and (
            candidate.suffix in {".a", ".so", ".dylib", ".tbd"}
            or ".so." in candidate.name
        ):
            record(candidate)

    system_libraries = {"c", "c++", "dl", "gcc_s", "m", "pthread", "rt", "stdc++", "System"}
    for token in link_tokens:
        if not token.startswith("-l") or len(token) <= 2:
            continue
        name = token[2:]
        if name in {"omp", "gomp"}:
            continue
        resolved_library = next(
            (
                candidate
                for directory in search_directories
                for candidate in (
                    directory / f"lib{name}.dylib",
                    directory / f"lib{name}.so",
                    directory / f"lib{name}.a",
                )
                if candidate.is_file()
            ),
            None,
        )
        if resolved_library is None:
            if name in system_libraries:
                continue
            raise CampaignRunError(f"cannot resolve linked library input: {token}")
        record(resolved_library)
    for library in linked_libraries:
        resolved = library.resolve()
        if resolved.is_relative_to(Path("/usr/lib")) or resolved.is_relative_to(
            Path("/System/Library")
        ) or resolved.is_relative_to(Path("/lib")):
            continue
        record(resolved)
    return sorted(str(path) for path in consumed)


def _package_identity(
    configuration_id: str,
    build_root: Path,
    source_build: Path,
    install_root: Path,
) -> list[tuple[str, Path]]:
    if configuration_id == "baseline":
        installed = sorted(item for item in install_root.rglob("*") if item.is_file())
        return [
            *[
                (f"install/{item.relative_to(install_root).as_posix()}", item)
                for item in installed
            ],
            ("source-build/CMakeCache.txt", source_build / "CMakeCache.txt"),
            (
                "source-build/compile_commands.json",
                source_build / "compile_commands.json",
            ),
            ("adapter-build/CMakeCache.txt", build_root / "CMakeCache.txt"),
            (
                "adapter-build/compile_commands.json",
                build_root / "compile_commands.json",
            ),
        ]
    return [
        ("build/CMakeCache.txt", build_root / "CMakeCache.txt"),
        ("build/compile_commands.json", build_root / "compile_commands.json"),
        ("build/quest_qsvtConfig.cmake", build_root / "quest_qsvtConfig.cmake"),
        (
            "build/quest_qsvtConfigVersion.cmake",
            build_root / "quest_qsvtConfigVersion.cmake",
        ),
    ]


def _identity_sha256(identity: list[tuple[str, Path]]) -> str:
    digest = hashlib.sha256()
    labels: set[str] = set()
    for label, path in sorted(identity, key=lambda item: item[0]):
        pure = Path(label)
        if pure.is_absolute() or ".." in pure.parts or label in labels:
            raise CampaignRunError(f"invalid package identity label: {label}")
        labels.add(label)
        if not path.is_file():
            raise CampaignRunError(f"package identity file is missing: {path}")
        digest.update(label.encode())
        digest.update(b"\0")
        digest.update(path.read_bytes())
    if not labels:
        raise CampaignRunError("package identity is empty")
    return digest.hexdigest()


def configure_build(
    context: BuildContext,
    *,
    build_directory: str | Path,
    adapter_source: str | Path | None = None,
    baseline_install_prefix: str | Path | None = None,
    build_stamp: str | Path | None = None,
    dry_run: bool = False,
    host_inspector: Callable[[], dict[str, Any]] = inspect_live_host,
    dependency_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_dependency_provenance,
    toolchain_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_toolchain_provenance,
    inherited_environment: dict[str, str] | None = None,
) -> int:
    """Configure and compile exactly one manifest configuration."""

    build_root = Path(build_directory).resolve()
    configuration_id = context.configuration["id"]
    adapter_root = (
        Path(adapter_source).resolve()
        if adapter_source is not None
        else build_root.parent / f"{build_root.name}-adapter-source"
    )
    install_root = (
        Path(baseline_install_prefix).resolve()
        if baseline_install_prefix is not None
        else build_root.parent / f"{build_root.name}-install"
    )
    source_build = build_root.parent / f"{build_root.name}-source"
    materialized_source = build_root.parent / f"{build_root.name}-materialized-source"
    commands = build_configuration_commands(
        context,
        build_directory=build_root,
        adapter_source=adapter_root,
        baseline_install_prefix=install_root,
    )
    if dry_run:
        for command in commands:
            print(" ".join(command))
        return 0
    if build_stamp is None:
        raise CampaignRunError("configure requires --build-stamp")
    live_environment = (
        dict(os.environ) if inherited_environment is None else inherited_environment
    )
    provenance = context.configuration["provenance"]
    _verify_host_toolchain_environment(
        host=provenance["host"],
        build=provenance["build"],
        host_inspector=host_inspector,
        dependency_inspector=dependency_inspector,
        toolchain_inspector=toolchain_inspector,
        inherited_environment=live_environment,
    )
    if configuration_id == "baseline":
        require_fresh_baseline_directories(
            build_directory=build_root,
            adapter_source=adapter_root,
            install_prefix=install_root,
            source_build=source_build,
            materialized_source=materialized_source,
        )
        materialize_baseline_adapter(context.method_source, adapter_root)
        materialize_baseline_source_overlay(
            pristine_source=context.implementation_source,
            method_source=context.method_source,
            destination=materialized_source,
            overlay=provenance["method"]["baseline_build_overlay"],
        )
    else:
        require_fresh_candidate_directory(build_root)
    for command in commands:
        _verify_host_toolchain_environment(
            host=provenance["host"],
            build=provenance["build"],
            host_inspector=host_inspector,
            dependency_inspector=dependency_inspector,
            toolchain_inspector=toolchain_inspector,
            inherited_environment=live_environment,
        )
        completed = subprocess.run(
            command,
            check=False,
            env=campaign_environment(
                live_environment,
                None,
                provenance["build"]["toolchain_provenance"]["environment"],
            ),
        )
        if completed.returncode != 0:
            return completed.returncode
        if configuration_id == "baseline":
            verify_baseline_source_overlay(
                pristine_source=context.implementation_source,
                materialized_source=materialized_source,
                overlay=provenance["method"]["baseline_build_overlay"],
            )
        _verify_host_toolchain_environment(
            host=provenance["host"],
            build=provenance["build"],
            host_inspector=host_inspector,
            dependency_inspector=dependency_inspector,
            toolchain_inspector=toolchain_inspector,
            inherited_environment=live_environment,
        )
    _require_clean_commit(
        context.implementation_source,
        context.configuration["implementation"]["git_commit"],
        "implementation",
    )
    _require_clean_commit(
        context.method_source,
        context.manifest["source_commits"]["candidate"],
        "method harness",
    )
    executable = (
        build_root / "nlft_bench_harness_0_3"
        if configuration_id == "baseline"
        else build_root / "test" / "qsp_tools" / "nlft_bench_harness"
    )
    compiler = Path(
        context.configuration["provenance"]["compiler"]["cxx_executable"]
    ).resolve()
    c_compiler = Path(
        context.configuration["provenance"]["compiler"]["c_executable"]
    ).resolve()
    compiler_identity = {
        key: context.configuration["provenance"]["compiler"][key]
        for key in ("id", "version", "target")
    }
    release_flags = context.configuration["provenance"]["build"]["release_flags"]
    openmp_enabled = context.configuration["provenance"]["build"]["openmp_enabled"]
    publish_build_stamp(
        destination=build_stamp,
        configuration_id=configuration_id,
        manifest_sha256=_sha256_file(context.manifest_path),
        build_identity_sha256=build_identity_sha256(
            context.manifest, context.configuration
        ),
        implementation_commit=context.configuration["implementation"]["git_commit"],
        method_commit=context.manifest["source_commits"]["candidate"],
        harness_source_sha256=context.configuration["provenance"]["method"][
            "harness_source_sha256"
        ],
        executable=executable,
        build_directory=build_root,
        baseline_install_prefix=(
            install_root if configuration_id == "baseline" else None
        ),
        expected_release_flags=release_flags,
        openmp_enabled=openmp_enabled,
        compiler=compiler,
        c_compiler=c_compiler,
        expected_compiler_identity=compiler_identity,
        build_provenance=context.configuration["provenance"]["build"],
        expected_openmp_runtime=context.configuration["provenance"]["runtime"][
            "openmp_runtime"
        ],
        dependency_inspector=dependency_inspector,
        toolchain_inspector=toolchain_inspector,
        baseline_pristine_source=(
            context.implementation_source if configuration_id == "baseline" else None
        ),
        baseline_materialized_source=(
            materialized_source if configuration_id == "baseline" else None
        ),
        baseline_overlay=(
            provenance["method"]["baseline_build_overlay"]
            if configuration_id == "baseline"
            else None
        ),
    )
    _verify_host_toolchain_environment(
        host=provenance["host"],
        build=provenance["build"],
        host_inspector=host_inspector,
        dependency_inspector=dependency_inspector,
        toolchain_inspector=toolchain_inspector,
        inherited_environment=live_environment,
    )
    return 0


def load_run_context(
    *,
    manifest_path: str | Path,
    configuration_id: str,
    implementation_source: str | Path,
    method_source: str | Path,
    harness: str | Path,
    build_directory: str | Path,
    baseline_install_prefix: str | Path | None,
    build_stamp: str | Path,
    compile_contract_index: str | Path,
    output: str | Path,
    host_inspector: Callable[[], dict[str, Any]] = inspect_live_host,
    dependency_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_dependency_provenance,
    toolchain_inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_toolchain_provenance,
    inherited_environment: dict[str, str] | None = None,
    snapshot_inspector: Callable[..., dict[str, Any]] = inspect_qsvt_paper_snapshot,
    canonical_corpus_expected: dict[str, Any] = CANONICAL_CORPUS,
) -> RunContext:
    (
        inspected_manifest_file,
        inspected_manifest,
        corpus_path,
        snapshot,
        inspected_manifest_sha256,
    ) = _inspect_run_snapshot(manifest_path, snapshot_inspector)
    build_context = load_build_context(
        manifest_path=manifest_path,
        configuration_id=configuration_id,
        implementation_source=implementation_source,
        method_source=method_source,
    )
    manifest_file = build_context.manifest_path
    manifest = build_context.manifest
    configuration = build_context.configuration
    if (
        manifest_file != inspected_manifest_file
        or manifest != inspected_manifest
        or _sha256_file(manifest_file) != inspected_manifest_sha256
    ):
        raise CampaignRunError("campaign manifest changed during context validation")
    verify_live_host(configuration["provenance"]["host"], host_inspector)
    verify_dependency_provenance(
        configuration["provenance"]["build"], dependency_inspector
    )
    verify_toolchain_provenance(
        configuration["provenance"]["build"], toolchain_inspector
    )

    build_root = Path(build_directory).resolve()
    install_root = (
        Path(baseline_install_prefix).resolve()
        if baseline_install_prefix is not None
        else build_root.parent / f"{build_root.name}-install"
    )
    executable = Path(harness).resolve()
    expected_executable = (
        build_root / "nlft_bench_harness_0_3"
        if configuration_id == "baseline"
        else build_root / "test" / "qsp_tools" / "nlft_bench_harness"
    ).resolve()
    if executable != expected_executable:
        raise CampaignRunError(
            f"harness path disagrees with build directory: {executable}"
        )
    if not executable.is_file() or not os.access(executable, os.X_OK):
        raise CampaignRunError(f"harness is not executable: {executable}")
    stamp_path = Path(build_stamp).resolve()
    contract_index_path = Path(compile_contract_index).resolve()
    compiler = Path(configuration["provenance"]["compiler"]["cxx_executable"])
    c_compiler = Path(configuration["provenance"]["compiler"]["c_executable"])
    compiler_identity = {
        key: configuration["provenance"]["compiler"][key]
        for key in ("id", "version", "target")
    }
    manifest_sha = _sha256_file(manifest_file)
    identity = build_identity_sha256(manifest, configuration)
    verify_build_stamp(
        stamp_path,
        configuration_id=configuration_id,
        executable=executable,
        compiler=compiler,
        c_compiler=c_compiler,
        expected_compiler_identity=compiler_identity,
        compiler_identity_inspector=_compiler_identity,
        compiler_configuration_discoverer=_compiler_configuration_files,
        build_directory=build_root,
        baseline_install_prefix=(install_root if configuration_id == "baseline" else None),
        build_provenance=configuration["provenance"]["build"],
        manifest_sha256=manifest_sha,
        build_identity_sha256=identity,
        expected_release_flags=configuration["provenance"]["build"]["release_flags"],
        openmp_enabled=configuration["provenance"]["build"]["openmp_enabled"],
        expected_openmp_runtime=configuration["provenance"]["runtime"][
            "openmp_runtime"
        ],
        dependency_inspector=dependency_inspector,
        toolchain_inspector=toolchain_inspector,
        expected_baseline_overlay=(
            configuration["provenance"]["method"]["baseline_build_overlay"]
            if configuration_id == "baseline"
            else None
        ),
    )
    verify_compile_contract_index(
        index_path=contract_index_path,
        manifest_path=manifest_file,
        configuration_id=configuration_id,
        build_location=BuildLocation(
            stamp_path=stamp_path,
            build_directory=build_root,
            executable=executable,
            baseline_install_prefix=(
                install_root if configuration_id == "baseline" else None
            ),
        ),
    )
    corpus_document = _load_object(corpus_path, "corpus")
    validate_canonical_corpus_contract(
        corpus_document,
        sha256=_sha256_file(corpus_path),
        byte_count=corpus_path.stat().st_size,
        expected=canonical_corpus_expected,
    )
    snapshot = snapshot_inspector(
        manifest["corpus"]["snapshot"]["repository_root"],
        corpus_path=corpus_path,
        expected_commit=QSVT_PAPER_COMMIT,
    )
    if snapshot != manifest["corpus"]["snapshot"]:
        raise CampaignRunError("qsvt-paper snapshot changed during context validation")
    requested = configuration["requested_threads"]
    environment = campaign_environment(
        dict(os.environ) if inherited_environment is None else inherited_environment,
        requested,
        configuration["provenance"]["build"]["toolchain_provenance"]["environment"],
    )
    verify_campaign_environment(environment, requested)

    return RunContext(
        manifest_path=manifest_file,
        manifest=manifest,
        configuration=configuration,
        corpus_path=corpus_path,
        harness=executable,
        build_directory=build_root,
        baseline_install_prefix=(install_root if configuration_id == "baseline" else None),
        build_stamp=stamp_path,
        build_stamp_sha256=_sha256_file(stamp_path),
        compile_contract_index=contract_index_path,
        compile_contract_index_sha256=_sha256_file(contract_index_path),
        output=Path(output).resolve(),
        environment=environment,
        qsvt_paper_snapshot=snapshot,
    )


def build_harness_command(
    context: RunContext,
    *,
    case_id: str | None = None,
    scope: str | None = None,
    output: str | Path | None = None,
    dry_run: bool = False,
) -> list[str]:
    configuration = context.configuration
    manifest = context.manifest
    command = [
        str(context.harness),
        "--corpus",
        str(context.corpus_path),
        "--corpus-record-path",
        manifest["corpus"]["path"],
        "--output",
        str(Path(output).resolve() if output is not None else context.output),
        "--run-id",
        configuration["run_id"],
        "--implementation",
        configuration["id"],
        "--git-commit",
        configuration["implementation"]["git_commit"],
        "--provenance-sha256",
        configuration["provenance_sha256"],
        "--build-stamp-sha256",
        context.build_stamp_sha256,
        "--corpus-sha256",
        manifest["corpus"]["sha256"],
    ]
    requested = configuration["requested_threads"]
    if requested is not None:
        command.extend(["--requested-threads", str(requested)])
    if case_id is not None:
        command.extend(["--case-id", case_id])
    if scope is not None:
        command.extend(["--scope", scope])
    if dry_run:
        command.append("--dry-run")
    return command


def _existing_keys(context: RunContext) -> set[tuple[str, str, str]]:
    if not context.output.exists():
        return set()
    try:
        campaign = contract.load_campaign(
            context.manifest_path,
            context.output,
            allow_partial=True,
            compile_contract_index_path=context.compile_contract_index,
        )
    except contract.ValidationError as error:
        raise CampaignRunError(f"existing output is invalid: {error}") from error
    selected = [
        row
        for row in campaign.rows
        if row["implementation"]["label"] == context.configuration["id"]
    ]
    if any(row["build_stamp_sha256"] != context.build_stamp_sha256 for row in selected):
        raise CampaignRunError("existing output uses a different build stamp")
    return {
        (row["implementation"]["label"], row["case_id"], row["scope"])
        for row in campaign.rows
    }


def missing_result_keys(
    manifest: dict[str, Any],
    *,
    configuration_id: str,
    existing: set[tuple[str, str, str]],
    case_id: str | None = None,
    scope: str | None = None,
) -> list[tuple[str, str, str]]:
    """Return missing selected keys in canonical corpus/scope order."""

    known_cases = {item["case_id"] for item in manifest["cases"]}
    if case_id is not None and case_id not in known_cases:
        raise CampaignRunError(f"unknown case_id: {case_id}")
    if scope is not None and scope not in contract.SCOPES:
        raise CampaignRunError(f"unknown scope: {scope}")
    selected_cases = [
        item["case_id"]
        for item in manifest["cases"]
        if case_id is None or item["case_id"] == case_id
    ]
    selected_scopes = [item for item in contract.SCOPES if scope is None or item == scope]
    return [
        (configuration_id, selected_case, selected_scope)
        for selected_case in selected_cases
        for selected_scope in selected_scopes
        if (configuration_id, selected_case, selected_scope) not in existing
    ]


def merge_result_delta(
    *,
    manifest_path: str | Path,
    output: str | Path,
    delta: str | Path,
    compile_contract_index: str | Path,
    expected_key: tuple[str, str, str],
    expected_build_stamp_sha256: str,
    before_publish: Callable[[], None],
) -> None:
    """Atomically append one validated unique campaign row."""

    manifest_file = Path(manifest_path).resolve()
    destination = Path(output).resolve()
    delta_path = Path(delta).resolve()
    try:
        delta_campaign = contract.load_campaign(
            manifest_file,
            delta_path,
            allow_partial=True,
            compile_contract_index_path=compile_contract_index,
        )
    except contract.ValidationError as error:
        raise CampaignRunError(f"result delta is invalid: {error}") from error
    if len(delta_campaign.rows) != 1:
        raise CampaignRunError("result delta must contain exactly one row")
    row = delta_campaign.rows[0]
    actual_key = (row["implementation"]["label"], row["case_id"], row["scope"])
    if actual_key != expected_key:
        raise CampaignRunError(
            f"result delta key mismatch: expected={expected_key} actual={actual_key}"
        )
    if row["build_stamp_sha256"] != expected_build_stamp_sha256:
        raise CampaignRunError("result delta build stamp mismatch")
    existing_bytes = destination.read_bytes() if destination.exists() else b""
    delta_bytes = delta_path.read_bytes()
    separator = b"\n" if existing_bytes and not existing_bytes.endswith(b"\n") else b""
    merged = existing_bytes + separator + delta_bytes
    temporary_name: str | None = None
    try:
        destination.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(
            mode="wb",
            dir=destination.parent,
            prefix=f".{destination.name}.",
            suffix=".tmp",
            delete=False,
        ) as temporary:
            temporary_name = temporary.name
            temporary.write(merged)
            temporary.flush()
            os.fsync(temporary.fileno())
        try:
            contract.load_campaign(
                manifest_file,
                temporary_name,
                allow_partial=True,
                compile_contract_index_path=compile_contract_index,
            )
        except contract.ValidationError as error:
            raise CampaignRunError(f"merged output is invalid: {error}") from error
        before_publish()
        os.replace(temporary_name, destination)
        temporary_name = None
        directory = os.open(destination.parent, os.O_RDONLY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
    except (OSError, CampaignRunError) as error:
        if temporary_name is not None:
            Path(temporary_name).unlink(missing_ok=True)
        if isinstance(error, CampaignRunError):
            raise
        raise CampaignRunError(f"cannot merge result delta: {error}") from error


def _verify_context_build(context: RunContext) -> None:
    verify_live_host(context.configuration["provenance"]["host"])
    build = context.configuration["provenance"]["build"]
    campaign_environment(
        dict(os.environ), None, build["toolchain_provenance"]["environment"]
    )
    verify_campaign_environment(
        context.environment, context.configuration["requested_threads"]
    )
    verify_dependency_provenance(build)
    verify_toolchain_provenance(build)
    verify_build_stamp(
        context.build_stamp,
        configuration_id=context.configuration["id"],
        executable=context.harness,
        compiler=Path(
            context.configuration["provenance"]["compiler"]["cxx_executable"]
        ),
        c_compiler=Path(
            context.configuration["provenance"]["compiler"]["c_executable"]
        ),
        expected_compiler_identity={
            key: context.configuration["provenance"]["compiler"][key]
            for key in ("id", "version", "target")
        },
        compiler_identity_inspector=_compiler_identity,
        compiler_configuration_discoverer=_compiler_configuration_files,
        build_directory=context.build_directory,
        baseline_install_prefix=context.baseline_install_prefix,
        build_provenance=build,
        manifest_sha256=_sha256_file(context.manifest_path),
        build_identity_sha256=build_identity_sha256(
            context.manifest, context.configuration
        ),
        expected_release_flags=context.configuration["provenance"]["build"][
            "release_flags"
        ],
        openmp_enabled=context.configuration["provenance"]["build"][
            "openmp_enabled"
        ],
        expected_openmp_runtime=context.configuration["provenance"]["runtime"][
            "openmp_runtime"
        ],
        expected_baseline_overlay=(
            context.configuration["provenance"]["method"][
                "baseline_build_overlay"
            ]
            if context.configuration["id"] == "baseline"
            else None
        ),
    )
    if _sha256_file(context.build_stamp) != context.build_stamp_sha256:
        raise CampaignRunError("build stamp changed after context validation")
    verify_compile_contract_index(
        index_path=context.compile_contract_index,
        manifest_path=context.manifest_path,
        configuration_id=context.configuration["id"],
        build_location=BuildLocation(
            stamp_path=context.build_stamp,
            build_directory=context.build_directory,
            executable=context.harness,
            baseline_install_prefix=context.baseline_install_prefix,
        ),
    )
    if (
        _sha256_file(context.compile_contract_index)
        != context.compile_contract_index_sha256
    ):
        raise CampaignRunError("compile-contract index changed after validation")


def _verify_campaign_inputs(context: RunContext) -> None:
    resolved_corpus = _snapshot_corpus_path(context.manifest["corpus"])
    if resolved_corpus != context.corpus_path:
        raise CampaignRunError("campaign corpus path changed after context validation")
    corpus_document = _load_object(context.corpus_path, "corpus")
    validate_canonical_corpus_contract(
        corpus_document,
        sha256=_sha256_file(context.corpus_path),
        byte_count=context.corpus_path.stat().st_size,
    )
    snapshot = inspect_qsvt_paper_snapshot(
        context.qsvt_paper_snapshot["repository_root"],
        corpus_path=context.corpus_path,
        expected_commit=QSVT_PAPER_COMMIT,
    )
    if snapshot != context.qsvt_paper_snapshot:
        raise CampaignRunError("qsvt-paper snapshot changed during campaign")


def run_configuration(
    context: RunContext,
    *,
    case_id: str | None = None,
    scope: str | None = None,
    dry_run: bool = False,
) -> int:
    _verify_campaign_inputs(context)
    _verify_context_build(context)
    if dry_run:
        command = build_harness_command(
            context, case_id=case_id, scope=scope, dry_run=True
        )
        print(" ".join(command))
        result = subprocess.run(command, env=context.environment, check=False).returncode
        _verify_campaign_inputs(context)
        return result

    existing = _existing_keys(context)
    missing = missing_result_keys(
        context.manifest,
        configuration_id=context.configuration["id"],
        existing=existing,
        case_id=case_id,
        scope=scope,
    )
    if not missing:
        _verify_campaign_inputs(context)
        return 0

    def verify_before_publish() -> None:
        _verify_context_build(context)
        _verify_campaign_inputs(context)

    context.output.parent.mkdir(parents=True, exist_ok=True)
    for key in missing:
        _verify_campaign_inputs(context)
        _verify_context_build(context)
        delta_name: str | None = None
        try:
            with tempfile.NamedTemporaryFile(
                mode="wb",
                dir=context.output.parent,
                prefix=f".{context.output.name}.delta.",
                suffix=".jsonl",
                delete=False,
            ) as delta:
                delta_name = delta.name
            delta_path = Path(delta_name)
            command = build_harness_command(
                context,
                case_id=key[1],
                scope=key[2],
                output=delta_path,
            )
            completed = subprocess.run(command, env=context.environment, check=False)
            if completed.returncode != 0:
                _verify_campaign_inputs(context)
                return completed.returncode
            merge_result_delta(
                manifest_path=context.manifest_path,
                output=context.output,
                delta=delta_path,
                compile_contract_index=context.compile_contract_index,
                expected_key=key,
                expected_build_stamp_sha256=context.build_stamp_sha256,
                before_publish=verify_before_publish,
            )
        finally:
            if delta_name is not None:
                Path(delta_name).unlink(missing_ok=True)
    _verify_context_build(context)
    _verify_campaign_inputs(context)
    return 0


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="operation", required=True)
    context_parser = subparsers.add_parser(
        "context", help="derive and validate live campaign provenance"
    )
    context_parser.add_argument("--campaign-id", required=True)
    context_parser.add_argument("--candidate-source", type=Path, required=True)
    context_parser.add_argument("--c-compiler", type=Path, required=True)
    context_parser.add_argument("--cxx-compiler", type=Path, required=True)
    context_parser.add_argument(
        "--dependency-prefix", action="append", required=True, metavar="ID=PATH"
    )
    context_parser.add_argument(
        "--dependency-identity", action="append", required=True,
        metavar="ROOT=KIND:RELATIVE_PATH",
    )
    context_parser.add_argument(
        "--toolchain-env", action="append", default=[], metavar="NAME=VALUE"
    )
    context_parser.add_argument("--c-compiler-support", action="append", type=Path, default=[])
    context_parser.add_argument("--cxx-compiler-support", action="append", type=Path, default=[])
    context_parser.add_argument("--openmp-runtime", type=Path, required=True)
    context_parser.add_argument(
        "--configure-release-flag", action="append", required=True
    )
    context_parser.add_argument("--release-flag", action="append", required=True)
    context_parser.add_argument("--output", type=Path, required=True)

    materialize = subparsers.add_parser(
        "materialize", help="derive and validate a complete campaign manifest"
    )
    materialize.add_argument("--corpus", type=Path, required=True)
    materialize.add_argument("--corpus-record-path", required=True)
    materialize.add_argument("--context", type=Path, required=True)
    materialize.add_argument("--method-source", type=Path, required=True)
    materialize.add_argument(
        "--qsvt-paper-repository", type=Path, required=True
    )
    materialize.add_argument("--output", type=Path, required=True)

    configure = subparsers.add_parser(
        "configure", help="configure and build one manifest-pinned harness"
    )
    configure.add_argument("--manifest", type=Path, required=True)
    configure.add_argument("--configuration", required=True)
    configure.add_argument("--implementation-source", type=Path, required=True)
    configure.add_argument("--method-source", type=Path, required=True)
    configure.add_argument("--build-dir", type=Path, required=True)
    configure.add_argument("--adapter-source", type=Path)
    configure.add_argument("--baseline-install-prefix", type=Path)
    configure.add_argument("--build-stamp", type=Path, required=True)
    configure.add_argument("--dry-run", action="store_true")

    preflight = subparsers.add_parser(
        "preflight", help="bind all seven normalized compile/link contracts"
    )
    preflight.add_argument("--manifest", type=Path, required=True)
    preflight.add_argument(
        "--stamp",
        action="append",
        required=True,
        metavar="CONFIGURATION=PATH",
    )
    preflight.add_argument(
        "--build-dir",
        action="append",
        required=True,
        metavar="CONFIGURATION=PATH",
    )
    preflight.add_argument(
        "--baseline-install-prefix", type=Path, required=True
    )
    preflight.add_argument("--output", type=Path, required=True)

    run = subparsers.add_parser(
        "run", help="execute one manifest configuration into one JSONL"
    )
    run.add_argument("--manifest", type=Path, required=True)
    run.add_argument("--configuration", required=True)
    run.add_argument("--implementation-source", type=Path, required=True)
    run.add_argument("--method-source", type=Path, required=True)
    run.add_argument("--harness", type=Path, required=True)
    run.add_argument("--build-dir", type=Path, required=True)
    run.add_argument("--baseline-install-prefix", type=Path)
    run.add_argument("--build-stamp", type=Path, required=True)
    run.add_argument("--compile-contract-index", type=Path, required=True)
    run.add_argument("--output", type=Path, required=True)
    run.add_argument("--case-id")
    run.add_argument("--scope", choices=contract.SCOPES)
    run.add_argument("--dry-run", action="store_true")
    return parser


def main(argv: list[str] | None = None) -> int:
    arguments = _parser().parse_args(argv)
    try:
        if arguments.operation == "context":
            dependency_roots: list[tuple[str, Path]] = []
            for item in arguments.dependency_prefix:
                root_id, separator, path = item.partition("=")
                if not separator or not root_id or not path:
                    raise CampaignRunError("--dependency-prefix must be ID=PATH")
                dependency_roots.append((root_id, Path(path)))
            identity_files: list[tuple[str, str, str]] = []
            for item in arguments.dependency_identity:
                root_id, separator, remainder = item.partition("=")
                kind, kind_separator, relative = remainder.partition(":")
                if not separator or not kind_separator or not root_id or not relative:
                    raise CampaignRunError(
                        "--dependency-identity must be ROOT=KIND:RELATIVE_PATH"
                    )
                identity_files.append((root_id, kind, relative))
            toolchain_environment: dict[str, str] = {}
            for item in arguments.toolchain_env:
                name, separator, value = item.partition("=")
                if not separator or not name or name in toolchain_environment:
                    raise CampaignRunError("--toolchain-env must be unique NAME=VALUE")
                toolchain_environment[name] = value
            materialize_provenance_context(
                campaign_id=arguments.campaign_id,
                candidate_source=arguments.candidate_source,
                c_executable=arguments.c_compiler,
                cxx_executable=arguments.cxx_compiler,
                dependency_roots=dependency_roots,
                dependency_identity_files=identity_files,
                toolchain_environment=toolchain_environment,
                compiler_support_files={
                    "c": arguments.c_compiler_support,
                    "cxx": arguments.cxx_compiler_support,
                },
                openmp_runtime_library=arguments.openmp_runtime,
                configure_release_flags=arguments.configure_release_flag,
                release_flags=arguments.release_flag,
                output=arguments.output,
            )
            return 0
        if arguments.operation == "materialize":
            materialize_manifest(
                corpus_path=arguments.corpus,
                corpus_record_path=arguments.corpus_record_path,
                context_path=arguments.context,
                method_source=arguments.method_source,
                output=arguments.output,
                qsvt_paper_repository=arguments.qsvt_paper_repository,
            )
            return 0
        if arguments.operation == "configure":
            context = load_build_context(
                manifest_path=arguments.manifest,
                configuration_id=arguments.configuration,
                implementation_source=arguments.implementation_source,
                method_source=arguments.method_source,
            )
            return configure_build(
                context,
                build_directory=arguments.build_dir,
                adapter_source=arguments.adapter_source,
                baseline_install_prefix=arguments.baseline_install_prefix,
                build_stamp=arguments.build_stamp,
                dry_run=arguments.dry_run,
            )
        if arguments.operation == "preflight":
            stamp_paths: dict[str, Path] = {}
            for item in arguments.stamp:
                configuration_id, separator, raw_path = item.partition("=")
                if not separator or not configuration_id or not raw_path:
                    raise CampaignRunError(
                        "--stamp must use CONFIGURATION=PATH"
                    )
                if configuration_id in stamp_paths:
                    raise CampaignRunError(
                        f"duplicate --stamp configuration: {configuration_id}"
                    )
                stamp_paths[configuration_id] = Path(raw_path)
            build_directories: dict[str, Path] = {}
            for item in arguments.build_dir:
                configuration_id, separator, raw_path = item.partition("=")
                if not separator or not configuration_id or not raw_path:
                    raise CampaignRunError(
                        "--build-dir must use CONFIGURATION=PATH"
                    )
                if configuration_id in build_directories:
                    raise CampaignRunError(
                        f"duplicate --build-dir configuration: {configuration_id}"
                    )
                build_directories[configuration_id] = Path(raw_path)
            if set(build_directories) != set(stamp_paths):
                raise CampaignRunError(
                    "--stamp and --build-dir configuration sets differ"
                )
            build_locations = {}
            for configuration_id, build_directory in build_directories.items():
                build_root = build_directory.resolve()
                executable = (
                    build_root / "nlft_bench_harness_0_3"
                    if configuration_id == "baseline"
                    else build_root
                    / "test"
                    / "qsp_tools"
                    / "nlft_bench_harness"
                )
                build_locations[configuration_id] = BuildLocation(
                    stamp_path=stamp_paths[configuration_id].resolve(),
                    build_directory=build_root,
                    executable=executable,
                    baseline_install_prefix=(
                        arguments.baseline_install_prefix.resolve()
                        if configuration_id == "baseline"
                        else None
                    ),
                )
            publish_compile_contract_index(
                manifest_path=arguments.manifest,
                build_locations=build_locations,
                destination=arguments.output,
            )
            return 0
        context = load_run_context(
            manifest_path=arguments.manifest,
            configuration_id=arguments.configuration,
            implementation_source=arguments.implementation_source,
            method_source=arguments.method_source,
            harness=arguments.harness,
            build_directory=arguments.build_dir,
            baseline_install_prefix=arguments.baseline_install_prefix,
            build_stamp=arguments.build_stamp,
            compile_contract_index=arguments.compile_contract_index,
            output=arguments.output,
        )
        return run_configuration(
            context,
            case_id=arguments.case_id,
            scope=arguments.scope,
            dry_run=arguments.dry_run,
        )
    except CampaignRunError as error:
        print(f"campaign runner: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
