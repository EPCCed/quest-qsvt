#!/usr/bin/env python3
"""Fail-closed validation for the NLFT OpenMP campaign schema 0.4.0."""

from __future__ import annotations

import hashlib
import json
import math
import re
import statistics
from collections.abc import Collection
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Iterable


SCHEMA_VERSION = "0.4.0"
FULL_CASE_COUNT = 62
BASELINE_COMMIT = "37b5f974a77dceefb53f5c5f60cbc1fef13e21a3"
SCOPES = (
    "inverse_only",
    "completion_inverse",
    "validated_roundtrip",
    "solver",
)
TIMING_SCOPE_DEFINITIONS = {
    "inverse_only": "inverse NLFT only; Weiss setup is outside the timer",
    "completion_inverse": "Weiss completion plus inverse NLFT",
    "validated_roundtrip": (
        "completion, inverse, forward reconstruction, and validation"
    ),
    "solver": "public phase/control synthesis",
}
CORRECTNESS_TOLERANCES = {
    "completion_error_l2": 1.0e-8,
    "inlft_error_l2": 1.0e-8,
    "inlft_error_linf": 1.0e-8,
    "solver_response_linf": 5.0e-8,
}
CONFIGURATIONS = (
    ("baseline", False, None),
    ("candidate_openmp_off", False, None),
    ("candidate_openmp_1", True, 1),
    ("candidate_openmp_2", True, 2),
    ("candidate_openmp_4", True, 4),
    ("candidate_openmp_8", True, 8),
    ("candidate_openmp_11", True, 11),
)

QSVT_PAPER_SNAPSHOT_DIRECTORY = "data/benchmarks/nlft/20260302T151100Z"
QSVT_PAPER_COMMIT = "cd853f22dd815112402f2e53c0813d9b5ea94c45"
CANONICAL_CORPUS = {
    "path": f"{QSVT_PAPER_SNAPSHOT_DIRECTORY}/corpus_full.json",
    "sha256": "806b1557498debe5d409b214609ad30a74a86d529ae36045a2b3c428b9546e6d",
    "bytes": 246_388_990,
    "schema_version": "0.1.0",
    "profile": "full",
    "seed": 1337,
    "case_count": FULL_CASE_COUNT,
    "ordered_case_ids_sha256": (
        "89aec80876085a3ac5d39be049142611b5e2ac018b9de44f003fc2bf857a5c4e"
    ),
}
QSVT_PAPER_TRACKED_REFERENCES = (
    {
        "path": f"{QSVT_PAPER_SNAPSHOT_DIRECTORY}/cpp_results.jsonl",
        "sha256": "7300b0da95d9a6b6e8a453658fca32ac585dfb74d083d16932b1067138225e7d",
        "bytes": 61_823,
    },
    {
        "path": f"{QSVT_PAPER_SNAPSHOT_DIRECTORY}/python_results.jsonl",
        "sha256": "de046e1039cac92cd88f572f78cda41b3ec253f725cb180f1e6149f38abb8496",
        "bytes": 77_327,
    },
)
QSVT_PAPER_REPOSITORY_STATUS = (
    {
        "status": "untracked",
        "path": CANONICAL_CORPUS["path"],
        "sha256": CANONICAL_CORPUS["sha256"],
        "bytes": CANONICAL_CORPUS["bytes"],
    },
)
QSVT_PAPER_UNTRACKED_CORPUS = {
    "path": CANONICAL_CORPUS["path"],
    "sha256": CANONICAL_CORPUS["sha256"],
    "bytes": CANONICAL_CORPUS["bytes"],
    "git_tracked": False,
}

_SHA256_RE = re.compile(r"[0-9a-f]{64}\Z")
_GIT_COMMIT_RE = re.compile(r"[0-9a-f]{40,64}\Z")
_TIMESTAMP_RE = re.compile(r"\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z\Z")

_CORPUS_KEYS = {
    "path",
    "sha256",
    "bytes",
    "schema_version",
    "profile",
    "seed",
    "ordered_case_ids_sha256",
    "snapshot",
}
_ROW_CORPUS_KEYS = {
    "path",
    "sha256",
    "bytes",
    "schema_version",
    "profile",
    "seed",
}
_SNAPSHOT_KEYS = {
    "repository_root",
    "git_commit",
    "repository_dirty",
    "repository_status",
    "input_files_dirty",
    "access_mode",
    "tracked_reference_files",
    "untracked_corpus",
}
_SNAPSHOT_FILE_KEYS = {"path", "sha256", "bytes"}
_SNAPSHOT_STATUS_KEYS = {"status", "path", "sha256", "bytes"}
_UNTRACKED_CORPUS_KEYS = {"path", "sha256", "bytes", "git_tracked"}
_CORPUS_DOCUMENT_KEYS = {
    "schema_version",
    "campaign_profile",
    "seed",
    "generation_timestamp_utc",
    "cases",
}
_IMPLEMENTATION_KEYS = {"label", "git_commit", "git_dirty"}
_CASE_KEYS = {"case_id", "family", "source_basis", "degree", "solver_route"}
_RAW_CORPUS_CASE_KEYS = _CASE_KEYS - {"solver_route"}
_CONFIGURATION_KEYS = {
    "id",
    "run_id",
    "implementation",
    "openmp_available",
    "requested_threads",
    "provenance",
    "provenance_sha256",
}
_PROVENANCE_KEYS = {"host", "compiler", "build", "runtime", "method"}
_HOST_KEYS = {
    "cpu_model",
    "cpu_arch",
    "logical_cores",
    "os_name",
    "os_version",
    "kernel_version",
}
_COMPILER_KEYS = {
    "id",
    "version",
    "target",
    "c_executable",
    "cxx_executable",
}
_BUILD_KEYS = {
    "build_type",
    "configure_release_flags",
    "release_flags",
    "dependency_set_sha256",
    "cmake_generator",
    "dependency_prefixes",
    "dependency_provenance",
    "toolchain_provenance",
    "openmp_enabled",
    "openmp_cmake_flag",
}
_DEPENDENCY_PROVENANCE_KEYS = {"roots", "identity_files", "canonical_sha256"}
_DEPENDENCY_ROOT_KEYS = {"id", "absolute_path"}
_DEPENDENCY_FILE_KEYS = {"root_id", "path", "kind", "sha256"}
_TOOLCHAIN_PROVENANCE_KEYS = {
    "environment",
    "environment_sha256",
    "compilers",
    "canonical_sha256",
}
_COMPILER_INPUT_KEYS = {
    "invoked_path",
    "invoked_sha256",
    "resolved_path",
    "resolved_sha256",
    "configuration_files",
    "support_files",
}
_FILE_IDENTITY_KEYS = {"absolute_path", "sha256"}
_RUNTIME_KEYS = {"openmp_runtime", "omp_dynamic", "omp_num_threads"}
_OPENMP_RUNTIME_KEYS = {"name", "version", "absolute_path", "sha256"}
_SOURCE_COMMIT_KEYS = {"baseline", "candidate"}
_METHOD_KEYS = {
    "corpus_sha256",
    "harness_source_sha256",
    "baseline_adapter_cmake_sha256",
    "baseline_build_overlay",
    "timing_scopes",
    "timing_scopes_sha256",
    "tolerances",
    "tolerances_sha256",
}
_BASELINE_OVERLAY_KEYS = {
    "base_commit",
    "patch_path",
    "patch_sha256",
    "allowed_modified_paths",
}
_TIMING_SCOPE_KEYS = set(SCOPES)
_TOLERANCE_KEYS = {
    "completion_error_l2",
    "inlft_error_l2",
    "inlft_error_linf",
    "solver_response_linf",
}
_MANIFEST_KEYS = {
    "schema_version",
    "campaign_id",
    "corpus",
    "source_commits",
    "openmp_runtime",
    "scopes",
    "mode",
    "warmup_count",
    "sample_count",
    "configurations",
    "cases",
    "expected_invalid",
}
_ROUTE_KEYS = {
    "openmp_available",
    "requested_threads",
    "effective_max_threads",
    "task_cutoff_coefficients",
    "weiss_pointwise_cutoff",
    "weiss_residual_pair_cutoff",
    "phases",
}
_METRIC_KEYS = {
    "completion_error_l2",
    "inlft_error_l2",
    "inlft_error_linf",
    "gamma_count",
    "solver_response_linf",
}
_ROW_KEYS = {
    "schema_version",
    "run_id",
    "implementation",
    "corpus",
    "case_id",
    "family",
    "source_basis",
    "degree",
    "scope",
    "mode",
    "status",
    "error_stage",
    "duration_ns",
    "median_ns",
    "mad_ns",
    "warmup_count",
    "sample_count",
    "duration_samples_ns",
    "execution_route",
    "metrics",
    "provenance_sha256",
    "build_stamp_sha256",
    "timestamp_utc",
}
_COMPILE_CONTRACT_INDEX_KEYS = {
    "schema_version",
    "manifest_sha256",
    "normalized_contract_sha256",
    "build_stamps",
}
_BUILD_LOCATION_KEYS = {
    "stamp",
    "build_directory",
    "executable",
    "baseline_install_prefix",
}
_STAMP_IDENTITY_KEYS = {"absolute_path", "sha256"}


