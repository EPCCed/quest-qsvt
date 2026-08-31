#!/usr/bin/env python3
"""Fail-closed validation for the NLFT campaign schema 0.4.0."""

from __future__ import annotations

import hashlib
import json
import math
import re
import statistics
from collections.abc import Collection, Iterable
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Callable


SCHEMA_VERSION = "0.4.0"
SCOPES = (
    "inverse_only",
    "forward_only",
    "completion_inverse",
    "validated_roundtrip",
    "full_pipeline",
)
COMPARISON_CLASSES = (
    "raw_exact_input",
    "certified_common_admission",
    "candidate_only",
    "mathematical_non_gating",
)
HISTORICAL_COMPARISON_CLASSES = (
    "historical_non_comparable",
    "trend_only_non_comparable",
)
HISTORICAL_SOURCE_KINDS = (
    "catch2_xml",
    "historical_jsonl",
    "normalized_jsonl",
)
HISTORICAL_PARSER_VERSION = "nlft-reference-normalizer-1"
EXECUTOR_KINDS = ("sequenced", "openmp", "hpx")
FFT_BACKENDS = ("pocketfft", "fftw")
TASK_RUNTIMES = ("none", "openmp", "hpx")
INSTRUMENTATION_KINDS = ("none", "profiling")
RECORD_KINDS = ("timing", "rss", "profile")
ENVIRONMENT_POLICY_ID = "nlft-sanitized-environment-v1"
RSS_CONTROL_SCHEMA = "nlft-rss-control-1"
RSS_LAUNCH_ORDER = "alternating-control-case-v1"
PROFILE_SIDECAR_SCHEMA_VERSION = 1
CPU_SET_SIZE = 1024

SCOPE_CONTRACTS: dict[str, dict[str, Any]] = {
    "inverse_only": {
        "setup_stages": ["parse_canonicalize", "prepare_common_scattering_pair"],
        "timed_stages": ["inverse_nlft"],
        "post_validation_stages": ["forward_nlft", "check_residual"],
        "candidate_only": False,
    },
    "forward_only": {
        "setup_stages": ["prepare_common_dyadic_gamma"],
        "timed_stages": ["forward_nlft"],
        "post_validation_stages": ["compare_scattering_data"],
        "candidate_only": False,
    },
    "completion_inverse": {
        "setup_stages": ["parse_canonicalize"],
        "timed_stages": ["weiss_completion", "inverse_nlft"],
        "post_validation_stages": [
            "validate_completion_certificate",
            "forward_nlft",
            "check_residual",
        ],
        "candidate_only": False,
    },
    "validated_roundtrip": {
        "setup_stages": ["parse_canonicalize"],
        "timed_stages": ["weiss_completion", "inverse_nlft", "forward_nlft"],
        "post_validation_stages": [
            "validate_completion_certificate",
            "check_residual",
        ],
        "candidate_only": False,
    },
    "full_pipeline": {
        "setup_stages": ["parse_target"],
        "timed_stages": ["production_qsp_graph"],
        "post_validation_stages": ["independent_pipeline_validation"],
        "candidate_only": True,
    },
}

CORRECTNESS_FIELDS = (
    "completion_error_l2",
    "inlft_error_l2",
    "inlft_error_linf",
    "forward_error_linf",
    "forward_reference_role",
    "gamma_count",
    "solver_response_linf",
)
FORWARD_REFERENCE_ROLES = frozenset(
    {"mathematical_oracle", "regression_reference"}
)
TASK_POLICY_FIELDS = (
    "coefficient_cutoff",
    "weiss_pointwise_cutoff",
    "weiss_residual_pair_cutoff",
    "workspace_limit_bytes",
    "submitted_tasks",
)
RESOURCE_POLICY_FIELDS = (
    "policy_id",
    "admitted",
    "logical_work",
    "work_limit",
    "workspace_limit_bytes",
)
GATING_COMPARISON_CLASSES = {
    "raw_exact_input",
    "certified_common_admission",
}

_SHA256_RE = re.compile(r"[0-9a-f]{64}\Z")
_GIT_COMMIT_RE = re.compile(r"[0-9a-f]{40,64}\Z")
_TIMESTAMP_RE = re.compile(r"\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z\Z")

_MANIFEST_KEYS = {
    "schema_version",
    "campaign_id",
    "input_generator",
    "corpus",
    "mode",
    "warmup_count",
    "sample_count",
    "implementations",
    "builds",
    "runs",
    "scope_contracts",
    "comparisons",
    "artifacts",
    "measurement_tools",
    "rss_plans",
    "profile_plans",
    "cases",
    "expected_invalid",
}
_INPUT_GENERATOR_KEYS = {
    "implementation_id",
    "commit",
    "tree",
    "source_inventory_sha256",
    "build_identity_sha256",
    "dependency_identity_sha256",
    "binary_sha256",
    "stamp_sha256",
}
_CORPUS_KEYS = {
    "path",
    "sha256",
    "bytes",
    "schema_version",
    "profile",
    "seed",
    "ordered_case_ids_sha256",
}
_ROW_CORPUS_KEYS = _CORPUS_KEYS - {"ordered_case_ids_sha256"}
_CORPUS_DOCUMENT_KEYS = {
    "schema_version",
    "campaign_profile",
    "seed",
    "generation_timestamp_utc",
    "cases",
}
_CASE_KEYS = {"case_id", "family", "source_basis", "degree", "solver_route"}
_RAW_CORPUS_CASE_KEYS = _CASE_KEYS - {"solver_route"}
_IMPLEMENTATION_KEYS = {
    "id",
    "label",
    "git_commit",
    "git_dirty",
    "project_generation",
    "api_generation",
    "capabilities",
}
_CAPABILITY_KEYS = {
    "scope_contract_ids",
    "executor_kinds",
    "fft_backends",
    "evidence",
}
_EVIDENCE_CAPABILITY_KEYS = {
    "correctness",
    "resource_policy",
    "task_policy",
}
_BUILD_KEYS = {
    "id",
    "implementation_id",
    "fft_backend",
    "task_runtime",
    "cplusplus",
    "binary_sha256",
    "build_stamp_sha256",
    "instrumentation_kind",
    "instrumentation_identity_sha256",
    "allocator_identity_sha256",
    "provenance",
}
_PROVENANCE_KEYS = {"host", "compiler", "build", "runtime"}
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
_BUILD_PROVENANCE_KEYS = {
    "build_type",
    "configure_release_flags",
    "release_flags",
    "interprocedural_optimization",
    "shared_libraries",
    "compiler_cache",
    "dependency_set_sha256",
    "cmake_generator",
    "vcpkg_toolchain_file",
    "vcpkg_installed_dir",
    "vcpkg_target_triplet",
    "dependency_manifest_dir",
    "vcpkg_provenance",
}
_VCPKG_PROVENANCE_KEYS = {
    "repository_root",
    "git_commit",
    "git_dirty",
    "git_diff_sha256",
    "modified_paths",
    "toolchain_sha256",
    "platform_toolchain_files",
    "triplet_files",
    "triplet_bundle_sha256",
    "overlay_ports",
    "overlay_triplets",
    "dependency_manifest_files",
    "dependency_manifest_bundle_sha256",
}
_FILE_IDENTITY_KEYS = {"path", "sha256"}
_RUNTIME_IDENTITY_KEYS = {"kind", "name", "version", "absolute_path", "sha256"}
_RUN_KEYS = {
    "id",
    "build_id",
    "executor",
    "affinity",
    "record_kinds",
    "environment",
}
_ENVIRONMENT_KEYS = {"policy_id", "variables", "sha256"}
_MEASUREMENT_TOOL_KEYS = {
    "id",
    "adapter_kind",
    "invocation",
    "absolute_path",
    "resolved_path",
    "version",
    "version_output_sha256",
    "binary_sha256",
    "native_unit",
}
_RSS_PLAN_KEYS = {
    "id",
    "run_id",
    "case_id",
    "scope_contract_id",
    "pair_count",
    "measurement_tool_id",
    "launch_order",
    "control_contract",
}
_RSS_CONTROL_KEYS = {
    "schema_version",
    "input_admission",
    "runtime_initialization",
    "execution_count",
    "validation_count",
}
_PROFILE_PLAN_KEYS = {
    "id",
    "run_id",
    "case_id",
    "scope_contract_id",
    "profiler",
    "process_shard",
}
_PROFILER_KEYS = {
    "name",
    "sidecar_schema_version",
    "format",
    "configuration_sha256",
}
_PROCESS_SHARD_KEYS = {"mpi_enabled", "rank", "size"}
_EXECUTOR_KEYS = {
    "kind",
    "hpx_version",
    "requested_workers",
    "effective_workers",
    "scheduler",
    "pool",
}
_SCOPE_CONTRACT_KEYS = {
    "id",
    "setup_stages",
    "timed_stages",
    "post_validation_stages",
    "candidate_only",
}
_COMPARISON_KEYS = {
    "id",
    "reference_run_id",
    "target_run_id",
    "scope_contract_ids",
    "comparison_class",
    "semantic_equivalence_class",
    "require_timed_input_identity",
    "require_common_resource_admission",
}
_ARTIFACT_KEYS = {
    "id",
    "record_kind",
    "path",
    "bytes",
    "sha256",
    "source_kind",
    "parser_version",
    "comparison_class",
}
_ROW_KEYS = {
    "schema_version",
    "record_kind",
    "implementation_id",
    "build_id",
    "run_id",
    "corpus",
    "case_id",
    "family",
    "source_basis",
    "degree",
    "scope",
    "scope_contract_id",
    "timed_input_sha256",
    "mode",
    "status",
    "error_stage",
    "error_code",
    "duration_ns",
    "median_ns",
    "mad_ns",
    "warmup_count",
    "sample_count",
    "duration_samples_ns",
    "executor",
    "task_policy",
    "resource_policy",
    "correctness",
    "unavailable_evidence",
    "provenance_sha256",
    "build_stamp_sha256",
    "timestamp_utc",
}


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
    rows: list[Any] = []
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


