#!/usr/bin/env python3
"""Fail-closed validation for the NLFT OpenMP campaign schema 0.2.0."""

from __future__ import annotations

import hashlib
import json
import math
import re
import statistics
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Iterable


SCHEMA_VERSION = "0.2.0"
SCOPES = (
    "inverse_only",
    "completion_inverse",
    "validated_roundtrip",
    "solver",
)
CONFIGURATIONS = (
    ("baseline", False, None),
    ("candidate_openmp_off", False, None),
    ("candidate_openmp_1", True, 1),
    ("candidate_openmp_2", True, 2),
    ("candidate_openmp_4", True, 4),
    ("candidate_openmp_8", True, 8),
    ("candidate_openmp_11", True, 11),
)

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
}
_IMPLEMENTATION_KEYS = {"label", "git_commit", "git_dirty"}
_CASE_KEYS = {"case_id", "family", "source_basis", "degree"}
_CONFIGURATION_KEYS = {
    "id",
    "run_id",
    "implementation",
    "openmp_available",
    "requested_threads",
    "provenance_sha256",
}
_MANIFEST_KEYS = {
    "schema_version",
    "campaign_id",
    "corpus",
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
    "phases",
}
_METRIC_KEYS = {
    "completion_error_l2",
    "inlft_error_l2",
    "inlft_error_linf",
    "gamma_count",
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
    "timestamp_utc",
}


class ValidationError(ValueError):
    """The campaign input does not satisfy the exact 0.2.0 contract."""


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


def _finite_number(value: Any, where: str, minimum: float = 0.0) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValidationError(f"{where} must be a finite number >= {minimum}")
    number = float(value)
    if not math.isfinite(number) or number < minimum:
        raise ValidationError(f"{where} must be a finite number >= {minimum}")
    return number


def _validate_corpus(corpus: Any, where: str) -> dict[str, Any]:
    result = _exact_keys(corpus, _CORPUS_KEYS, where)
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
    commit = result["git_commit"]
    if not isinstance(commit, str) or _GIT_COMMIT_RE.fullmatch(commit) is None:
        raise ValidationError(f"{where}.git_commit must be a lowercase Git hash")
    _boolean(result["git_dirty"], f"{where}.git_dirty")
    return result


def _validate_case(value: Any, where: str) -> dict[str, Any]:
    result = _exact_keys(value, _CASE_KEYS, where)
    _string(result["case_id"], f"{where}.case_id")
    _string(result["family"], f"{where}.family")
    _string(result["source_basis"], f"{where}.source_basis")
    _integer(result["degree"], f"{where}.degree", 0)
    return result


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    try:
        with path.open("rb") as source:
            for block in iter(lambda: source.read(1024 * 1024), b""):
                digest.update(block)
    except OSError as error:
        raise ValidationError(f"cannot read corpus {path}: {error}") from error
    return digest.hexdigest()