class ValidationError(ValueError):
    """The campaign input does not satisfy the exact 0.4.0 contract."""


@dataclass(frozen=True)
class Campaign:
    manifest: dict[str, Any]
    rows: tuple[dict[str, Any], ...]


def _strict_object(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise ValidationError(f"duplicate JSON key: {key}")
        result[key] = value
    return result


def _read_json(path: Path) -> Any:
    try:
        with path.open(encoding="utf-8") as source:
            return json.load(source, object_pairs_hook=_strict_object)
    except ValidationError:
        raise
    except (OSError, json.JSONDecodeError) as error:
        raise ValidationError(f"cannot read JSON {path}: {error}") from error


def _read_jsonl(path: Path) -> list[Any]:
    rows = []
    try:
        with path.open(encoding="utf-8") as source:
            for line_number, line in enumerate(source, start=1):
                if not line.strip():
                    raise ValidationError(f"{path}:{line_number}: blank JSONL line")
                try:
                    rows.append(json.loads(line, object_pairs_hook=_strict_object))
                except json.JSONDecodeError as error:
                    raise ValidationError(
                        f"{path}:{line_number}: invalid JSON: {error}"
                    ) from error
    except ValidationError:
        raise
    except OSError as error:
        raise ValidationError(f"cannot read JSONL {path}: {error}") from error
    if not rows:
        raise ValidationError(f"{path}: JSONL input is empty")
    return rows


def _exact_keys(value: Any, expected: set[str], where: str) -> dict[str, Any]:
    if not isinstance(value, dict):
        raise ValidationError(f"{where} must be an object")
    actual = set(value)
    unknown = sorted(actual - expected)
    missing = sorted(expected - actual)
    if unknown:
        raise ValidationError(f"{where} has unknown keys: {', '.join(unknown)}")
    if missing:
        raise ValidationError(f"{where} is missing keys: {', '.join(missing)}")
    return value


def _string(value: Any, where: str) -> str:
    if not isinstance(value, str) or not value:
        raise ValidationError(f"{where} must be a non-empty string")
    return value


def _integer(value: Any, where: str, minimum: int = 0) -> int:
    if isinstance(value, bool) or not isinstance(value, int) or value < minimum:
        raise ValidationError(f"{where} must be an integer >= {minimum}")
    return value


def _boolean(value: Any, where: str) -> bool:
    if not isinstance(value, bool):
        raise ValidationError(f"{where} must be a boolean")
    return value


def _hash(value: Any, where: str) -> str:
    if not isinstance(value, str) or _SHA256_RE.fullmatch(value) is None:
        raise ValidationError(f"{where} must be a lowercase SHA-256")
    return value


def _absolute_path(value: Any, where: str) -> str:
    path = _string(value, where)
    if not Path(path).is_absolute():
        raise ValidationError(f"{where} must be an absolute path")
    return path


def _git_commit(value: Any, where: str) -> str:
    if not isinstance(value, str) or _GIT_COMMIT_RE.fullmatch(value) is None:
        raise ValidationError(f"{where} must be a lowercase Git hash")
    return value


def _nullable_thread_count(value: Any, where: str) -> int | None:
    if value is None:
        return None
    count = _integer(value, where, 1)
    if count not in {1, 2, 4, 8, 11}:
        raise ValidationError(f"{where} must be one of 1, 2, 4, 8, or 11")
    return count


def _string_array(value: Any, where: str) -> list[str]:
    if not isinstance(value, list) or not value:
        raise ValidationError(f"{where} must be a non-empty array")
    for index, item in enumerate(value):
        _string(item, f"{where}[{index}]")
    return value


def _possibly_empty_string_array(value: Any, where: str) -> list[str]:
    if not isinstance(value, list):
        raise ValidationError(f"{where} must be an array")
    for index, item in enumerate(value):
        _string(item, f"{where}[{index}]")
    if len(set(value)) != len(value):
        raise ValidationError(f"{where} must contain unique values")
    return value


def _canonical_sha256(value: Any) -> str:
    encoded = json.dumps(value, sort_keys=True, separators=(",", ":")).encode()
    return hashlib.sha256(encoded).hexdigest()


def _validate_openmp_runtime(value: Any, where: str) -> dict[str, Any]:
    runtime = _exact_keys(value, _OPENMP_RUNTIME_KEYS, where)
    for key in ("name", "version"):
        _string(runtime[key], f"{where}.{key}")
    absolute_path = _string(runtime["absolute_path"], f"{where}.absolute_path")
    if not Path(absolute_path).is_absolute():
        raise ValidationError(f"{where}.absolute_path must be absolute")
    _hash(runtime["sha256"], f"{where}.sha256")
    return runtime


def _validate_provenance(
    value: Any,
    config_id: str,
    expected_available: bool,
    expected_threads: int | None,
    corpus_sha256: str,
    expected_openmp_runtime: dict[str, Any],
) -> dict[str, Any]:
    where = f"configuration {config_id}.provenance"
    provenance = _exact_keys(value, _PROVENANCE_KEYS, where)
    host = _exact_keys(provenance["host"], _HOST_KEYS, f"{where}.host")
    for key in _HOST_KEYS - {"logical_cores"}:
        _string(host[key], f"{where}.host.{key}")
    _integer(host["logical_cores"], f"{where}.host.logical_cores", 11)

    compiler = _exact_keys(
        provenance["compiler"], _COMPILER_KEYS, f"{where}.compiler"
    )
    for key in _COMPILER_KEYS:
        _string(compiler[key], f"{where}.compiler.{key}")
    for key in ("c_executable", "cxx_executable"):
        if not Path(compiler[key]).is_absolute():
            raise ValidationError(f"{where}.compiler.{key} must be an absolute path")

    build = _exact_keys(provenance["build"], _BUILD_KEYS, f"{where}.build")
    if build["build_type"] != "Release":
        raise ValidationError(f"{where}.build.build_type must be Release")
    _string_array(
        build["configure_release_flags"],
        f"{where}.build.configure_release_flags",
    )
    _string_array(build["release_flags"], f"{where}.build.release_flags")
    _hash(
        build["dependency_set_sha256"],
        f"{where}.build.dependency_set_sha256",
    )
    generator = _string(
        build["cmake_generator"], f"{where}.build.cmake_generator"
    )
    if generator != "Ninja":
        raise ValidationError(f"{where}.build.cmake_generator must be Ninja")
    prefixes = build["dependency_prefixes"]
    if not isinstance(prefixes, list) or not prefixes:
        raise ValidationError(f"{where}.build.dependency_prefixes must be non-empty")
    if len(prefixes) != len(set(prefixes)):
        raise ValidationError(f"{where}.build.dependency_prefixes contains duplicates")
    for index, prefix in enumerate(prefixes):
        path = _string(prefix, f"{where}.build.dependency_prefixes[{index}]")
        if not Path(path).is_absolute():
            raise ValidationError(
                f"{where}.build.dependency_prefixes[{index}] must be absolute"
            )

    dependency = _exact_keys(
        build["dependency_provenance"],
        _DEPENDENCY_PROVENANCE_KEYS,
        f"{where}.build.dependency_provenance",
    )
    roots = dependency["roots"]
    files = dependency["identity_files"]
    if not isinstance(roots, list) or not roots:
        raise ValidationError(f"{where}.build.dependency_provenance.roots is empty")
    root_ids: set[str] = set()
    root_paths: list[str] = []
    for index, record in enumerate(roots):
        item = _exact_keys(
            record, _DEPENDENCY_ROOT_KEYS,
            f"{where}.build.dependency_provenance.roots[{index}]",
        )
        root_id = _string(item["id"], f"{where}.build.dependency_provenance.roots[{index}].id")
        root_path = _string(item["absolute_path"], f"{where}.build.dependency_provenance.roots[{index}].absolute_path")
        if not re.fullmatch(r"[a-z][a-z0-9_]*", root_id) or root_id in root_ids:
            raise ValidationError(f"{where}.build.dependency_provenance.roots has invalid id")
        if not Path(root_path).is_absolute() or root_path in root_paths:
            raise ValidationError(f"{where}.build.dependency_provenance.roots has invalid path")
        root_ids.add(root_id)
        root_paths.append(root_path)
    if root_paths != prefixes:
        raise ValidationError(f"{where}.build dependency roots disagree with prefixes")
    if not isinstance(files, list) or not files:
        raise ValidationError(f"{where}.build.dependency_provenance.identity_files is empty")
    identities: set[tuple[str, str]] = set()
    for index, record in enumerate(files):
        item = _exact_keys(
            record, _DEPENDENCY_FILE_KEYS,
            f"{where}.build.dependency_provenance.identity_files[{index}]",
        )
        root_id = _string(item["root_id"], f"{where}.build.dependency_provenance.identity_files[{index}].root_id")
        path = _string(item["path"], f"{where}.build.dependency_provenance.identity_files[{index}].path")
        kind = _string(item["kind"], f"{where}.build.dependency_provenance.identity_files[{index}].kind")
        if root_id not in root_ids or Path(path).is_absolute() or ".." in Path(path).parts:
            raise ValidationError(f"{where}.build.dependency_provenance.identity_files has invalid path")
        if kind not in {"header", "library", "metadata"} or (root_id, path) in identities:
            raise ValidationError(f"{where}.build.dependency_provenance.identity_files has invalid identity")
        identities.add((root_id, path))
        _hash(item["sha256"], f"{where}.build.dependency_provenance.identity_files[{index}].sha256")
    dependency_payload = {"roots": roots, "identity_files": files}
    if dependency["canonical_sha256"] != _canonical_sha256(dependency_payload):
        raise ValidationError(f"{where}.build.dependency_provenance canonical hash mismatch")
    if build["dependency_set_sha256"] != dependency["canonical_sha256"]:
        raise ValidationError(f"{where}.build.dependency_set_sha256 disagrees with dependency provenance")

    toolchain = _exact_keys(
        build["toolchain_provenance"], _TOOLCHAIN_PROVENANCE_KEYS,
        f"{where}.build.toolchain_provenance",
    )
    environment = toolchain["environment"]
    if not isinstance(environment, dict) or any(
        not isinstance(key, str)
        or not key.startswith("NIX_")
        or not isinstance(value, str)
        for key, value in environment.items()
    ):
        raise ValidationError(f"{where}.build.toolchain_provenance.environment is invalid")
    if toolchain["environment_sha256"] != _canonical_sha256(environment):
        raise ValidationError(f"{where}.build.toolchain_provenance environment hash mismatch")
    compilers = toolchain["compilers"]
    if not isinstance(compilers, dict) or set(compilers) != {"c", "cxx"}:
        raise ValidationError(f"{where}.build.toolchain_provenance.compilers must contain c and cxx")
    for language, record in compilers.items():
        item = _exact_keys(record, _COMPILER_INPUT_KEYS, f"{where}.build.toolchain_provenance.compilers.{language}")
        for key in ("invoked_path", "resolved_path"):
            path = _string(item[key], f"{where}.build.toolchain_provenance.compilers.{language}.{key}")
            if not Path(path).is_absolute():
                raise ValidationError(f"{where}.build.toolchain_provenance compiler path must be absolute")
        for key in ("invoked_sha256", "resolved_sha256"):
            _hash(item[key], f"{where}.build.toolchain_provenance.compilers.{language}.{key}")
        for key in ("configuration_files", "support_files"):
            records = item[key]
            if not isinstance(records, list):
                raise ValidationError(f"{where}.build.toolchain_provenance.{key} must be an array")
            for file_index, file_record in enumerate(records):
                checked = _exact_keys(file_record, _FILE_IDENTITY_KEYS, f"{where}.build.toolchain_provenance.compilers.{language}.{key}[{file_index}]")
                if not Path(_string(checked["absolute_path"], f"{where}.toolchain file")).is_absolute():
                    raise ValidationError(f"{where}.build.toolchain_provenance file path must be absolute")
                _hash(checked["sha256"], f"{where}.build.toolchain_provenance file hash")
    toolchain_payload = {"environment": environment, "compilers": compilers}
    if toolchain["canonical_sha256"] != _canonical_sha256(toolchain_payload):
        raise ValidationError(f"{where}.build.toolchain_provenance canonical hash mismatch")
    openmp_enabled = _boolean(
        build["openmp_enabled"], f"{where}.build.openmp_enabled"
    )
    if openmp_enabled is not expected_available:
        raise ValidationError(
            f"{where}.build.openmp_enabled disagrees with configuration route"
        )
    expected_cmake_flag = (
        "CMAKE_DISABLE_FIND_PACKAGE_OpenMP=OFF"
        if expected_available
        else "CMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON"
    )
    if build["openmp_cmake_flag"] != expected_cmake_flag:
        raise ValidationError(
            f"{where}.build.openmp_cmake_flag must be {expected_cmake_flag}"
        )

    runtime = _exact_keys(
        provenance["runtime"], _RUNTIME_KEYS, f"{where}.runtime"
    )
    if runtime["omp_dynamic"] != "FALSE":
        raise ValidationError(f"{where}.runtime.omp_dynamic must be FALSE")
    runtime_threads = _nullable_thread_count(
        runtime["omp_num_threads"], f"{where}.runtime.omp_num_threads"
    )
    if runtime_threads != expected_threads:
        raise ValidationError(
            f"{where}.runtime.omp_num_threads disagrees with requested_threads"
        )
    recorded_runtime = runtime["openmp_runtime"]
    runtime_where = f"{where}.runtime.openmp_runtime"
    if expected_available:
        checked_runtime = _validate_openmp_runtime(recorded_runtime, runtime_where)
        if checked_runtime != expected_openmp_runtime:
            raise ValidationError(
                f"{runtime_where} must match the manifest OpenMP runtime"
            )
    elif recorded_runtime is not None:
        raise ValidationError(f"{runtime_where} must be null when OpenMP is disabled")

    method = _exact_keys(provenance["method"], _METHOD_KEYS, f"{where}.method")
    for key in (
        "corpus_sha256",
        "harness_source_sha256",
        "baseline_adapter_cmake_sha256",
        "timing_scopes_sha256",
        "tolerances_sha256",
    ):
        _hash(method[key], f"{where}.method.{key}")
    overlay = _exact_keys(
        method["baseline_build_overlay"],
        _BASELINE_OVERLAY_KEYS,
        f"{where}.method.baseline_build_overlay",
    )
    _git_commit(overlay["base_commit"], f"{where}.method.baseline_build_overlay.base_commit")
    patch_path = _string(overlay["patch_path"], f"{where}.method.baseline_build_overlay.patch_path")
    if Path(patch_path).is_absolute() or ".." in Path(patch_path).parts:
        raise ValidationError(f"{where}.method.baseline_build_overlay.patch_path is invalid")
    _hash(overlay["patch_sha256"], f"{where}.method.baseline_build_overlay.patch_sha256")
    allowed = _string_array(
        overlay["allowed_modified_paths"],
        f"{where}.method.baseline_build_overlay.allowed_modified_paths",
    )
    if allowed != ["cmake/CPM.cmake"]:
        raise ValidationError(
            f"{where}.method.baseline_build_overlay may modify only cmake/CPM.cmake"
        )
    if method["corpus_sha256"] != corpus_sha256:
        raise ValidationError(f"{where}.method.corpus_sha256 disagrees with corpus")
    timing_scopes = _exact_keys(
        method["timing_scopes"],
        _TIMING_SCOPE_KEYS,
        f"{where}.method.timing_scopes",
    )
    for scope in SCOPES:
        _string(timing_scopes[scope], f"{where}.method.timing_scopes.{scope}")
    if method["timing_scopes_sha256"] != _canonical_sha256(timing_scopes):
        raise ValidationError(
            f"{where}.method.timing_scopes_sha256 does not hash timing_scopes"
        )
    tolerances = _exact_keys(
        method["tolerances"], _TOLERANCE_KEYS, f"{where}.method.tolerances"
    )
    for name in _TOLERANCE_KEYS:
        tolerance = _finite_number(
            tolerances[name], f"{where}.method.tolerances.{name}"
        )
        if tolerance == 0.0:
            raise ValidationError(
                f"{where}.method.tolerances.{name} must be positive"
            )
    if tolerances["solver_response_linf"] != 5.0e-8:
        raise ValidationError(
            f"{where}.method.tolerances.solver_response_linf must equal 5e-8"
        )
    if method["tolerances_sha256"] != _canonical_sha256(tolerances):
        raise ValidationError(
            f"{where}.method.tolerances_sha256 does not hash tolerances"
        )
    return provenance


def _finite_number(value: Any, where: str, minimum: float = 0.0) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValidationError(f"{where} must be a finite number >= {minimum}")
    number = float(value)
    if not math.isfinite(number) or number < minimum:
        raise ValidationError(f"{where} must be a finite number >= {minimum}")
    return number


def _validate_corpus(
    corpus: Any,
    where: str,
    *,
    expected_corpus: dict[str, Any] = CANONICAL_CORPUS,
    expected_snapshot: dict[str, Any] | None = None,
) -> dict[str, Any]:
    result = _exact_keys(corpus, _CORPUS_KEYS, where)
    _string(result["path"], f"{where}.path")
    _hash(result["sha256"], f"{where}.sha256")
    _integer(result["bytes"], f"{where}.bytes", 1)
    _string(result["schema_version"], f"{where}.schema_version")
    _string(result["profile"], f"{where}.profile")
    _integer(result["seed"], f"{where}.seed")
    _hash(
        result["ordered_case_ids_sha256"],
        f"{where}.ordered_case_ids_sha256",
    )
    snapshot = _exact_keys(result["snapshot"], _SNAPSHOT_KEYS, f"{where}.snapshot")
    repository_root = _string(
        snapshot["repository_root"], f"{where}.snapshot.repository_root"
    )
    if not Path(repository_root).is_absolute():
        raise ValidationError(f"{where}.snapshot.repository_root must be absolute")
    _git_commit(snapshot["git_commit"], f"{where}.snapshot.git_commit")
    _boolean(snapshot["repository_dirty"], f"{where}.snapshot.repository_dirty")
    status_records = snapshot["repository_status"]
    if not isinstance(status_records, list):
        raise ValidationError(f"{where}.snapshot.repository_status must be an array")
    status_paths: set[str] = set()
    for index, record in enumerate(status_records):
        checked_status = _exact_keys(
            record,
            _SNAPSHOT_STATUS_KEYS,
            f"{where}.snapshot.repository_status[{index}]",
        )
        if checked_status["status"] != "untracked":
            raise ValidationError(
                f"{where}.snapshot.repository_status[{index}].status must be untracked"
            )
        path = _string(
            checked_status["path"],
            f"{where}.snapshot.repository_status[{index}].path",
        )
        if path in status_paths:
            raise ValidationError(f"{where}.snapshot.repository_status has duplicates")
        status_paths.add(path)
        _hash(
            checked_status["sha256"],
            f"{where}.snapshot.repository_status[{index}].sha256",
        )
        _integer(
            checked_status["bytes"],
            f"{where}.snapshot.repository_status[{index}].bytes",
            1,
        )
    repository_dirty = _boolean(
        snapshot["repository_dirty"], f"{where}.snapshot.repository_dirty"
    )
    if repository_dirty != bool(status_records):
        raise ValidationError(f"{where}.snapshot.repository_dirty disagrees with status")
    if _boolean(snapshot["input_files_dirty"], f"{where}.snapshot.input_files_dirty"):
        raise ValidationError(f"{where}.snapshot.input_files_dirty must be false")
    if snapshot["access_mode"] != "read_only":
        raise ValidationError(f"{where}.snapshot.access_mode must be read_only")
    references = snapshot["tracked_reference_files"]
    if not isinstance(references, list) or len(references) != 2:
        raise ValidationError(f"{where}.snapshot.tracked_reference_files must have two files")
    for index, record in enumerate(references):
        reference_where = f"{where}.snapshot.tracked_reference_files[{index}]"
        checked = _exact_keys(record, _SNAPSHOT_FILE_KEYS, reference_where)
        _string(checked["path"], f"{reference_where}.path")
        _hash(checked["sha256"], f"{reference_where}.sha256")
        _integer(checked["bytes"], f"{reference_where}.bytes", 1)
    untracked = _exact_keys(
        snapshot["untracked_corpus"],
        _UNTRACKED_CORPUS_KEYS,
        f"{where}.snapshot.untracked_corpus",
    )
    _string(untracked["path"], f"{where}.snapshot.untracked_corpus.path")
    _hash(untracked["sha256"], f"{where}.snapshot.untracked_corpus.sha256")
    _integer(untracked["bytes"], f"{where}.snapshot.untracked_corpus.bytes", 1)
    if _boolean(untracked["git_tracked"], f"{where}.snapshot.untracked_corpus.git_tracked"):
        raise ValidationError(f"{where}.snapshot.untracked_corpus.git_tracked must be false")

    corpus_identity = {
        key: result[key]
        for key in (
            "path",
            "sha256",
            "bytes",
            "schema_version",
            "profile",
            "seed",
            "ordered_case_ids_sha256",
        )
    }
    expected_identity = {key: expected_corpus[key] for key in corpus_identity}
    if corpus_identity != expected_identity:
        raise ValidationError(
            f"{where} must identify the canonical corpus: "
            f"expected={expected_identity} actual={corpus_identity}"
        )
    if expected_snapshot is None:
        canonical_snapshot = {
            "git_commit": QSVT_PAPER_COMMIT,
            "repository_dirty": True,
            "repository_status": list(QSVT_PAPER_REPOSITORY_STATUS),
            "input_files_dirty": False,
            "access_mode": "read_only",
            "tracked_reference_files": list(QSVT_PAPER_TRACKED_REFERENCES),
            "untracked_corpus": QSVT_PAPER_UNTRACKED_CORPUS,
        }
        observed_snapshot = {
            key: snapshot[key] for key in canonical_snapshot
        }
        if observed_snapshot != canonical_snapshot:
            raise ValidationError(
                f"{where}.snapshot must identify the canonical qsvt-paper snapshot"
            )
    elif snapshot != expected_snapshot:
        raise ValidationError(f"{where}.snapshot disagrees with the expected snapshot")

    if untracked["sha256"] != result["sha256"] or untracked["bytes"] != result["bytes"]:
        raise ValidationError(
            f"{where} corpus sha256/bytes disagree with snapshot.untracked_corpus"
        )
    if status_paths != {untracked["path"]}:
        raise ValidationError(
            f"{where}.snapshot.repository_status must record only the corpus"
        )
    corpus_status = next(
        item for item in status_records if item["path"] == untracked["path"]
    )
    if (
        corpus_status["sha256"] != untracked["sha256"]
        or corpus_status["bytes"] != untracked["bytes"]
    ):
        raise ValidationError(f"{where}.snapshot corpus status identity disagrees")
    return result


def _validate_row_corpus(corpus: Any, where: str) -> dict[str, Any]:
    result = _exact_keys(corpus, _ROW_CORPUS_KEYS, where)
    _string(result["path"], f"{where}.path")
    _hash(result["sha256"], f"{where}.sha256")
    _integer(result["bytes"], f"{where}.bytes", 1)
    _string(result["schema_version"], f"{where}.schema_version")
    _string(result["profile"], f"{where}.profile")
    _integer(result["seed"], f"{where}.seed")
    return result


def _validate_implementation(value: Any, where: str) -> dict[str, Any]:
    result = _exact_keys(value, _IMPLEMENTATION_KEYS, where)
    _string(result["label"], f"{where}.label")
    _git_commit(result["git_commit"], f"{where}.git_commit")
    if _boolean(result["git_dirty"], f"{where}.git_dirty"):
        raise ValidationError(f"{where}.git_dirty must be false; source must be clean")
    return result


def _validate_case(value: Any, where: str) -> dict[str, Any]:
    result = _exact_keys(value, _CASE_KEYS, where)
    _string(result["case_id"], f"{where}.case_id")
    _string(result["family"], f"{where}.family")
    _string(result["source_basis"], f"{where}.source_basis")
    _integer(result["degree"], f"{where}.degree", 0)
    if result["solver_route"] not in {"phases", "controls"}:
        raise ValidationError(f"{where}.solver_route must be phases or controls")
    return result


def expects_admission_error(
    case: dict[str, Any], scope: str, expected_invalid: Collection[str]
) -> bool:
    """Return whether the selected endpoint must reject analytic norm evidence."""

    return case["case_id"] in expected_invalid and (
        scope != "solver" or case["solver_route"] == "controls"
    )


def _corpus_solver_route(case: dict[str, Any], index: int) -> str:
    """Derive the public solver route from immutable canonical coefficients."""

    try:
        real = case["canonical_coefficients_real"]
        imag = case["canonical_coefficients_imag"]
        minimum_order = case["canonical_minimum_order"]
    except KeyError as error:
        raise ValidationError(
            f"corpus case {index} is missing {error.args[0]}"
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
            or imag_value != 0.0
        ):
            return "controls"
        if real_value == 0.0:
            continue
        coefficient_parity = (minimum_order + offset) % 2
        if parity is not None and parity != coefficient_parity:
            return "controls"
        parity = coefficient_parity
    return "phases" if parity is not None else "controls"


def _sha256_file(path: Path, label: str = "corpus") -> str:
    digest = hashlib.sha256()
    try:
        with path.open("rb") as source:
            for block in iter(lambda: source.read(1024 * 1024), b""):
                digest.update(block)
    except OSError as error:
        raise ValidationError(f"cannot read {label} {path}: {error}") from error
    return digest.hexdigest()


def _validate_manifest(
    manifest: Any,
    manifest_path: Path,
    *,
    expected_corpus: dict[str, Any] = CANONICAL_CORPUS,
    expected_snapshot: dict[str, Any] | None = None,
) -> dict[str, Any]:
    result = _exact_keys(manifest, _MANIFEST_KEYS, "manifest")
    if result["schema_version"] != SCHEMA_VERSION:
        raise ValidationError(f"manifest.schema_version must be {SCHEMA_VERSION}")
    _string(result["campaign_id"], "manifest.campaign_id")
    corpus = _validate_corpus(
        result["corpus"],
        "manifest.corpus",
        expected_corpus=expected_corpus,
        expected_snapshot=expected_snapshot,
    )
    source_commits = _exact_keys(
        result["source_commits"], _SOURCE_COMMIT_KEYS, "manifest.source_commits"
    )
    baseline_commit = _git_commit(
        source_commits["baseline"], "manifest.source_commits.baseline"
    )
    if baseline_commit != BASELINE_COMMIT:
        raise ValidationError(
            "manifest.source_commits.baseline must be " + BASELINE_COMMIT
        )
    candidate_commit = _git_commit(
        source_commits["candidate"], "manifest.source_commits.candidate"
    )
    if candidate_commit == baseline_commit:
        raise ValidationError(
            "manifest.source_commits.candidate must differ from the baseline"
        )
    openmp_runtime = _validate_openmp_runtime(
        result["openmp_runtime"], "manifest.openmp_runtime"
    )
    if result["scopes"] != list(SCOPES):
        raise ValidationError(f"manifest.scopes must be {list(SCOPES)!r}")
    if result["mode"] != "canonical":
        raise ValidationError("manifest.mode must be canonical")
    if _integer(result["warmup_count"], "manifest.warmup_count") != 1:
        raise ValidationError("manifest.warmup_count must be 1")
    if _integer(result["sample_count"], "manifest.sample_count") != 5:
        raise ValidationError("manifest.sample_count must be 5")

    cases = result["cases"]
    if not isinstance(cases, list) or not cases:
        raise ValidationError("manifest.cases must be a non-empty array")
    case_ids: set[str] = set()
    for index, case in enumerate(cases):
        checked = _validate_case(case, f"manifest.cases[{index}]")
        if checked["case_id"] in case_ids:
            raise ValidationError(f"duplicate manifest case: {checked['case_id']}")
        case_ids.add(checked["case_id"])
    ordered_case_ids = [case["case_id"] for case in cases]
    ordered_case_ids_sha256 = hashlib.sha256(
        json.dumps(ordered_case_ids, separators=(",", ":")).encode()
    ).hexdigest()
    if len(cases) != expected_corpus["case_count"]:
        raise ValidationError(
            "manifest.cases must contain the canonical case count "
            f"{expected_corpus['case_count']}"
        )
    if ordered_case_ids_sha256 != expected_corpus["ordered_case_ids_sha256"]:
        raise ValidationError("manifest.cases must use the canonical ordered case IDs")

    configs = result["configurations"]
    if not isinstance(configs, list):
        raise ValidationError("manifest.configurations must be an array")
    if len(configs) != len(CONFIGURATIONS):
        raise ValidationError(
            f"manifest.configurations must contain {len(CONFIGURATIONS)} entries"
        )
    run_ids: set[str] = set()
    checked_configs: list[dict[str, Any]] = []
    for index, (config, expected) in enumerate(zip(configs, CONFIGURATIONS)):
        checked = _exact_keys(
            config, _CONFIGURATION_KEYS, f"manifest.configurations[{index}]"
        )
        expected_id, expected_available, expected_threads = expected
        if checked["id"] != expected_id:
            raise ValidationError(
                f"manifest.configurations[{index}].id must be {expected_id}"
            )
        run_id = _string(checked["run_id"], f"configuration {expected_id}.run_id")
        if run_id in run_ids:
            raise ValidationError(f"duplicate configuration run_id: {run_id}")
        run_ids.add(run_id)
        implementation = _validate_implementation(
            checked["implementation"], f"configuration {expected_id}.implementation"
        )
        if implementation["label"] != expected_id:
            raise ValidationError(
                f"configuration {expected_id} implementation.label must match its id"
            )
        expected_commit = baseline_commit if index == 0 else candidate_commit
        if implementation["git_commit"] != expected_commit:
            source_name = "baseline" if index == 0 else "declared candidate"
            raise ValidationError(
                f"configuration {expected_id} must use the {source_name} commit"
            )
        openmp_available = _boolean(
            checked["openmp_available"],
            f"configuration {expected_id}.openmp_available",
        )
        if openmp_available is not expected_available:
            raise ValidationError(
                f"configuration {expected_id}.openmp_available has the wrong value"
            )
        requested_threads = _nullable_thread_count(
            checked["requested_threads"],
            f"configuration {expected_id}.requested_threads",
        )
        if requested_threads != expected_threads:
            raise ValidationError(
                f"configuration {expected_id}.requested_threads must be {expected_threads}"
            )
        provenance = _validate_provenance(
            checked["provenance"],
            expected_id,
            expected_available,
            expected_threads,
            corpus["sha256"],
            openmp_runtime,
        )
        provenance_sha256 = _hash(
            checked["provenance_sha256"],
            f"configuration {expected_id}.provenance_sha256",
        )
        if provenance_sha256 != _canonical_sha256(provenance):
            raise ValidationError(
                f"configuration {expected_id}.provenance_sha256 does not hash provenance"
            )
        checked_configs.append(checked)

    baseline_provenance = checked_configs[0]["provenance"]
    comparison_environment = {
        "host": baseline_provenance["host"],
        "compiler": baseline_provenance["compiler"],
        "build": {
            key: baseline_provenance["build"][key]
            for key in _BUILD_KEYS - {"openmp_enabled", "openmp_cmake_flag"}
        },
        "method": baseline_provenance["method"],
    }
    for config in checked_configs[1:]:
        provenance = config["provenance"]
        candidate_environment = {
            "host": provenance["host"],
            "compiler": provenance["compiler"],
            "build": {
                key: provenance["build"][key]
                for key in _BUILD_KEYS - {"openmp_enabled", "openmp_cmake_flag"}
            },
            "method": provenance["method"],
        }
        if candidate_environment != comparison_environment:
            raise ValidationError(
                f"configuration {config['id']} is not comparable to baseline"
            )
    candidate_source = {
        key: checked_configs[1]["implementation"][key]
        for key in ("git_commit", "git_dirty")
    }
    for config in checked_configs[2:]:
        source = {
            key: config["implementation"][key]
            for key in ("git_commit", "git_dirty")
        }
        if source != candidate_source:
            raise ValidationError(
                f"configuration {config['id']} does not use the candidate source"
            )
    expected_invalid = result["expected_invalid"]
    if not isinstance(expected_invalid, dict):
        raise ValidationError("manifest.expected_invalid must be an object")
    unknown_invalid = sorted(set(expected_invalid) - case_ids)
    if unknown_invalid:
        raise ValidationError(
            "manifest.expected_invalid names unknown cases: "
            + ", ".join(unknown_invalid)
        )
    for case_id, reason in expected_invalid.items():
        _string(reason, f"manifest.expected_invalid.{case_id}")

    corpus_path = Path(corpus["path"])
    if not corpus_path.is_absolute():
        corpus_path = Path(corpus["snapshot"]["repository_root"]) / corpus_path
    try:
        actual_bytes = corpus_path.stat().st_size
    except OSError as error:
        raise ValidationError(f"cannot stat corpus {corpus_path}: {error}") from error
    if actual_bytes != corpus["bytes"]:
        raise ValidationError(
            f"corpus bytes mismatch: manifest={corpus['bytes']} actual={actual_bytes}"
        )
    actual_hash = _sha256_file(corpus_path)
    if actual_hash != corpus["sha256"]:
        raise ValidationError(
            f"corpus sha256 mismatch: manifest={corpus['sha256']} actual={actual_hash}"
        )
    document = _exact_keys(
        _read_json(corpus_path), _CORPUS_DOCUMENT_KEYS, "corpus document"
    )
    document_schema = _string(
        document["schema_version"], "corpus document schema_version"
    )
    if document_schema != corpus["schema_version"]:
        raise ValidationError("corpus document schema_version disagrees with manifest")
    document_profile = _string(
        document["campaign_profile"], "corpus document campaign_profile"
    )
    if document_profile != corpus["profile"]:
        raise ValidationError("corpus document campaign_profile disagrees with manifest")
    document_seed = _integer(document["seed"], "corpus document seed")
    if document_seed != corpus["seed"]:
        raise ValidationError("corpus document seed disagrees with manifest")
    _string(document["generation_timestamp_utc"], "corpus generation_timestamp_utc")
    document_cases = document["cases"]
    if not isinstance(document_cases, list):
        raise ValidationError("corpus document cases must be an array")
    corpus_metadata = []
    derived_expected_invalid: dict[str, str] = {}
    for index, case in enumerate(document_cases):
        if not isinstance(case, dict):
            raise ValidationError(f"corpus case {index} must be an object")
        metadata = {}
        for key in _RAW_CORPUS_CASE_KEYS:
            if key not in case:
                raise ValidationError(f"corpus case {index} is missing {key}")
            metadata[key] = case[key]
        metadata["solver_route"] = _corpus_solver_route(case, index)
        corpus_metadata.append(_validate_case(metadata, f"corpus case {index}"))
        if "sup_norm_estimate" not in case:
            raise ValidationError(
                f"corpus case {index} is missing sup_norm_estimate"
            )
        sup_norm = _finite_number(
            case["sup_norm_estimate"],
            f"corpus case {index}.sup_norm_estimate",
        )
        if sup_norm > 1.0:
            derived_expected_invalid[metadata["case_id"]] = (
                "analytic_noncontractive"
            )
    if len(corpus_metadata) != len(result["cases"]):
        raise ValidationError(
            "corpus case count disagrees with manifest: "
            f"corpus={len(corpus_metadata)} manifest={len(result['cases'])}"
        )
    for index, (raw_case, manifest_case) in enumerate(
        zip(corpus_metadata, result["cases"])
    ):
        for key in _CASE_KEYS:
            if raw_case[key] != manifest_case[key]:
                raise ValidationError(
                    f"corpus case metadata {index} {key} disagrees with manifest"
                )
    if result["expected_invalid"] != derived_expected_invalid:
        raise ValidationError(
            "manifest.expected_invalid must exactly match analytic-noncontractive corpus cases"
        )
    return result


def median_and_mad(samples: Iterable[int]) -> tuple[int, int]:
    values = list(samples)
    median = statistics.median(values)
    deviations = [abs(value - median) for value in values]
    mad = statistics.median(deviations)
    return int(median), int(mad)


def _validate_route(
    value: Any,
    config: dict[str, Any],
    status: str,
    scope: str,
    solver_route: str,
    where: str,
) -> dict[str, Any]:
    route = _exact_keys(value, _ROUTE_KEYS, where)
    route_available = _boolean(
        route["openmp_available"], f"{where}.openmp_available"
    )
    if route_available is not config["openmp_available"]:
        raise ValidationError(f"{where}.openmp_available disagrees with manifest")
    route_threads = _nullable_thread_count(
        route["requested_threads"], f"{where}.requested_threads"
    )
    if route_threads != config["requested_threads"]:
        raise ValidationError(f"{where}.requested_threads disagrees with manifest")
    expected_effective = config["requested_threads"] or 1
    effective = _integer(
        route["effective_max_threads"], f"{where}.effective_max_threads", 1
    )
    if status == "unsupported":
        requested = config["requested_threads"]
        if requested is None or effective >= requested:
            raise ValidationError(
                f"{where}.effective_max_threads must be below the requested "
                "thread count for status unsupported"
            )
    elif effective != expected_effective:
        raise ValidationError(
            f"{where}.effective_max_threads must be {expected_effective}"
        )
    cutoff_contract = {
        "task_cutoff_coefficients": 2048,
        "weiss_pointwise_cutoff": 16384,
        "weiss_residual_pair_cutoff": 65536,
    }
    for field, candidate_value in cutoff_contract.items():
        actual = route[field]
        if config["id"] == "baseline":
            if actual is not None:
                raise ValidationError(f"{where}.{field} must be null for baseline")
            continue
        if _integer(actual, f"{where}.{field}", 1) != candidate_value:
            raise ValidationError(
                f"{where}.{field} must be {candidate_value} for candidate"
            )
    phases = route["phases"]
    if not isinstance(phases, list):
        raise ValidationError(f"{where}.phases must be an array")
    if any(not isinstance(phase, str) or not phase for phase in phases):
        raise ValidationError(f"{where}.phases entries must be non-empty strings")
    if len(phases) != len(set(phases)):
        raise ValidationError(f"{where}.phases must not contain duplicates")
    expected_phases = {
        "inverse_only": ["weiss_setup", "inverse_nlft"],
        "completion_inverse": ["weiss_completion", "inverse_nlft"],
        "validated_roundtrip": [
            "weiss_completion",
            "inverse_nlft",
            "forward_nlft",
            "validation",
        ],
        "solver": [
            "disc_norm_admission",
            "weiss_completion",
            "inverse_nlft",
            "forward_nlft",
            "phase_synthesis" if solver_route == "phases" else "control_synthesis",
        ],
    }[scope]
    if phases != expected_phases:
        raise ValidationError(
            f"{where}.phases disagree with {scope}/{solver_route}: "
            f"expected={expected_phases} actual={phases}"
        )
    return route


def _validate_metrics(value: Any, scope: str, where: str) -> dict[str, Any]:
    metrics = _exact_keys(value, _METRIC_KEYS, where)
    _finite_number(metrics["completion_error_l2"], f"{where}.completion_error_l2")
    _finite_number(metrics["inlft_error_l2"], f"{where}.inlft_error_l2")
    _finite_number(metrics["inlft_error_linf"], f"{where}.inlft_error_linf")
    _integer(metrics["gamma_count"], f"{where}.gamma_count")
    if scope == "solver":
        _finite_number(
            metrics["solver_response_linf"], f"{where}.solver_response_linf"
        )
    elif metrics["solver_response_linf"] is not None:
        raise ValidationError(
            f"{where}.solver_response_linf must be null outside solver scope"
        )
    return metrics


def _validate_row(
    value: Any,
    line_number: int,
    manifest: dict[str, Any],
    configs: dict[str, dict[str, Any]],
    cases: dict[str, dict[str, Any]],
) -> tuple[dict[str, Any], tuple[str, str, str]]:
    where = f"row {line_number}"
    row = _exact_keys(value, _ROW_KEYS, where)
    if row["schema_version"] != SCHEMA_VERSION:
        raise ValidationError(f"{where}.schema_version must be {SCHEMA_VERSION}")
    implementation = _validate_implementation(
        row["implementation"], f"{where}.implementation"
    )
    config_id = implementation["label"]
    if config_id not in configs:
        raise ValidationError(f"{where} has unknown implementation.label {config_id}")
    config = configs[config_id]
    if row["run_id"] != config["run_id"]:
        raise ValidationError(f"{where}.run_id disagrees with manifest")
    if implementation != config["implementation"]:
        raise ValidationError(f"{where}.implementation disagrees with manifest")
    row_corpus = _validate_row_corpus(row["corpus"], f"{where}.corpus")
    expected_corpus = {
        key: manifest["corpus"][key] for key in _ROW_CORPUS_KEYS
    }
    if row_corpus != expected_corpus:
        raise ValidationError(f"{where}.corpus disagrees with manifest")

    case_id = _string(row["case_id"], f"{where}.case_id")
    if case_id not in cases:
        raise ValidationError(f"{where} has unknown case_id {case_id!r}")
    case = cases[case_id]
    _string(row["family"], f"{where}.family")
    _string(row["source_basis"], f"{where}.source_basis")
    _integer(row["degree"], f"{where}.degree")
    for key in ("family", "source_basis", "degree"):
        if row[key] != case[key]:
            raise ValidationError(f"{where}.{key} disagrees with manifest")
    scope = row["scope"]
    if scope not in SCOPES:
        raise ValidationError(f"{where}.scope is not a supported timing scope")
    if row["mode"] != "canonical":
        raise ValidationError(f"{where}.mode must be canonical")
    if _integer(row["warmup_count"], f"{where}.warmup_count") != 1:
        raise ValidationError(f"{where}.warmup_count must be 1")
    if _integer(row["sample_count"], f"{where}.sample_count") != 5:
        raise ValidationError(f"{where}.sample_count must be 5")
    status = row["status"]
    if status not in {"ok", "error", "unsupported"}:
        raise ValidationError(f"{where}.status is unsupported")
    if status == "unsupported" and row["error_stage"] != "environment":
        raise ValidationError(f"{where} unsupported row must fail environment")
    if expects_admission_error(
        case, scope, manifest["expected_invalid"]
    ):
        if status == "unsupported":
            if row["error_stage"] != "environment":
                raise ValidationError(
                    f"{where} unsupported analytic-invalid endpoint must fail environment"
                )
        elif status != "error" or row["error_stage"] != "admission":
            raise ValidationError(
                f"{where} analytic-invalid endpoint must fail admission"
            )
    _validate_route(
        row["execution_route"],
        config,
        status,
        scope,
        case["solver_route"],
        f"{where}.execution_route",
    )
    if row["provenance_sha256"] != config["provenance_sha256"]:
        raise ValidationError(f"{where}.provenance_sha256 disagrees with manifest")
    _hash(row["provenance_sha256"], f"{where}.provenance_sha256")
    _hash(row["build_stamp_sha256"], f"{where}.build_stamp_sha256")
    timestamp = row["timestamp_utc"]
    if not isinstance(timestamp, str) or _TIMESTAMP_RE.fullmatch(timestamp) is None:
        raise ValidationError(f"{where}.timestamp_utc must be UTC second precision")

    if status == "ok":
        if row["error_stage"] is not None:
            raise ValidationError(f"{where}.error_stage must be null for status ok")
        samples = row["duration_samples_ns"]
        if not isinstance(samples, list) or len(samples) != 5:
            raise ValidationError(f"{where}.duration_samples_ns must have 5 samples")
        for index, sample in enumerate(samples):
            _integer(sample, f"{where}.duration_samples_ns[{index}]", 1)
        expected_median, expected_mad = median_and_mad(samples)
        median_ns = _integer(row["median_ns"], f"{where}.median_ns", 1)
        duration_ns = _integer(row["duration_ns"], f"{where}.duration_ns", 1)
        mad_ns = _integer(row["mad_ns"], f"{where}.mad_ns")
        if median_ns != expected_median:
            raise ValidationError(
                f"{where}.median_ns must equal raw-sample median {expected_median}"
            )
        if duration_ns != expected_median:
            raise ValidationError(
                f"{where}.duration_ns must alias median_ns {expected_median}"
            )
        if mad_ns != expected_mad:
            raise ValidationError(
                f"{where}.mad_ns must equal unscaled raw-sample MAD {expected_mad}"
            )
        _validate_metrics(row["metrics"], scope, f"{where}.metrics")
    else:
        _string(row["error_stage"], f"{where}.error_stage")
        for key in ("duration_ns", "median_ns", "mad_ns", "metrics"):
            if row[key] is not None:
                raise ValidationError(f"{where}.{key} must be null for status {status}")
        if row["duration_samples_ns"] != []:
            raise ValidationError(
                f"{where}.duration_samples_ns must be empty for status {status}"
            )
    return row, (config_id, case_id, scope)


def _validate_expected_build_stamps(
    value: Any,
    configuration_ids: Collection[str],
    where: str,
) -> dict[str, str]:
    expected = set(configuration_ids)
    records = _exact_keys(value, expected, where)
    for configuration_id in expected:
        _hash(records[configuration_id], f"{where}.{configuration_id}")
    return records


def _load_compile_contract_build_stamps(
    index_path: str | Path,
    manifest_path: Path,
    configuration_ids: Collection[str],
) -> dict[str, str]:
    """Validate the portable preflight index and return its stamp bindings."""

    index_file = Path(index_path)
    index = _exact_keys(
        _read_json(index_file),
        _COMPILE_CONTRACT_INDEX_KEYS,
        "compile-contract index",
    )
    if index["schema_version"] != "0.1.0":
        raise ValidationError("compile-contract index schema_version must be 0.1.0")
    manifest_sha256 = _hash(
        index["manifest_sha256"],
        "compile-contract index.manifest_sha256",
    )
    if manifest_sha256 != _sha256_file(manifest_path, "campaign manifest"):
        raise ValidationError("compile-contract index disagrees with manifest")
    _hash(
        index["normalized_contract_sha256"],
        "compile-contract index.normalized_contract_sha256",
    )
    expected = set(configuration_ids)
    records = _exact_keys(
        index["build_stamps"],
        expected,
        "compile-contract index.build_stamps",
    )
    stamps: dict[str, str] = {}
    for configuration_id in expected:
        where = f"compile-contract index.build_stamps.{configuration_id}"
        record = _exact_keys(records[configuration_id], _BUILD_LOCATION_KEYS, where)
        stamp = _exact_keys(
            record["stamp"], _STAMP_IDENTITY_KEYS, f"{where}.stamp"
        )
        _absolute_path(stamp["absolute_path"], f"{where}.stamp.absolute_path")
        stamps[configuration_id] = _hash(
            stamp["sha256"], f"{where}.stamp.sha256"
        )
        _absolute_path(record["build_directory"], f"{where}.build_directory")
        _absolute_path(record["executable"], f"{where}.executable")
        install_prefix = record["baseline_install_prefix"]
        if configuration_id == "baseline":
            _absolute_path(install_prefix, f"{where}.baseline_install_prefix")
        elif install_prefix is not None:
            raise ValidationError(
                f"{where}.baseline_install_prefix must be null"
            )
    return stamps


def load_campaign(
    manifest_path: str | Path,
    results_path: str | Path,
    *,
    allow_partial: bool = False,
    compile_contract_index_path: str | Path | None = None,
    _expected_corpus: dict[str, Any] = CANONICAL_CORPUS,
    _expected_snapshot: dict[str, Any] | None = None,
    _expected_build_stamps: dict[str, str] | None = None,
) -> Campaign:
    """Load and validate a manifest plus raw JSONL measurements."""

    manifest_file = Path(manifest_path)
    results_file = Path(results_path)
    manifest = _validate_manifest(
        _read_json(manifest_file),
        manifest_file,
        expected_corpus=_expected_corpus,
        expected_snapshot=_expected_snapshot,
    )
    if not allow_partial and len(manifest["cases"]) != FULL_CASE_COUNT:
        raise ValidationError(
            f"complete campaigns must enumerate exactly {FULL_CASE_COUNT} cases"
        )
    if not allow_partial and manifest["corpus"]["profile"] != "full":
        raise ValidationError("complete campaigns require the full corpus profile")
    configs = {config["id"]: config for config in manifest["configurations"]}
    cases = {case["case_id"]: case for case in manifest["cases"]}
    if compile_contract_index_path is not None and _expected_build_stamps is not None:
        raise ValidationError(
            "compile-contract index and fixture build stamps are mutually exclusive"
        )
    if compile_contract_index_path is not None:
        indexed_build_stamps = _load_compile_contract_build_stamps(
            compile_contract_index_path, manifest_file, configs
        )
    elif _expected_build_stamps is not None:
        indexed_build_stamps = _validate_expected_build_stamps(
            _expected_build_stamps, configs, "fixture build_stamp_sha256"
        )
    else:
        raise ValidationError("compile-contract index is required")
    raw_rows = _read_jsonl(results_file)

    rows: list[dict[str, Any]] = []
    observed: set[tuple[str, str, str]] = set()
    build_stamps: dict[str, str] = {}
    for line_number, raw_row in enumerate(raw_rows, start=1):
        row, key = _validate_row(raw_row, line_number, manifest, configs, cases)
        if key in observed:
            raise ValidationError(
                "duplicate row for "
                f"configuration={key[0]} case_id={key[1]} scope={key[2]}"
            )
        build_stamp = row["build_stamp_sha256"]
        if key[0] in build_stamps and build_stamps[key[0]] != build_stamp:
            raise ValidationError(
                f"configuration {key[0]} has multiple build stamps"
            )
        if build_stamp != indexed_build_stamps[key[0]]:
            raise ValidationError(
                f"configuration {key[0]} row disagrees with indexed build stamp"
            )
        build_stamps[key[0]] = build_stamp
        observed.add(key)
        rows.append(row)

    expected = {
        (config["id"], case["case_id"], scope)
        for config in manifest["configurations"]
        for case in manifest["cases"]
        for scope in manifest["scopes"]
    }
    unexpected = observed - expected
    if unexpected:
        raise ValidationError(f"campaign has {len(unexpected)} unexpected rows")
    missing = expected - observed
    if missing and not allow_partial:
        raise ValidationError(f"campaign is missing {len(missing)} expected rows")
    return Campaign(manifest=manifest, rows=tuple(rows))