def _boolean(value: Any, where: str) -> bool:
    if not isinstance(value, bool):
        raise ValidationError(f"{where} must be a boolean")
    return value


def _integer(value: Any, where: str, minimum: int = 0) -> int:
    if isinstance(value, bool) or not isinstance(value, int) or value < minimum:
        raise ValidationError(f"{where} must be an integer >= {minimum}")
    return value


def _finite_number(value: Any, where: str, minimum: float = 0.0) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValidationError(f"{where} must be a finite number >= {minimum}")
    number = float(value)
    if not math.isfinite(number) or number < minimum:
        raise ValidationError(f"{where} must be a finite number >= {minimum}")
    return number


def _hash(value: Any, where: str) -> str:
    if not isinstance(value, str) or _SHA256_RE.fullmatch(value) is None:
        raise ValidationError(f"{where} must be a lowercase SHA-256")
    return value


def _git_commit(value: Any, where: str) -> str:
    if not isinstance(value, str) or _GIT_COMMIT_RE.fullmatch(value) is None:
        raise ValidationError(f"{where} must be a lowercase Git hash")
    return value


def _absolute_path(value: Any, where: str) -> str:
    path = _string(value, where)
    if not Path(path).is_absolute():
        raise ValidationError(f"{where} must be an absolute path")
    return path


def _unique_strings(
    value: Any,
    where: str,
    *,
    allowed: Collection[str] | None = None,
    allow_empty: bool = False,
) -> list[str]:
    if not isinstance(value, list) or (not allow_empty and not value):
        suffix = "an array" if allow_empty else "a non-empty array"
        raise ValidationError(f"{where} must be {suffix}")
    for index, item in enumerate(value):
        _string(item, f"{where}[{index}]")
        if allowed is not None and item not in allowed:
            raise ValidationError(f"{where}[{index}] is not supported")
    if len(set(value)) != len(value):
        raise ValidationError(f"{where} must contain unique values")
    return value


def canonical_sha256(value: Any) -> str:
    encoded = json.dumps(
        value,
        ensure_ascii=False,
        allow_nan=False,
        sort_keys=True,
        separators=(",", ":"),
    ).encode("utf-8")
    return hashlib.sha256(encoded).hexdigest()


def parse_cpu_affinity_ranges(
    value: Any, *, where: str = "affinity"
) -> tuple[tuple[int, int], ...]:
    """Return canonical CPU ranges after bounding them to ``CPU_SETSIZE``."""

    affinity = _string(value, where)
    if not affinity.startswith("cpu-set:"):
        raise ValidationError(f"{where} must use canonical cpu-set syntax")
    payload = affinity.removeprefix("cpu-set:")
    if not payload:
        raise ValidationError(f"{where} CPU set is empty")
    ranges: list[tuple[int, int]] = []
    previous_upper: int | None = None
    for component in payload.split(","):
        match = re.fullmatch(r"(0|[1-9][0-9]*)(?:-(0|[1-9][0-9]*))?", component)
        if match is None:
            raise ValidationError(f"{where} CPU set is malformed")
        lower = int(match.group(1))
        upper = lower if match.group(2) is None else int(match.group(2))
        if upper < lower:
            raise ValidationError(f"{where} CPU set descends")
        if upper >= CPU_SET_SIZE:
            raise ValidationError(
                f"{where} CPU index is outside the supported range"
            )
        if match.group(2) is not None and lower == upper:
            raise ValidationError(f"{where} CPU set is not canonical")
        if previous_upper is not None and lower <= previous_upper + 1:
            raise ValidationError(f"{where} CPU set overlaps or is not canonical")
        ranges.append((lower, upper))
        previous_upper = upper
    return tuple(ranges)


def _sha256_file(path: Path, label: str) -> str:
    digest = hashlib.sha256()
    try:
        with path.open("rb") as source:
            for block in iter(lambda: source.read(1024 * 1024), b""):
                digest.update(block)
    except OSError as error:
        raise ValidationError(f"cannot read {label} {path}: {error}") from error
    return digest.hexdigest()


def _validate_file_records(value: Any, where: str, *, nonempty: bool) -> list[dict[str, Any]]:
    if not isinstance(value, list) or (nonempty and not value):
        raise ValidationError(f"{where} must be {'a non-empty' if nonempty else 'an'} array")
    seen: set[str] = set()
    for index, record_value in enumerate(value):
        record = _exact_keys(record_value, _FILE_IDENTITY_KEYS, f"{where}[{index}]")
        path = _string(record["path"], f"{where}[{index}].path")
        if Path(path).is_absolute() or ".." in Path(path).parts or path in seen:
            raise ValidationError(f"{where} has an invalid or duplicate path")
        seen.add(path)
        _hash(record["sha256"], f"{where}[{index}].sha256")
    return value