def _validate_manifest(manifest: Any, manifest_path: Path) -> dict[str, Any]:
    result = _exact_keys(manifest, _MANIFEST_KEYS, "manifest")
    if result["schema_version"] != SCHEMA_VERSION:
        raise ValidationError(f"manifest.schema_version must be {SCHEMA_VERSION}")
    _string(result["campaign_id"], "manifest.campaign_id")
    corpus = _validate_corpus(result["corpus"], "manifest.corpus")
    if result["scopes"] != list(SCOPES):
        raise ValidationError(f"manifest.scopes must be {list(SCOPES)!r}")
    if result["mode"] != "canonical":
        raise ValidationError("manifest.mode must be canonical")
    if result["warmup_count"] != 1:
        raise ValidationError("manifest.warmup_count must be 1")
    if result["sample_count"] != 5:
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

    configs = result["configurations"]
    if not isinstance(configs, list):
        raise ValidationError("manifest.configurations must be an array")
    if len(configs) != len(CONFIGURATIONS):
        raise ValidationError(
            f"manifest.configurations must contain {len(CONFIGURATIONS)} entries"
        )
    run_ids: set[str] = set()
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
        if checked["openmp_available"] is not expected_available:
            raise ValidationError(
                f"configuration {expected_id}.openmp_available has the wrong value"
            )
        if checked["requested_threads"] != expected_threads:
            raise ValidationError(
                f"configuration {expected_id}.requested_threads must be {expected_threads}"
            )
        _hash(
            checked["provenance_sha256"],
            f"configuration {expected_id}.provenance_sha256",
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
        corpus_path = manifest_path.parent / corpus_path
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
    return result


def median_and_mad(samples: Iterable[int]) -> tuple[int, int]:
    values = list(samples)
    median = statistics.median(values)
    deviations = [abs(value - median) for value in values]
    mad = statistics.median(deviations)
    return int(median), int(mad)


def _validate_route(
    value: Any, config: dict[str, Any], status: str, where: str
) -> dict[str, Any]:
    route = _exact_keys(value, _ROUTE_KEYS, where)
    if route["openmp_available"] is not config["openmp_available"]:
        raise ValidationError(f"{where}.openmp_available disagrees with manifest")
    if route["requested_threads"] != config["requested_threads"]:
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
    if route["task_cutoff_coefficients"] != 2048:
        raise ValidationError(f"{where}.task_cutoff_coefficients must be 2048")
    phases = route["phases"]
    if not isinstance(phases, list):
        raise ValidationError(f"{where}.phases must be an array")
    if any(not isinstance(phase, str) or not phase for phase in phases):
        raise ValidationError(f"{where}.phases entries must be non-empty strings")
    if len(phases) != len(set(phases)):
        raise ValidationError(f"{where}.phases must not contain duplicates")
    return route


def _validate_metrics(value: Any, where: str) -> dict[str, Any]:
    metrics = _exact_keys(value, _METRIC_KEYS, where)
    _finite_number(metrics["completion_error_l2"], f"{where}.completion_error_l2")
    _finite_number(metrics["inlft_error_l2"], f"{where}.inlft_error_l2")
    _finite_number(metrics["inlft_error_linf"], f"{where}.inlft_error_linf")
    _integer(metrics["gamma_count"], f"{where}.gamma_count")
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
    _validate_corpus(row["corpus"], f"{where}.corpus")
    if row["corpus"] != manifest["corpus"]:
        raise ValidationError(f"{where}.corpus disagrees with manifest")

    case_id = row["case_id"]
    if case_id not in cases:
        raise ValidationError(f"{where} has unknown case_id {case_id!r}")
    case = cases[case_id]
    for key in ("family", "source_basis", "degree"):
        if row[key] != case[key]:
            raise ValidationError(f"{where}.{key} disagrees with manifest")
    scope = row["scope"]
    if scope not in SCOPES:
        raise ValidationError(f"{where}.scope is not a supported timing scope")
    if row["mode"] != "canonical":
        raise ValidationError(f"{where}.mode must be canonical")
    if row["warmup_count"] != 1:
        raise ValidationError(f"{where}.warmup_count must be 1")
    if row["sample_count"] != 5:
        raise ValidationError(f"{where}.sample_count must be 5")
    status = row["status"]
    if status not in {"ok", "error", "unsupported"}:
        raise ValidationError(f"{where}.status is unsupported")
    _validate_route(
        row["execution_route"], config, status, f"{where}.execution_route"
    )
    if row["provenance_sha256"] != config["provenance_sha256"]:
        raise ValidationError(f"{where}.provenance_sha256 disagrees with manifest")
    _hash(row["provenance_sha256"], f"{where}.provenance_sha256")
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
        if row["median_ns"] != expected_median:
            raise ValidationError(
                f"{where}.median_ns must equal raw-sample median {expected_median}"
            )
        if row["duration_ns"] != expected_median:
            raise ValidationError(
                f"{where}.duration_ns must alias median_ns {expected_median}"
            )
        if row["mad_ns"] != expected_mad:
            raise ValidationError(
                f"{where}.mad_ns must equal unscaled raw-sample MAD {expected_mad}"
            )
        _validate_metrics(row["metrics"], f"{where}.metrics")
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


def load_campaign(
    manifest_path: str | Path,
    results_path: str | Path,
    *,
    allow_partial: bool = False,
) -> Campaign:
    """Load and validate a manifest plus raw JSONL measurements."""

    manifest_file = Path(manifest_path)
    results_file = Path(results_path)
    manifest = _validate_manifest(_read_json(manifest_file), manifest_file)
    raw_rows = _read_jsonl(results_file)
    configs = {config["id"]: config for config in manifest["configurations"]}
    cases = {case["case_id"]: case for case in manifest["cases"]}

    rows: list[dict[str, Any]] = []
    observed: set[tuple[str, str, str]] = set()
    for line_number, raw_row in enumerate(raw_rows, start=1):
        row, key = _validate_row(raw_row, line_number, manifest, configs, cases)
        if key in observed:
            raise ValidationError(
                "duplicate row for "
                f"configuration={key[0]} case_id={key[1]} scope={key[2]}"
            )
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