def _validate_provenance(value: Any, task_runtime: str, where: str) -> dict[str, Any]:
    provenance = _exact_keys(value, _PROVENANCE_KEYS, where)
    host = _exact_keys(provenance["host"], _HOST_KEYS, f"{where}.host")
    for key in _HOST_KEYS - {"logical_cores"}:
        _string(host[key], f"{where}.host.{key}")
    _integer(host["logical_cores"], f"{where}.host.logical_cores", 1)

    compiler = _exact_keys(provenance["compiler"], _COMPILER_KEYS, f"{where}.compiler")
    for key in _COMPILER_KEYS - {"c_executable", "cxx_executable"}:
        _string(compiler[key], f"{where}.compiler.{key}")
    for key in ("c_executable", "cxx_executable"):
        _absolute_path(compiler[key], f"{where}.compiler.{key}")

    build = _exact_keys(
        provenance["build"], _BUILD_PROVENANCE_KEYS, f"{where}.build"
    )
    if build["build_type"] != "Release":
        raise ValidationError(f"{where}.build.build_type must be Release")
    _unique_strings(build["configure_release_flags"], f"{where}.build.configure_release_flags")
    _unique_strings(build["release_flags"], f"{where}.build.release_flags")
    _boolean(
        build["interprocedural_optimization"],
        f"{where}.build.interprocedural_optimization",
    )
    if build["shared_libraries"] is not False:
        raise ValidationError(f"{where}.build.shared_libraries must be false")
    if build["compiler_cache"] != "none":
        raise ValidationError(f"{where}.build.compiler_cache must be none")
    _hash(build["dependency_set_sha256"], f"{where}.build.dependency_set_sha256")
    if build["cmake_generator"] != "Ninja":
        raise ValidationError(f"{where}.build.cmake_generator must be Ninja")
    for key in ("vcpkg_toolchain_file", "vcpkg_installed_dir", "dependency_manifest_dir"):
        _absolute_path(build[key], f"{where}.build.{key}")
    _string(build["vcpkg_target_triplet"], f"{where}.build.vcpkg_target_triplet")
    vcpkg = _exact_keys(
        build["vcpkg_provenance"],
        _VCPKG_PROVENANCE_KEYS,
        f"{where}.build.vcpkg_provenance",
    )
    _absolute_path(vcpkg["repository_root"], f"{where}.build.vcpkg_provenance.repository_root")
    _git_commit(vcpkg["git_commit"], f"{where}.build.vcpkg_provenance.git_commit")
    dirty = _boolean(vcpkg["git_dirty"], f"{where}.build.vcpkg_provenance.git_dirty")
    if dirty:
        _hash(vcpkg["git_diff_sha256"], f"{where}.build.vcpkg_provenance.git_diff_sha256")
        if not vcpkg["modified_paths"]:
            raise ValidationError(f"{where}.build.vcpkg_provenance.modified_paths is empty")
    elif vcpkg["git_diff_sha256"] is not None or vcpkg["modified_paths"] != []:
        raise ValidationError(f"{where}.build.vcpkg_provenance clean source has dirty evidence")
    _unique_strings(
        vcpkg["modified_paths"],
        f"{where}.build.vcpkg_provenance.modified_paths",
        allow_empty=True,
    )
    for key in ("toolchain_sha256", "triplet_bundle_sha256", "dependency_manifest_bundle_sha256"):
        _hash(vcpkg[key], f"{where}.build.vcpkg_provenance.{key}")
    for key, nonempty in (
        ("platform_toolchain_files", True),
        ("triplet_files", True),
        ("overlay_ports", False),
        ("overlay_triplets", False),
        ("dependency_manifest_files", True),
    ):
        _validate_file_records(
            vcpkg[key], f"{where}.build.vcpkg_provenance.{key}", nonempty=nonempty
        )
    if len(vcpkg["platform_toolchain_files"]) != 1 or len(vcpkg["triplet_files"]) != 1:
        raise ValidationError(
            f"{where}.build.vcpkg_provenance requires one platform and triplet file"
        )
    expected_platform = (
        "scripts/toolchains/osx.cmake"
        if host["os_name"] == "macOS"
        else "scripts/toolchains/linux.cmake"
    )
    if vcpkg["platform_toolchain_files"][0]["path"] != expected_platform:
        raise ValidationError(
            f"{where}.build.vcpkg_provenance.platform_toolchain_files must "
            f"identify {expected_platform}"
        )

    runtime = provenance["runtime"]
    if task_runtime == "none":
        if runtime is not None:
            raise ValidationError(f"{where}.runtime must be null for task_runtime none")
    else:
        runtime = _exact_keys(runtime, _RUNTIME_IDENTITY_KEYS, f"{where}.runtime")
        if runtime["kind"] != task_runtime:
            raise ValidationError(f"{where}.runtime.kind disagrees with task_runtime")
        for key in ("name", "version"):
            _string(runtime[key], f"{where}.runtime.{key}")
        _absolute_path(runtime["absolute_path"], f"{where}.runtime.absolute_path")
        _hash(runtime["sha256"], f"{where}.runtime.sha256")
    return provenance


def _validate_case(value: Any, where: str) -> dict[str, Any]:
    case = _exact_keys(value, _CASE_KEYS, where)
    for key in ("case_id", "family", "source_basis"):
        _string(case[key], f"{where}.{key}")
    _integer(case["degree"], f"{where}.degree")
    if case["solver_route"] not in {"phases", "controls"}:
        raise ValidationError(f"{where}.solver_route must be phases or controls")
    return case


def _corpus_solver_route(case: dict[str, Any], where: str) -> str:
    try:
        real = case["canonical_coefficients_real"]
        imag = case["canonical_coefficients_imag"]
        minimum_order = case["canonical_minimum_order"]
    except KeyError as error:
        raise ValidationError(f"{where} is missing {error.args[0]}") from error
    if (
        not isinstance(real, list)
        or not isinstance(imag, list)
        or len(real) != len(imag)
        or isinstance(minimum_order, bool)
        or not isinstance(minimum_order, int)
    ):
        return "controls"
    parity: int | None = None
    for offset, (real_value, imag_value) in enumerate(zip(real, imag, strict=True)):
        if (
            isinstance(real_value, bool)
            or not isinstance(real_value, (int, float))
            or isinstance(imag_value, bool)
            or not isinstance(imag_value, (int, float))
            or imag_value != 0.0
        ):
            return "controls"
        if real_value == 0.0:
            continue
        coefficient_parity = (minimum_order + offset) % 2
        if parity is not None and coefficient_parity != parity:
            return "controls"
        parity = coefficient_parity
    return "phases" if parity is not None else "controls"


def _validate_corpus(
    value: Any, manifest_path: Path
) -> tuple[dict[str, Any], list[dict[str, Any]], dict[str, str]]:
    corpus = _exact_keys(value, _CORPUS_KEYS, "manifest.corpus")
    _string(corpus["path"], "manifest.corpus.path")
    _hash(corpus["sha256"], "manifest.corpus.sha256")
    _integer(corpus["bytes"], "manifest.corpus.bytes", 1)
    _string(corpus["schema_version"], "manifest.corpus.schema_version")
    _string(corpus["profile"], "manifest.corpus.profile")
    _integer(corpus["seed"], "manifest.corpus.seed")
    _hash(corpus["ordered_case_ids_sha256"], "manifest.corpus.ordered_case_ids_sha256")
    corpus_path = Path(corpus["path"])
    if not corpus_path.is_absolute():
        corpus_path = manifest_path.parent / corpus_path
    try:
        actual_bytes = corpus_path.stat().st_size
    except OSError as error:
        raise ValidationError(f"cannot stat corpus {corpus_path}: {error}") from error
    if actual_bytes != corpus["bytes"]:
        raise ValidationError("manifest.corpus.bytes disagrees with the corpus file")
    if _sha256_file(corpus_path, "corpus") != corpus["sha256"]:
        raise ValidationError("manifest.corpus.sha256 disagrees with the corpus file")
    document = _exact_keys(
        _read_json(corpus_path), _CORPUS_DOCUMENT_KEYS, "corpus document"
    )
    if document["schema_version"] != corpus["schema_version"]:
        raise ValidationError("corpus document schema_version disagrees with manifest")
    if document["campaign_profile"] != corpus["profile"]:
        raise ValidationError("corpus document campaign_profile disagrees with manifest")
    if document["seed"] != corpus["seed"]:
        raise ValidationError("corpus document seed disagrees with manifest")
    _string(document["generation_timestamp_utc"], "corpus generation timestamp")
    if not isinstance(document["cases"], list) or not document["cases"]:
        raise ValidationError("corpus document cases must be a non-empty array")
    metadata: list[dict[str, Any]] = []
    expected_invalid: dict[str, str] = {}
    for index, raw_case in enumerate(document["cases"]):
        if not isinstance(raw_case, dict):
            raise ValidationError(f"corpus case {index} must be an object")
        where = f"corpus case {index}"
        case_metadata: dict[str, Any] = {}
        for key in _RAW_CORPUS_CASE_KEYS:
            if key not in raw_case:
                raise ValidationError(f"{where} is missing {key}")
            case_metadata[key] = raw_case[key]
        case_metadata["solver_route"] = _corpus_solver_route(raw_case, where)
        metadata.append(_validate_case(case_metadata, where))
        if "sup_norm_estimate" not in raw_case:
            raise ValidationError(f"{where} is missing sup_norm_estimate")
        if _finite_number(
            raw_case["sup_norm_estimate"], f"{where}.sup_norm_estimate"
        ) > 1.0:
            expected_invalid[case_metadata["case_id"]] = "analytic_noncontractive"
    ordered_ids = [case["case_id"] for case in metadata]
    if canonical_sha256(ordered_ids) != corpus["ordered_case_ids_sha256"]:
        raise ValidationError("manifest.corpus ordered case identity is incorrect")
    return corpus, metadata, expected_invalid


def _validate_evidence_capabilities(value: Any, where: str) -> dict[str, Any]:
    evidence = _exact_keys(value, _EVIDENCE_CAPABILITY_KEYS, where)
    _unique_strings(
        evidence["correctness"],
        f"{where}.correctness",
        allowed=CORRECTNESS_FIELDS,
        allow_empty=True,
    )
    _unique_strings(
        evidence["resource_policy"],
        f"{where}.resource_policy",
        allowed=RESOURCE_POLICY_FIELDS,
        allow_empty=True,
    )
    _unique_strings(
        evidence["task_policy"],
        f"{where}.task_policy",
        allowed=TASK_POLICY_FIELDS,
        allow_empty=True,
    )
    return evidence


def _validate_implementation(value: Any, index: int) -> dict[str, Any]:
    where = f"manifest.implementations[{index}]"
    implementation = _exact_keys(value, _IMPLEMENTATION_KEYS, where)
    for key in ("id", "label", "project_generation", "api_generation"):
        _string(implementation[key], f"{where}.{key}")
    _git_commit(implementation["git_commit"], f"{where}.git_commit")
    if _boolean(implementation["git_dirty"], f"{where}.git_dirty"):
        raise ValidationError(f"{where}.git_dirty must be false")
    capabilities = _exact_keys(
        implementation["capabilities"], _CAPABILITY_KEYS, f"{where}.capabilities"
    )
    _unique_strings(
        capabilities["scope_contract_ids"],
        f"{where}.capabilities.scope_contract_ids",
        allowed=SCOPES,
    )
    _unique_strings(
        capabilities["executor_kinds"],
        f"{where}.capabilities.executor_kinds",
        allowed=EXECUTOR_KINDS,
    )
    _unique_strings(
        capabilities["fft_backends"],
        f"{where}.capabilities.fft_backends",
        allowed=FFT_BACKENDS,
    )
    _validate_evidence_capabilities(
        capabilities["evidence"], f"{where}.capabilities.evidence"
    )
    return implementation


def _validate_build(
    value: Any, index: int, implementations: dict[str, dict[str, Any]]
) -> dict[str, Any]:
    where = f"manifest.builds[{index}]"
    build = _exact_keys(value, _BUILD_KEYS, where)
    _string(build["id"], f"{where}.id")
    implementation_id = _string(build["implementation_id"], f"{where}.implementation_id")
    if implementation_id not in implementations:
        raise ValidationError(f"{where}.implementation_id is unknown")
    if build["fft_backend"] not in FFT_BACKENDS:
        raise ValidationError(f"{where}.fft_backend is unsupported")
    if build["task_runtime"] not in TASK_RUNTIMES:
        raise ValidationError(f"{where}.task_runtime is unsupported")
    _integer(build["cplusplus"], f"{where}.cplusplus", 202302)
    if (
        build["fft_backend"]
        not in implementations[implementation_id]["capabilities"]["fft_backends"]
    ):
        raise ValidationError(f"{where}.fft_backend is not implemented")
    _hash(build["binary_sha256"], f"{where}.binary_sha256")
    _hash(build["build_stamp_sha256"], f"{where}.build_stamp_sha256")
    if build["instrumentation_kind"] not in INSTRUMENTATION_KINDS:
        raise ValidationError(f"{where}.instrumentation_kind is unsupported")
    _hash(
        build["instrumentation_identity_sha256"],
        f"{where}.instrumentation_identity_sha256",
    )
    _hash(
        build["allocator_identity_sha256"],
        f"{where}.allocator_identity_sha256",
    )
    _validate_provenance(build["provenance"], build["task_runtime"], f"{where}.provenance")
    return build


def _validate_executor(value: Any, where: str) -> dict[str, Any]:
    executor = _exact_keys(value, _EXECUTOR_KEYS, where)
    if executor["kind"] not in EXECUTOR_KINDS:
        raise ValidationError(f"{where}.kind is unsupported")
    requested = executor["requested_workers"]
    hpx_version = executor["hpx_version"]
    if hpx_version is not None:
        _string(hpx_version, f"{where}.hpx_version")
    if requested is not None:
        requested = _integer(requested, f"{where}.requested_workers", 1)
    effective = _integer(executor["effective_workers"], f"{where}.effective_workers", 1)
    for key in ("scheduler", "pool"):
        if executor[key] is not None:
            _string(executor[key], f"{where}.{key}")
    if executor["kind"] == "sequenced":
        if hpx_version is not None or requested is not None or effective != 1:
            raise ValidationError(f"{where} sequenced execution must use one implicit worker")
        if executor["scheduler"] is not None or executor["pool"] is not None:
            raise ValidationError(f"{where} sequenced execution has no scheduler or pool")
    elif executor["kind"] == "hpx":
        if hpx_version is None or requested is None or requested != effective or effective < 2:
            raise ValidationError(f"{where} HPX worker evidence is inconsistent")
        if (
            executor["scheduler"] != "local-priority-fifo"
            or executor["pool"] != "default"
        ):
            raise ValidationError(f"{where} HPX scheduler policy is unsupported")
    elif hpx_version is not None or requested is None or effective > requested:
        raise ValidationError(f"{where} parallel worker evidence is inconsistent")
    return executor


def canonical_run_environment(executor: dict[str, Any]) -> dict[str, Any]:
    """Return the closed child environment contract for one executor."""

    variables = {"LC_ALL": "C"}
    if executor["kind"] == "openmp":
        requested = executor["requested_workers"]
        if isinstance(requested, bool) or not isinstance(requested, int) or requested < 1:
            raise ValidationError("OpenMP run environment needs a positive worker count")
        variables.update(
            {
                "OMP_DYNAMIC": "FALSE",
                "OMP_NUM_THREADS": str(requested),
            }
        )
    identity = {
        "policy_id": ENVIRONMENT_POLICY_ID,
        "variables": variables,
    }
    return {**identity, "sha256": canonical_sha256(identity)}


def _validate_environment(
    value: Any, executor: dict[str, Any], where: str
) -> dict[str, Any]:
    environment = _exact_keys(value, _ENVIRONMENT_KEYS, where)
    _string(environment["policy_id"], f"{where}.policy_id")
    variables = environment["variables"]
    if not isinstance(variables, dict):
        raise ValidationError(f"{where}.variables must be an object")
    for key, variable_value in variables.items():
        _string(key, f"{where}.variables key")
        _string(variable_value, f"{where}.variables.{key}")
    _hash(environment["sha256"], f"{where}.sha256")
    identity = {
        "policy_id": environment["policy_id"],
        "variables": variables,
    }
    if environment["sha256"] != canonical_sha256(identity):
        raise ValidationError(f"{where} SHA-256 is not canonical")
    expected = canonical_run_environment(executor)
    if environment != expected:
        raise ValidationError(f"{where} disagrees with the sanitized executor policy")
    return environment


def _validate_run(
    value: Any,
    index: int,
    builds: dict[str, dict[str, Any]],
    implementations: dict[str, dict[str, Any]],
) -> dict[str, Any]:
    where = f"manifest.runs[{index}]"
    run = _exact_keys(value, _RUN_KEYS, where)
    _string(run["id"], f"{where}.id")
    build_id = _string(run["build_id"], f"{where}.build_id")
    if build_id not in builds:
        raise ValidationError(f"{where}.build_id is unknown")
    executor = _validate_executor(run["executor"], f"{where}.executor")
    parse_cpu_affinity_ranges(run["affinity"], where=f"{where}.affinity")
    record_kinds = _unique_strings(
        run["record_kinds"], f"{where}.record_kinds", allowed=RECORD_KINDS
    )
    expected_order = [kind for kind in RECORD_KINDS if kind in record_kinds]
    if record_kinds != expected_order:
        raise ValidationError(f"{where}.record_kinds must use canonical order")
    _validate_environment(run["environment"], executor, f"{where}.environment")
    build = builds[build_id]
    implementation = implementations[build["implementation_id"]]
    if executor["kind"] not in implementation["capabilities"]["executor_kinds"]:
        raise ValidationError(f"{where}.executor.kind is not implemented")
    allowed_executor_kinds = {
        "none": {"sequenced"},
        "openmp": {"openmp"},
        "hpx": {"sequenced", "hpx"},
    }[build["task_runtime"]]
    if executor["kind"] not in allowed_executor_kinds:
        raise ValidationError(f"{where}.executor.kind disagrees with task_runtime")
    runtime = build["provenance"]["runtime"]
    if executor["kind"] == "hpx":
        if runtime is None or executor["hpx_version"] != runtime["version"]:
            raise ValidationError(
                f"{where}.executor.hpx_version disagrees with the HPX build runtime"
            )
    instrumentation = build["instrumentation_kind"]
    if instrumentation == "profiling" and record_kinds != ["profile"]:
        raise ValidationError(
            f"{where} profiling builds require exactly the profile record kind"
        )
    if instrumentation == "none" and "profile" in record_kinds:
        raise ValidationError(
            f"{where} uninstrumented builds cannot publish profile records"
        )
    return run


def _validate_scope_contract(value: Any, index: int) -> dict[str, Any]:
    where = f"manifest.scope_contracts[{index}]"
    scope = _exact_keys(value, _SCOPE_CONTRACT_KEYS, where)
    scope_id = _string(scope["id"], f"{where}.id")
    if scope_id not in SCOPE_CONTRACTS:
        raise ValidationError(f"{where}.id is unsupported")
    expected = SCOPE_CONTRACTS[scope_id]
    for key in ("setup_stages", "timed_stages", "post_validation_stages"):
        _unique_strings(scope[key], f"{where}.{key}")
        if scope[key] != expected[key]:
            raise ValidationError(f"{where}.{key} disagrees with the fixed boundary")
    if _boolean(scope["candidate_only"], f"{where}.candidate_only") != expected["candidate_only"]:
        raise ValidationError(f"{where}.candidate_only disagrees with the fixed boundary")
    return scope


def _validate_comparison(
    value: Any,
    index: int,
    runs: dict[str, dict[str, Any]],
    builds: dict[str, dict[str, Any]],
    implementations: dict[str, dict[str, Any]],
) -> dict[str, Any]:
    where = f"manifest.comparisons[{index}]"
    comparison = _exact_keys(value, _COMPARISON_KEYS, where)
    _string(comparison["id"], f"{where}.id")
    comparison_class = comparison["comparison_class"]
    if comparison_class in HISTORICAL_COMPARISON_CLASSES:
        raise ValidationError(
            f"{where}.comparison_class is historical and cannot be an ordinary run comparison"
        )
    if comparison_class not in COMPARISON_CLASSES:
        raise ValidationError(f"{where}.comparison_class is unsupported")
    target_id = _string(comparison["target_run_id"], f"{where}.target_run_id")
    if target_id not in runs:
        raise ValidationError(f"{where}.target_run_id is unknown")
    if "timing" not in runs[target_id]["record_kinds"]:
        raise ValidationError(f"{where}.target_run_id must be timing-capable")
    reference_id = comparison["reference_run_id"]
    if comparison_class == "candidate_only":
        if reference_id is not None:
            raise ValidationError(f"{where}.reference_run_id must be null for candidate_only")
    else:
        reference_id = _string(reference_id, f"{where}.reference_run_id")
        if reference_id not in runs or reference_id == target_id:
            raise ValidationError(f"{where}.reference_run_id is invalid")
        if "timing" not in runs[reference_id]["record_kinds"]:
            raise ValidationError(f"{where}.reference_run_id must be timing-capable")
    scopes = _unique_strings(
        comparison["scope_contract_ids"],
        f"{where}.scope_contract_ids",
        allowed=SCOPES,
    )
    require_input = _boolean(
        comparison["require_timed_input_identity"],
        f"{where}.require_timed_input_identity",
    )
    require_admission = _boolean(
        comparison["require_common_resource_admission"],
        f"{where}.require_common_resource_admission",
    )
    _string(comparison["semantic_equivalence_class"], f"{where}.semantic_equivalence_class")
    if comparison_class == "raw_exact_input" and (not require_input or require_admission):
        raise ValidationError(f"{where} raw comparisons require only timed-input identity")
    if comparison_class == "certified_common_admission" and not require_admission:
        raise ValidationError(f"{where} certified comparisons require common admission")
    if comparison_class not in GATING_COMPARISON_CLASSES and (require_input or require_admission):
        raise ValidationError(f"{where} non-gating comparisons cannot require gating evidence")
    target_build = builds[runs[target_id]["build_id"]]
    target_impl = implementations[target_build["implementation_id"]]
    for scope in scopes:
        if scope not in target_impl["capabilities"]["scope_contract_ids"]:
            raise ValidationError(f"{where} target does not support scope {scope}")
        if SCOPE_CONTRACTS[scope]["candidate_only"] and comparison_class != "candidate_only":
            raise ValidationError(f"{where} full_pipeline must be candidate_only")
    if reference_id is not None:
        reference_build = builds[runs[reference_id]["build_id"]]
        reference_impl = implementations[reference_build["implementation_id"]]
        for scope in scopes:
            if scope not in reference_impl["capabilities"]["scope_contract_ids"]:
                raise ValidationError(f"{where} reference does not support scope {scope}")
    return comparison


def _validate_measurement_tool(value: Any, index: int) -> dict[str, Any]:
    where = f"manifest.measurement_tools[{index}]"
    tool = _exact_keys(value, _MEASUREMENT_TOOL_KEYS, where)
    _string(tool["id"], f"{where}.id")
    if tool["adapter_kind"] != "gnu-time-v1":
        raise ValidationError(f"{where}.adapter_kind is unsupported")
    if tool["invocation"] != ["-v", "-o", "{report}", "--"]:
        raise ValidationError(f"{where}.invocation must use the GNU Time v1 contract")
    absolute = _absolute_path(tool["absolute_path"], f"{where}.absolute_path")
    resolved = _absolute_path(tool["resolved_path"], f"{where}.resolved_path")
    if Path(absolute) != Path(resolved):
        raise ValidationError(f"{where} absolute and resolved paths must agree")
    _string(tool["version"], f"{where}.version")
    _hash(tool["version_output_sha256"], f"{where}.version_output_sha256")
    _hash(tool["binary_sha256"], f"{where}.binary_sha256")
    if tool["native_unit"] != "KiB":
        raise ValidationError(f"{where}.native_unit must be KiB")
    return tool


def _validate_selected_leaf(
    *,
    run: dict[str, Any],
    case_id: Any,
    scope: Any,
    record_kind: str,
    cases: dict[str, dict[str, Any]],
    builds: dict[str, dict[str, Any]],
    implementations: dict[str, dict[str, Any]],
    expected_invalid: Collection[str],
    where: str,
) -> tuple[str, str]:
    selected_case = _string(case_id, f"{where}.case_id")
    if selected_case not in cases:
        raise ValidationError(f"{where}.case_id is unknown")
    selected_scope = _string(scope, f"{where}.scope_contract_id")
    if selected_scope not in SCOPES:
        raise ValidationError(f"{where}.scope_contract_id is unsupported")
    if record_kind not in run["record_kinds"]:
        raise ValidationError(f"{where}.run_id does not declare {record_kind}")
    build = builds[run["build_id"]]
    implementation = implementations[build["implementation_id"]]
    if selected_scope not in implementation["capabilities"]["scope_contract_ids"]:
        raise ValidationError(f"{where} selects an unsupported scope")
    if expects_admission_error(cases[selected_case], selected_scope, expected_invalid):
        raise ValidationError(f"{where} selects an expected-invalid leaf")
    return selected_case, selected_scope


def _validate_rss_plan(
    value: Any,
    index: int,
    *,
    runs: dict[str, dict[str, Any]],
    builds: dict[str, dict[str, Any]],
    implementations: dict[str, dict[str, Any]],
    cases: dict[str, dict[str, Any]],
    expected_invalid: Collection[str],
    tools: dict[str, dict[str, Any]],
) -> dict[str, Any]:
    where = f"manifest.rss_plans[{index}]"
    plan = _exact_keys(value, _RSS_PLAN_KEYS, where)
    _string(plan["id"], f"{where}.id")
    run_id = _string(plan["run_id"], f"{where}.run_id")
    if run_id not in runs:
        raise ValidationError(f"{where}.run_id is unknown")
    _validate_selected_leaf(
        run=runs[run_id],
        case_id=plan["case_id"],
        scope=plan["scope_contract_id"],
        record_kind="rss",
        cases=cases,
        builds=builds,
        implementations=implementations,
        expected_invalid=expected_invalid,
        where=where,
    )
    _integer(plan["pair_count"], f"{where}.pair_count", 1)
    tool_id = _string(plan["measurement_tool_id"], f"{where}.measurement_tool_id")
    if tool_id not in tools:
        raise ValidationError(f"{where}.measurement_tool_id is unknown")
    if plan["launch_order"] != RSS_LAUNCH_ORDER:
        raise ValidationError(f"{where}.launch_order is unsupported")
    control = _exact_keys(
        plan["control_contract"], _RSS_CONTROL_KEYS, f"{where}.control_contract"
    )
    expected_control = {
        "schema_version": RSS_CONTROL_SCHEMA,
        "input_admission": True,
        "runtime_initialization": True,
        "execution_count": 0,
        "validation_count": 0,
    }
    if control != expected_control:
        raise ValidationError(f"{where}.control_contract is not the fixed no-work control")
    return plan


def _validate_profile_plan(
    value: Any,
    index: int,
    *,
    runs: dict[str, dict[str, Any]],
    builds: dict[str, dict[str, Any]],
    implementations: dict[str, dict[str, Any]],
    cases: dict[str, dict[str, Any]],
    expected_invalid: Collection[str],
) -> dict[str, Any]:
    where = f"manifest.profile_plans[{index}]"
    plan = _exact_keys(value, _PROFILE_PLAN_KEYS, where)
    _string(plan["id"], f"{where}.id")
    run_id = _string(plan["run_id"], f"{where}.run_id")
    if run_id not in runs:
        raise ValidationError(f"{where}.run_id is unknown")
    _validate_selected_leaf(
        run=runs[run_id],
        case_id=plan["case_id"],
        scope=plan["scope_contract_id"],
        record_kind="profile",
        cases=cases,
        builds=builds,
        implementations=implementations,
        expected_invalid=expected_invalid,
        where=where,
    )
    profiler = _exact_keys(plan["profiler"], _PROFILER_KEYS, f"{where}.profiler")
    if (
        profiler["name"] != "caliper"
        or profiler["sidecar_schema_version"] != PROFILE_SIDECAR_SCHEMA_VERSION
        or profiler["format"] != "cali"
    ):
        raise ValidationError(f"{where}.profiler is unsupported")
    _hash(profiler["configuration_sha256"], f"{where}.profiler.configuration_sha256")
    shard = _exact_keys(
        plan["process_shard"], _PROCESS_SHARD_KEYS, f"{where}.process_shard"
    )
    mpi_enabled = _boolean(shard["mpi_enabled"], f"{where}.process_shard.mpi_enabled")
    rank = _integer(shard["rank"], f"{where}.process_shard.rank")
    size = _integer(shard["size"], f"{where}.process_shard.size", 1)
    if rank >= size or (not mpi_enabled and (rank != 0 or size != 1)):
        raise ValidationError(f"{where}.process_shard is inconsistent")
    return plan


def _validate_optional_unique_records(
    values: Any,
    where: str,
    validator: Callable[[Any, int], dict[str, Any]],
) -> tuple[list[dict[str, Any]], dict[str, dict[str, Any]]]:
    if not isinstance(values, list):
        raise ValidationError(f"{where} must be an array")
    records: list[dict[str, Any]] = []
    by_id: dict[str, dict[str, Any]] = {}
    for index, value in enumerate(values):
        record = validator(value, index)
        record_id = record["id"]
        if record_id in by_id:
            raise ValidationError(f"duplicate {where} id: {record_id}")
        by_id[record_id] = record
        records.append(record)
    return records, by_id


def _unique_records(
    values: Any, where: str, validator: Callable[[Any, int], dict[str, Any]]
) -> tuple[list[dict[str, Any]], dict[str, dict[str, Any]]]:
    if not isinstance(values, list) or not values:
        raise ValidationError(f"{where} must be a non-empty array")
    records: list[dict[str, Any]] = []
    by_id: dict[str, dict[str, Any]] = {}
    for index, value in enumerate(values):
        record = validator(value, index)
        record_id = record["id"]
        if record_id in by_id:
            raise ValidationError(f"duplicate {where} id: {record_id}")
        by_id[record_id] = record
        records.append(record)
    return records, by_id


def _comparison_build_environment(build: dict[str, Any]) -> dict[str, Any]:
    provenance = build["provenance"]
    build_provenance = provenance["build"]
    return {
        "host": provenance["host"],
        "compiler": provenance["compiler"],
        "build": {
            key: build_provenance[key]
            for key in (
                "build_type",
                "configure_release_flags",
                "release_flags",
                "cmake_generator",
                "vcpkg_toolchain_file",
                "vcpkg_target_triplet",
            )
        },
    }


def _validate_manifest(value: Any, manifest_path: Path) -> dict[str, Any]:
    manifest = _exact_keys(value, _MANIFEST_KEYS, "manifest")
    if manifest["schema_version"] != SCHEMA_VERSION:
        raise ValidationError(f"manifest.schema_version must be {SCHEMA_VERSION}")
    _string(manifest["campaign_id"], "manifest.campaign_id")
    generator = _exact_keys(
        manifest["input_generator"],
        _INPUT_GENERATOR_KEYS,
        "manifest.input_generator",
    )
    if generator["implementation_id"] != "native-input-generator":
        raise ValidationError(
            "manifest input generator implementation must be native-input-generator"
        )
    _git_commit(generator["commit"], "manifest.input_generator.commit")
    _git_commit(generator["tree"], "manifest.input_generator.tree")
    for key in (
        "source_inventory_sha256",
        "build_identity_sha256",
        "dependency_identity_sha256",
        "binary_sha256",
        "stamp_sha256",
    ):
        _hash(generator[key], f"manifest.input_generator.{key}")
    if manifest["mode"] != "canonical":
        raise ValidationError("manifest.mode must be canonical")
    _integer(manifest["warmup_count"], "manifest.warmup_count")
    sample_count = _integer(manifest["sample_count"], "manifest.sample_count", 1)
    if sample_count % 2 == 0:
        raise ValidationError("manifest.sample_count must be odd")

    corpus, corpus_cases, derived_invalid = _validate_corpus(manifest["corpus"], manifest_path)
    cases = manifest["cases"]
    if not isinstance(cases, list) or not cases:
        raise ValidationError("manifest.cases must be a non-empty array")
    seen_cases: set[str] = set()
    for index, value_case in enumerate(cases):
        case = _validate_case(value_case, f"manifest.cases[{index}]")
        if case["case_id"] in seen_cases:
            raise ValidationError(f"duplicate manifest case: {case['case_id']}")
        seen_cases.add(case["case_id"])
    if cases != corpus_cases:
        raise ValidationError("manifest.cases disagree with the hashed corpus")
    if (
        not isinstance(manifest["expected_invalid"], dict)
        or manifest["expected_invalid"] != derived_invalid
    ):
        raise ValidationError("manifest.expected_invalid disagrees with corpus evidence")
    cases_by_id = {case["case_id"]: case for case in cases}

    implementation_records, implementations = _unique_records(
        manifest["implementations"], "manifest.implementations", _validate_implementation
    )
    build_records, builds = _unique_records(
        manifest["builds"],
        "manifest.builds",
        lambda item, index: _validate_build(item, index, implementations),
    )
    run_records, runs = _unique_records(
        manifest["runs"],
        "manifest.runs",
        lambda item, index: _validate_run(item, index, builds, implementations),
    )
    scope_records, scopes = _unique_records(
        manifest["scope_contracts"], "manifest.scope_contracts", _validate_scope_contract
    )
    if tuple(scope["id"] for scope in scope_records) != SCOPES:
        raise ValidationError(f"manifest.scope_contracts must be ordered as {list(SCOPES)!r}")
    comparison_records, comparisons = _unique_records(
        manifest["comparisons"],
        "manifest.comparisons",
        lambda item, index: _validate_comparison(item, index, runs, builds, implementations),
    )

    measurement_tool_records, measurement_tools = _validate_optional_unique_records(
        manifest["measurement_tools"],
        "manifest.measurement_tools",
        _validate_measurement_tool,
    )
    rss_records, rss_plans = _validate_optional_unique_records(
        manifest["rss_plans"],
        "manifest.rss_plans",
        lambda item, index: _validate_rss_plan(
            item,
            index,
            runs=runs,
            builds=builds,
            implementations=implementations,
            cases=cases_by_id,
            expected_invalid=manifest["expected_invalid"],
            tools=measurement_tools,
        ),
    )
    profile_records, profile_plans = _validate_optional_unique_records(
        manifest["profile_plans"],
        "manifest.profile_plans",
        lambda item, index: _validate_profile_plan(
            item,
            index,
            runs=runs,
            builds=builds,
            implementations=implementations,
            cases=cases_by_id,
            expected_invalid=manifest["expected_invalid"],
        ),
    )
    duplicate_plan_ids = set(rss_plans) & set(profile_plans)
    if duplicate_plan_ids:
        raise ValidationError(
            f"measurement plan IDs must be globally unique: {sorted(duplicate_plan_ids)}"
        )
    profile_groups: dict[str, tuple[int, list[int]]] = {}
    for profile_plan in profile_records:
        shard = profile_plan["process_shard"]
        group_id = canonical_sha256(
            {
                "run_id": profile_plan["run_id"],
                "case_id": profile_plan["case_id"],
                "scope_contract_id": profile_plan["scope_contract_id"],
                "profiler": profile_plan["profiler"],
                "mpi_enabled": shard["mpi_enabled"],
                "size": shard["size"],
            }
        )
        size, ranks = profile_groups.setdefault(group_id, (shard["size"], []))
        if size != shard["size"]:
            raise ValidationError("profile process group size is inconsistent")
        ranks.append(shard["rank"])
    for size, ranks in profile_groups.values():
        if sorted(ranks) != list(range(size)):
            raise ValidationError("profile process group must declare complete ranks")
    rss_run_ids = {plan["run_id"] for plan in rss_records}
    profile_run_ids = {plan["run_id"] for plan in profile_records}
    for run in run_records:
        if ("rss" in run["record_kinds"]) != (run["id"] in rss_run_ids):
            raise ValidationError(
                f"run {run['id']} RSS capability requires at least one explicit plan"
            )
        if ("profile" in run["record_kinds"]) != (run["id"] in profile_run_ids):
            raise ValidationError(
                f"run {run['id']} profile capability requires at least one explicit plan"
            )
    referenced_tools = {plan["measurement_tool_id"] for plan in rss_records}
    if referenced_tools != set(measurement_tools):
        raise ValidationError("measurement tools must be referenced by RSS plans")

    for comparison in comparison_records:
        if comparison["comparison_class"] not in GATING_COMPARISON_CLASSES:
            continue
        reference = builds[runs[comparison["reference_run_id"]]["build_id"]]
        target = builds[runs[comparison["target_run_id"]]["build_id"]]
        if _comparison_build_environment(reference) != _comparison_build_environment(target):
            raise ValidationError(
                f"comparison {comparison['id']} has incompatible build environments"
            )

    artifacts = manifest["artifacts"]
    if not isinstance(artifacts, list):
        raise ValidationError("manifest.artifacts must be an array")
    artifact_ids: set[str] = set()
    for index, value_artifact in enumerate(artifacts):
        where = f"manifest.artifacts[{index}]"
        artifact = _exact_keys(value_artifact, _ARTIFACT_KEYS, where)
        artifact_id = _string(artifact["id"], f"{where}.id")
        if artifact_id in artifact_ids:
            raise ValidationError(f"duplicate manifest.artifacts id: {artifact_id}")
        artifact_ids.add(artifact_id)
        if artifact["record_kind"] != "historical_input":
            raise ValidationError(f"{where}.record_kind must be historical_input")
        artifact_path = Path(_string(artifact["path"], f"{where}.path"))
        expected_bytes = _integer(artifact["bytes"], f"{where}.bytes", 1)
        expected_hash = _hash(artifact["sha256"], f"{where}.sha256")
        source_kind = artifact["source_kind"]
        if source_kind not in HISTORICAL_SOURCE_KINDS:
            raise ValidationError(f"{where}.source_kind is unsupported")
        if artifact["parser_version"] != HISTORICAL_PARSER_VERSION:
            raise ValidationError(f"{where}.parser_version is unsupported")
        comparison_class = artifact["comparison_class"]
        legal_classes = {
            "catch2_xml": {"trend_only_non_comparable"},
            "historical_jsonl": {"historical_non_comparable"},
            "normalized_jsonl": set(HISTORICAL_COMPARISON_CLASSES),
        }[source_kind]
        if comparison_class not in legal_classes:
            raise ValidationError(
                f"{where}.classification disagrees with historical source_kind"
            )
        if not artifact_path.is_absolute():
            artifact_path = manifest_path.parent / artifact_path
        try:
            actual_bytes = artifact_path.stat().st_size
        except OSError as error:
            raise ValidationError(
                f"cannot stat historical artifact {artifact_path}: {error}"
            ) from error
        if actual_bytes != expected_bytes:
            raise ValidationError(
                f"{where}.bytes disagrees with the historical artifact"
            )
        if _sha256_file(artifact_path, "historical artifact") != expected_hash:
            raise ValidationError(
                f"{where}.hash disagrees with the historical artifact"
            )

    manifest["corpus"] = corpus
    manifest["implementations"] = implementation_records
    manifest["builds"] = build_records
    manifest["runs"] = run_records
    manifest["scope_contracts"] = scope_records
    manifest["comparisons"] = comparison_records
    manifest["measurement_tools"] = measurement_tool_records
    manifest["rss_plans"] = rss_records
    manifest["profile_plans"] = profile_records
    if not comparisons or not scopes:
        raise ValidationError("manifest comparisons and scope contracts must not be empty")
    return manifest


def _validate_nullable_fields(
    value: Any, fields: tuple[str, ...], where: str
) -> dict[str, Any]:
    result = _exact_keys(value, set(fields), where)
    integer_fields = set(TASK_POLICY_FIELDS) | {
        "logical_work",
        "work_limit",
        "workspace_limit_bytes",
        "gamma_count",
    }
    for field in fields:
        item = result[field]
        if item is None:
            continue
        if field == "policy_id":
            _string(item, f"{where}.{field}")
        elif field == "admitted":
            _boolean(item, f"{where}.{field}")
        elif field == "forward_reference_role":
            if item not in FORWARD_REFERENCE_ROLES:
                raise ValidationError(
                    f"{where}.{field} must name a supported reference role"
                )
        elif field in integer_fields:
            _integer(item, f"{where}.{field}")
        else:
            _finite_number(item, f"{where}.{field}")
    return result


def missing_evidence_paths(row: dict[str, Any]) -> list[str]:
    missing: list[str] = []
    if row["timed_input_sha256"] is None:
        missing.append("timed_input_sha256")
    for field in ("requested_workers", "scheduler", "pool"):
        if row["executor"][field] is None:
            missing.append(f"executor.{field}")
    for group, fields in (
        ("task_policy", TASK_POLICY_FIELDS),
        ("resource_policy", RESOURCE_POLICY_FIELDS),
        ("correctness", CORRECTNESS_FIELDS),
    ):
        for field in fields:
            if row[group][field] is None:
                missing.append(f"{group}.{field}")
    return sorted(missing)


def median_and_mad(samples: Iterable[int]) -> tuple[int, int]:
    values = list(samples)
    median = statistics.median(values)
    deviations = [abs(value - median) for value in values]
    return int(median), int(statistics.median(deviations))


def _validate_row_corpus(value: Any, manifest: dict[str, Any], where: str) -> None:
    row_corpus = _exact_keys(value, _ROW_CORPUS_KEYS, where)
    expected = {key: manifest["corpus"][key] for key in _ROW_CORPUS_KEYS}
    if row_corpus != expected:
        raise ValidationError(f"{where} disagrees with manifest.corpus")


def _validate_row(
    value: Any,
    line_number: int,
    manifest: dict[str, Any],
    implementations: dict[str, dict[str, Any]],
    builds: dict[str, dict[str, Any]],
    runs: dict[str, dict[str, Any]],
    cases: dict[str, dict[str, Any]],
) -> tuple[dict[str, Any], tuple[str, str, str]]:
    where = f"row {line_number}"
    row = _exact_keys(value, _ROW_KEYS, where)
    if row["schema_version"] != SCHEMA_VERSION:
        raise ValidationError(f"{where}.schema_version must be {SCHEMA_VERSION}")
    if row["record_kind"] != "timing":
        raise ValidationError(f"{where}.record_kind must be timing")
    run_id = _string(row["run_id"], f"{where}.run_id")
    if run_id not in runs:
        raise ValidationError(f"{where}.run_id is unknown")
    run = runs[run_id]
    if "timing" not in run["record_kinds"]:
        raise ValidationError(f"{where}.run_id is not timing-capable")
    build = builds[run["build_id"]]
    implementation = implementations[build["implementation_id"]]
    if row["build_id"] != build["id"]:
        raise ValidationError(f"{where}.build_id disagrees with run")
    if row["implementation_id"] != implementation["id"]:
        raise ValidationError(f"{where}.implementation_id disagrees with build")
    if row["build_stamp_sha256"] != build["build_stamp_sha256"]:
        raise ValidationError(f"{where}.build_stamp_sha256 disagrees with build")
    _hash(row["build_stamp_sha256"], f"{where}.build_stamp_sha256")
    expected_provenance = canonical_sha256(
        {"implementation": implementation, "build": build, "run": run}
    )
    if row["provenance_sha256"] != expected_provenance:
        raise ValidationError(f"{where}.provenance_sha256 disagrees with run identity")
    _validate_row_corpus(row["corpus"], manifest, f"{where}.corpus")
    case_id = _string(row["case_id"], f"{where}.case_id")
    if case_id not in cases:
        raise ValidationError(f"{where}.case_id is unknown")
    case = cases[case_id]
    for field in ("family", "source_basis", "degree"):
        if row[field] != case[field]:
            raise ValidationError(f"{where}.{field} disagrees with case")
    scope = row["scope_contract_id"]
    if scope not in SCOPES or row["scope"] != scope:
        raise ValidationError(f"{where}.scope must equal a supported scope_contract_id")
    if scope not in implementation["capabilities"]["scope_contract_ids"]:
        raise ValidationError(f"{where} uses an unsupported implementation scope")
    if row["mode"] != "canonical":
        raise ValidationError(f"{where}.mode must be canonical")
    timed_input = row["timed_input_sha256"]
    if timed_input is not None:
        _hash(timed_input, f"{where}.timed_input_sha256")
    executor = _validate_executor(row["executor"], f"{where}.executor")
    if executor != run["executor"]:
        raise ValidationError(f"{where}.executor disagrees with run")
    task_policy = _validate_nullable_fields(
        row["task_policy"], TASK_POLICY_FIELDS, f"{where}.task_policy"
    )
    resource_policy = _validate_nullable_fields(
        row["resource_policy"], RESOURCE_POLICY_FIELDS, f"{where}.resource_policy"
    )
    correctness = _validate_nullable_fields(
        row["correctness"], CORRECTNESS_FIELDS, f"{where}.correctness"
    )
    capabilities = implementation["capabilities"]["evidence"]
    for group_name, group, fields in (
        ("task_policy", task_policy, TASK_POLICY_FIELDS),
        ("resource_policy", resource_policy, RESOURCE_POLICY_FIELDS),
        ("correctness", correctness, CORRECTNESS_FIELDS),
    ):
        supported = set(capabilities[group_name])
        for field in fields:
            if field not in supported and group[field] is not None:
                raise ValidationError(f"{where}.{group_name}.{field} is not supported")

    unavailable = _unique_strings(
        row["unavailable_evidence"],
        f"{where}.unavailable_evidence",
        allow_empty=True,
    )
    if unavailable != sorted(unavailable):
        raise ValidationError(f"{where}.unavailable_evidence must be sorted")
    if unavailable != missing_evidence_paths(row):
        raise ValidationError(
            f"{where}.unavailable_evidence must exactly name absent optional evidence"
        )

    if _integer(row["warmup_count"], f"{where}.warmup_count") != manifest["warmup_count"]:
        raise ValidationError(f"{where}.warmup_count disagrees with manifest")
    if _integer(row["sample_count"], f"{where}.sample_count", 1) != manifest["sample_count"]:
        raise ValidationError(f"{where}.sample_count disagrees with manifest")
    status = row["status"]
    if status not in {"ok", "error", "unsupported"}:
        raise ValidationError(f"{where}.status is unsupported")
    if status == "ok":
        if row["error_stage"] is not None:
            raise ValidationError(f"{where}.error_stage must be null for status ok")
        if row["error_code"] is not None:
            raise ValidationError(f"{where}.error_code must be null for status ok")
        samples = row["duration_samples_ns"]
        if not isinstance(samples, list) or len(samples) != manifest["sample_count"]:
            raise ValidationError(f"{where}.duration_samples_ns has the wrong count")
        for index, sample in enumerate(samples):
            _integer(sample, f"{where}.duration_samples_ns[{index}]", 1)
        median, mad = median_and_mad(samples)
        if row["median_ns"] != median or row["duration_ns"] != median:
            raise ValidationError(f"{where} median fields disagree with raw samples")
        if row["mad_ns"] != mad:
            raise ValidationError(f"{where}.mad_ns must be the unscaled MAD")
        if scope == "forward_only":
            if correctness["forward_error_linf"] is None:
                raise ValidationError(
                    f"{where}.correctness.forward_error_linf is required for forward_only"
                )
            if correctness["forward_reference_role"] is None:
                raise ValidationError(
                    f"{where}.correctness.forward_reference_role is required for forward_only"
                )
        elif correctness["forward_reference_role"] is not None:
            raise ValidationError(
                f"{where}.correctness.forward_reference_role must be null outside forward_only"
            )
    else:
        _string(row["error_stage"], f"{where}.error_stage")
        _string(row["error_code"], f"{where}.error_code")
        if status == "unsupported" and row["error_stage"] != "environment":
            raise ValidationError(f"{where} unsupported rows must fail environment")
        for field in ("duration_ns", "median_ns", "mad_ns"):
            if row[field] is not None:
                raise ValidationError(f"{where}.{field} must be null for {status}")
        if row["duration_samples_ns"] != []:
            raise ValidationError(f"{where}.duration_samples_ns must be empty")
        if any(value is not None for value in correctness.values()):
            raise ValidationError(f"{where}.correctness must be unavailable for {status}")
    timestamp = row["timestamp_utc"]
    if not isinstance(timestamp, str) or _TIMESTAMP_RE.fullmatch(timestamp) is None:
        raise ValidationError(f"{where}.timestamp_utc must use UTC second precision")
    return row, (run_id, case_id, scope)


def expects_admission_error(
    case: dict[str, Any], scope: str, expected_invalid: Collection[str]
) -> bool:
    return case["case_id"] in expected_invalid and (
        scope in {"inverse_only", "completion_inverse", "validated_roundtrip"}
        or (scope == "full_pipeline" and case["solver_route"] == "controls")
    )


def _validate_raw_comparison_inputs(
    manifest: dict[str, Any], rows: Collection[dict[str, Any]]
) -> None:
    row_index = {
        (row["run_id"], row["case_id"], row["scope_contract_id"]): row
        for row in rows
    }
    for comparison in manifest["comparisons"]:
        if comparison["comparison_class"] != "raw_exact_input":
            continue
        for case in manifest["cases"]:
            for scope in comparison["scope_contract_ids"]:
                reference = row_index.get(
                    (comparison["reference_run_id"], case["case_id"], scope)
                )
                target = row_index.get(
                    (comparison["target_run_id"], case["case_id"], scope)
                )
                if reference is None or target is None:
                    continue
                if reference["status"] != "ok" or target["status"] != "ok":
                    continue
                reference_hash = reference["timed_input_sha256"]
                target_hash = target["timed_input_sha256"]
                if reference_hash is None or reference_hash != target_hash:
                    raise ValidationError(
                        f"comparison {comparison['id']} requires equal non-null "
                        f"timed_input_sha256 for {case['case_id']}/{scope}"
                    )


def load_manifest(manifest_path: str | Path) -> dict[str, Any]:
    """Load and authoritatively validate one schema-0.4 campaign manifest."""

    manifest_file = Path(manifest_path)
    return _validate_manifest(_read_json(manifest_file), manifest_file)


def load_campaign(
    manifest_path: str | Path,
    results_path: str | Path,
    *,
    allow_partial: bool = False,
) -> Campaign:
    manifest = load_manifest(manifest_path)
    implementations = {item["id"]: item for item in manifest["implementations"]}
    builds = {item["id"]: item for item in manifest["builds"]}
    runs = {item["id"]: item for item in manifest["runs"]}
    cases = {item["case_id"]: item for item in manifest["cases"]}
    observed: set[tuple[str, str, str]] = set()
    rows: list[dict[str, Any]] = []
    for line_number, raw_row in enumerate(_read_jsonl(Path(results_path)), start=1):
        row, key = _validate_row(
            raw_row,
            line_number,
            manifest,
            implementations,
            builds,
            runs,
            cases,
        )
        if key in observed:
            raise ValidationError(
                f"duplicate row for run={key[0]} case_id={key[1]} scope={key[2]}"
            )
        observed.add(key)
        rows.append(row)
    expected = {
        (run["id"], case["case_id"], scope)
        for run in manifest["runs"]
        if "timing" in run["record_kinds"]
        for case in manifest["cases"]
        for scope in implementations[builds[run["build_id"]]["implementation_id"]][
            "capabilities"
        ]["scope_contract_ids"]
    }
    unexpected = observed - expected
    if unexpected:
        raise ValidationError(f"campaign has {len(unexpected)} unexpected rows")
    missing = expected - observed
    if missing and not allow_partial:
        raise ValidationError(f"campaign is missing {len(missing)} expected rows")
    _validate_raw_comparison_inputs(manifest, rows)
    return Campaign(manifest=manifest, rows=tuple(rows))
