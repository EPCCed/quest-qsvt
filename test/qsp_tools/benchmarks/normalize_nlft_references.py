#!/usr/bin/env python3
"""Normalize historical NLFT references without asserting cross-host parity."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from typing import Any, Iterable


SCHEMA_VERSION = "0.1.0"
PARSER_VERSION = "nlft-reference-normalizer-1"
CASE_COUNT = 62
PIPELINES = frozenset({"solver", "kernel"})
SOURCE_COMMIT_PATTERN = re.compile(r"[0-9a-f]{40}(?:[0-9a-f]{24})?")
SHA256_PATTERN = re.compile(r"[0-9a-f]{64}")
TREND_TEST_NAME = "Benchmark: Inverse Transformation"
TREND_ORDERS = (
    5,
    10,
    20,
    50,
    100,
    200,
    500,
    1000,
    2000,
    5000,
    10000,
    20000,
    50000,
    100000,
)
# Legacy values remain available under ``descriptive``. These exact paths name
# modern schema-0.4 evidence that the legacy boundary cannot establish.
CASE_UNAVAILABLE_EVIDENCE = tuple(
    sorted(
        {
            "build_id",
            "build_stamp_sha256",
            "corpus",
            "correctness.completion_error_l2",
            "correctness.forward_error_linf",
            "correctness.gamma_count",
            "correctness.inlft_error_l2",
            "correctness.inlft_error_linf",
            "correctness.solver_response_linf",
            "degree",
            "error_code",
            "error_stage",
            "executor",
            "family",
            "implementation_id",
            "mad_ns",
            "median_ns",
            "mode",
            "provenance_sha256",
            "resource_policy",
            "run_id",
            "sample_count",
            "scope",
            "scope_contract_id",
            "source_basis",
            "task_policy",
            "timed_input_sha256",
            "warmup_count",
        }
    )
)
TREND_UNAVAILABLE_EVIDENCE = tuple(
    sorted(
        {
            *CASE_UNAVAILABLE_EVIDENCE,
            "case_id",
            "duration_ns",
            "duration_samples_ns",
            "status",
            "timestamp_utc",
        }
    )
)

_SOURCE_INPUT_KEYS = frozenset(
    {
        "schema_version",
        "language",
        "pipeline",
        "case_id",
        "status",
        "duration_ns",
        "completion_error_l2",
        "inlft_error_l2",
        "inlft_error_linf",
        "gamma_count",
        "message",
        "tool_versions",
        "timestamp_utc",
        "repeat",
        "duration_samples_ns",
    }
)
_SOURCE_KEYS = frozenset({"path", "sha256", "bytes"})
_NORMALIZED_CASE_KEYS = frozenset(
    {
        "schema_version",
        "reference_kind",
        "comparison_class",
        "source",
        "language",
        "pipeline",
        "campaign_scope",
        "case_id",
        "status",
        "duration_ns",
        "duration_samples_ns",
        "metrics",
        "provenance",
    }
)
_NORMALIZED_CASE_METRIC_KEYS = frozenset(
    {
        "completion_error_l2",
        "inlft_error_l2",
        "inlft_error_linf",
        "gamma_count",
    }
)
_NORMALIZED_CASE_PROVENANCE_KEYS = frozenset(
    {
        "source_commit",
        "repository_dirty",
        "input_files_dirty",
        "host",
        "compiler_flags",
        "tool_versions",
        "timestamp_utc",
    }
)
_NORMALIZED_TREND_KEYS = frozenset(
    {
        "schema_version",
        "reference_kind",
        "comparison_class",
        "source",
        "campaign_scope",
        "order",
        "samples",
        "mean_ns",
        "mean_lower_ns",
        "mean_upper_ns",
        "confidence",
        "provenance",
    }
)
_NORMALIZED_TREND_PROVENANCE_KEYS = frozenset(
    {"source_commit", "host", "compiler_flags"}
)


class NormalizationError(RuntimeError):
    """A historical input is malformed or cannot be read."""


def _strict_json_object(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise NormalizationError(f"duplicate keys: {key}")
        result[key] = value
    return result


def _exact_object(value: Any, keys: frozenset[str], where: str) -> dict[str, Any]:
    if not isinstance(value, dict):
        raise NormalizationError(f"{where}: expected an object")
    unknown = set(value) - keys
    missing = keys - set(value)
    if unknown:
        raise NormalizationError(f"{where}: unknown keys: {sorted(unknown)}")
    if missing:
        raise NormalizationError(f"{where}: missing keys: {sorted(missing)}")
    return value


def _read_source(path: Path) -> tuple[bytes, dict[str, Any]]:
    try:
        content = path.read_bytes()
    except OSError as error:
        raise NormalizationError(f"cannot read {path}: {error}") from error
    return (
        content,
        {
            "path": path.name,
            "sha256": hashlib.sha256(content).hexdigest(),
            "bytes": len(content),
        },
    )


def _attested_source(
    path: Path, *, expected_bytes: int, expected_sha256: str
) -> tuple[bytes, dict[str, Any]]:
    if (
        not isinstance(expected_bytes, int)
        or isinstance(expected_bytes, bool)
        or expected_bytes <= 0
    ):
        raise NormalizationError("expected source byte count is invalid")
    if not isinstance(expected_sha256, str) or not SHA256_PATTERN.fullmatch(
        expected_sha256
    ):
        raise NormalizationError("expected source hash is invalid")
    content, source = _read_source(path)
    if source["bytes"] != expected_bytes:
        raise NormalizationError(
            f"{path}: source byte-count drift: expected {expected_bytes}, "
            f"observed {source['bytes']}"
        )
    if source["sha256"] != expected_sha256:
        raise NormalizationError(
            f"{path}: source hash drift: expected {expected_sha256}, "
            f"observed {source['sha256']}"
        )
    return content, source


def _reject_json_constant(value: str) -> None:
    raise NormalizationError(f"non-JSON numeric constant: {value}")


def _validate_embedded_source(value: Any, where: str) -> dict[str, Any]:
    source = _exact_object(value, _SOURCE_KEYS, where)
    path = source["path"]
    if not isinstance(path, str) or not path or Path(path).name != path:
        raise NormalizationError(f"{where}: path must be one file name")
    sha256 = source["sha256"]
    if not isinstance(sha256, str) or not SHA256_PATTERN.fullmatch(sha256):
        raise NormalizationError(f"{where}: sha256 is invalid")
    byte_count = source["bytes"]
    if (
        not isinstance(byte_count, int)
        or isinstance(byte_count, bool)
        or byte_count <= 0
    ):
        raise NormalizationError(f"{where}: bytes must be positive")
    return source


def _is_number(value: Any) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool)


def _validate_source_commit(source_commit: str | None) -> None:
    if source_commit is None or not SOURCE_COMMIT_PATTERN.fullmatch(source_commit):
        raise NormalizationError(
            "qsvt_paper_commit must be a full lowercase Git object ID"
        )


def _git(repository: Path, *arguments: str) -> subprocess.CompletedProcess[bytes]:
    try:
        return subprocess.run(
            ["git", "-C", str(repository), *arguments],
            check=True,
            capture_output=True,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        detail = ""
        if isinstance(error, subprocess.CalledProcessError):
            detail = error.stderr.decode(errors="replace").strip()
        suffix = f": {detail}" if detail else ""
        raise NormalizationError(
            f"cannot inspect qsvt-paper repository with Git{suffix}"
        ) from error


def _repository_snapshot(
    repository: str | Path,
    supplied_commit: str,
    input_files: tuple[Path, Path],
) -> tuple[str, bool, bool]:
    _validate_source_commit(supplied_commit)
    try:
        requested_root = Path(repository).resolve(strict=True)
    except (OSError, TypeError) as error:
        raise NormalizationError(
            f"cannot resolve qsvt-paper repository {repository}"
        ) from error
    root_output = _git(requested_root, "rev-parse", "--show-toplevel").stdout
    try:
        root = Path(root_output.decode().strip()).resolve(strict=True)
    except (OSError, UnicodeDecodeError) as error:
        raise NormalizationError(
            "qsvt-paper repository has an invalid canonical Git root"
        ) from error
    head = _git(root, "rev-parse", "HEAD").stdout.decode().strip()
    if supplied_commit != head:
        raise NormalizationError(
            f"qsvt-paper commit {supplied_commit} does not match HEAD {head}"
        )

    relative_inputs: list[str] = []
    content_dirty = False
    for path in input_files:
        try:
            resolved = path.resolve(strict=True)
            relative = resolved.relative_to(root)
        except (OSError, ValueError) as error:
            raise NormalizationError(
                f"reference input {path} must be inside the qsvt-paper repository"
            ) from error
        relative_name = relative.as_posix()
        _git(root, "ls-files", "--error-unmatch", "--", relative_name)
        recorded = _git(root, "show", f"HEAD:{relative_name}").stdout
        try:
            content_dirty = content_dirty or resolved.read_bytes() != recorded
        except OSError as error:
            raise NormalizationError(f"cannot read reference input {path}") from error
        relative_inputs.append(relative_name)

    repository_dirty = bool(
        _git(root, "status", "--porcelain=v1", "--untracked-files=all").stdout
    )
    input_status = _git(
        root,
        "status",
        "--porcelain=v1",
        "--untracked-files=all",
        "--",
        *relative_inputs,
    ).stdout
    input_files_dirty = content_dirty or bool(input_status)
    if input_files_dirty:
        raise NormalizationError(
            "qsvt-paper reference input files are dirty relative to HEAD"
        )
    return head, repository_dirty, input_files_dirty


def _validate_historical_row(
    row: Any, expected_language: str, path: Path, line_number: int
) -> tuple[str, str]:
    where = f"{path}:{line_number}"
    row = _exact_object(row, _SOURCE_INPUT_KEYS, where)
    if row.get("schema_version") != "0.1.0":
        raise NormalizationError(f"{where}: schema_version must be 0.1.0")
    if row.get("language") != expected_language:
        raise NormalizationError(f"{where}: expected language {expected_language}")
    pipeline = row.get("pipeline")
    if pipeline not in PIPELINES:
        raise NormalizationError(f"{where}: unsupported pipeline")
    case_id = row.get("case_id")
    if not isinstance(case_id, str) or not case_id:
        raise NormalizationError(f"{where}: case_id must be non-empty")
    status = row.get("status")
    if status not in {"ok", "error", "skipped"}:
        raise NormalizationError(f"{where}: unsupported status")
    duration = row.get("duration_ns")
    if not isinstance(duration, int) or isinstance(duration, bool) or duration < 0:
        raise NormalizationError(f"{where}: duration_ns must be a nonnegative integer")
    samples = row.get("duration_samples_ns")
    if not isinstance(samples, list) or any(
        not isinstance(sample, int) or isinstance(sample, bool) or sample <= 0
        for sample in samples
    ):
        raise NormalizationError(f"{where}: duration_samples_ns is invalid")
    repeat = row.get("repeat")
    if not isinstance(repeat, int) or isinstance(repeat, bool) or repeat <= 0:
        raise NormalizationError(f"{where}: repeat must be a positive integer")
    if status == "ok" and (duration == 0 or len(samples) != repeat):
        raise NormalizationError(f"{where}: successful timing payload is incomplete")
    if status != "ok" and (duration != 0 or samples):
        raise NormalizationError(f"{where}: failed timing payload must be empty")
    for key in ("completion_error_l2", "inlft_error_l2", "inlft_error_linf"):
        value = row.get(key)
        if not _is_number(value) or not math.isfinite(value) or value < 0:
            raise NormalizationError(f"{where}: {key} is invalid")
    gamma_count = row.get("gamma_count")
    if (
        not isinstance(gamma_count, int)
        or isinstance(gamma_count, bool)
        or gamma_count < 0
    ):
        raise NormalizationError(f"{where}: gamma_count is invalid")
    if not isinstance(row.get("message"), str):
        raise NormalizationError(f"{where}: message must be a string")
    if not isinstance(row.get("tool_versions"), dict):
        raise NormalizationError(f"{where}: tool_versions must be an object")
    timestamp = row.get("timestamp_utc")
    if not isinstance(timestamp, str) or not timestamp:
        raise NormalizationError(f"{where}: timestamp_utc must be non-empty")
    return case_id, pipeline


def _jsonl_rows(
    path: Path,
    expected_language: str,
    source_commit: str | None,
    repository_dirty: bool | None,
    input_files_dirty: bool | None,
) -> list[dict[str, Any]]:
    content, source = _read_source(path)
    try:
        lines = content.decode("utf-8").splitlines()
    except UnicodeDecodeError as error:
        raise NormalizationError(f"cannot decode {path} as UTF-8: {error}") from error
    normalized = []
    keys: set[tuple[str, str]] = set()
    case_pipelines: dict[str, set[str]] = {}
    for line_number, line in enumerate(lines, start=1):
        try:
            row = json.loads(
                line,
                object_pairs_hook=_strict_json_object,
                parse_constant=_reject_json_constant,
            )
        except json.JSONDecodeError as error:
            raise NormalizationError(f"{path}:{line_number}: {error}") from error
        case_id, pipeline = _validate_historical_row(
            row, expected_language, path, line_number
        )
        key = (case_id, pipeline)
        if key in keys:
            raise NormalizationError(f"{path}:{line_number}: duplicate case/pipeline")
        keys.add(key)
        case_pipelines.setdefault(case_id, set()).add(pipeline)
        normalized.append({
            "schema_version": SCHEMA_VERSION,
            "reference_kind": "case_pipeline",
            "comparison_class": "historical_non_comparable",
            "source": source,
            "language": expected_language,
            "pipeline": pipeline,
            "campaign_scope": "solver" if pipeline == "solver" else None,
            "case_id": row.get("case_id"),
            "status": row.get("status"),
            "duration_ns": row.get("duration_ns"),
            "duration_samples_ns": row.get("duration_samples_ns"),
            "metrics": {
                "completion_error_l2": row.get("completion_error_l2"),
                "inlft_error_l2": row.get("inlft_error_l2"),
                "inlft_error_linf": row.get("inlft_error_linf"),
                "gamma_count": row.get("gamma_count"),
            },
            "provenance": {
                "source_commit": source_commit,
                "repository_dirty": repository_dirty,
                "input_files_dirty": input_files_dirty,
                "host": None,
                "compiler_flags": None,
                "tool_versions": row.get("tool_versions"),
                "timestamp_utc": row.get("timestamp_utc"),
            },
        })
    if len(normalized) != CASE_COUNT * len(PIPELINES):
        raise NormalizationError(
            f"{path}: expected {CASE_COUNT * len(PIPELINES)} rows, "
            f"found {len(normalized)}"
        )
    if len(case_pipelines) != CASE_COUNT or any(
        pipelines != PIPELINES for pipelines in case_pipelines.values()
    ):
        raise NormalizationError(
            f"{path}: expected {CASE_COUNT} cases with solver and kernel rows"
        )
    return normalized


def _positive_integer(value: str, where: str, *, allow_zero: bool = False) -> int:
    if re.fullmatch(r"0|[1-9][0-9]*", value) is None:
        raise NormalizationError(f"{where} must be a decimal integer")
    result = int(value)
    if result < (0 if allow_zero else 1):
        requirement = "nonnegative" if allow_zero else "positive"
        raise NormalizationError(f"{where} must be {requirement}")
    return result


def _finite_number(
    value: str, where: str, *, positive: bool = False, nonnegative: bool = False
) -> float:
    try:
        result = float(value)
    except ValueError as error:
        raise NormalizationError(f"{where} must be numeric") from error
    if not math.isfinite(result):
        raise NormalizationError(f"{where} must be finite")
    if positive and result <= 0.0:
        raise NormalizationError(f"{where} must be positive")
    if nonnegative and result < 0.0:
        raise NormalizationError(f"{where} must be nonnegative")
    return result


def _require_container_text(element: ET.Element, where: str) -> None:
    if element.text is not None and element.text.strip():
        raise NormalizationError(f"{where} contains unexpected text")
    if any(child.tail is not None and child.tail.strip() for child in element):
        raise NormalizationError(f"{where} contains unexpected child text")


def _require_empty_element(
    element: ET.Element,
    expected_attributes: set[str],
    where: str,
) -> None:
    if set(element.attrib) != expected_attributes:
        raise NormalizationError(f"{where} attributes are not exact")
    if list(element):
        raise NormalizationError(f"{where} must not contain nested elements")
    _require_container_text(element, where)


def _validate_result_summary(element: ET.Element, where: str) -> None:
    _require_empty_element(element, {"success", "skips"}, where)
    if element.attrib["success"] not in {"true", "false"}:
        raise NormalizationError(f"{where}.success must be boolean text")
    _positive_integer(element.attrib["skips"], f"{where}.skips", allow_zero=True)


def _validate_count_summary(element: ET.Element, where: str) -> None:
    attributes = {"successes", "failures", "expectedFailures", "skips"}
    _require_empty_element(element, attributes, where)
    for attribute in sorted(attributes):
        _positive_integer(
            element.attrib[attribute],
            f"{where}.{attribute}",
            allow_zero=True,
        )


def _statistic(
    element: ET.Element, where: str, *, positive: bool
) -> dict[str, float]:
    expected = {"value", "lowerBound", "upperBound", "ci"}
    _require_empty_element(element, expected, where)
    value = _finite_number(
        element.attrib["value"], f"{where}.value", positive=positive, nonnegative=True
    )
    lower = _finite_number(
        element.attrib["lowerBound"],
        f"{where}.lowerBound",
        positive=positive,
        nonnegative=True,
    )
    upper = _finite_number(
        element.attrib["upperBound"],
        f"{where}.upperBound",
        positive=positive,
        nonnegative=True,
    )
    confidence = _finite_number(element.attrib["ci"], f"{where}.ci")
    if not lower <= value <= upper:
        raise NormalizationError(f"{where} bounds are inconsistent")
    if not 0.0 < confidence < 1.0:
        raise NormalizationError(f"{where}.ci must be in (0, 1)")
    return {
        "value_ns": value,
        "lower_ns": lower,
        "upper_ns": upper,
        "confidence": confidence,
    }


def _parse_historical_trends(
    path: Path,
    source: dict[str, Any],
    content: bytes,
    *,
    require_complete_authority: bool,
) -> list[dict[str, Any]]:
    try:
        root = ET.fromstring(content)
    except ET.ParseError as error:
        raise NormalizationError(f"cannot parse {path}: {error}") from error
    if root.tag != "Catch2TestRun":
        raise NormalizationError(f"{path}: wrong Catch2 XML root {root.tag!r}")
    root_attributes = {
        "name",
        "rng-seed",
        "xml-format-version",
        "catch2-version",
        "filters",
    }
    if set(root.attrib) - root_attributes:
        raise NormalizationError(f"{path}: unknown Catch2 root attributes")
    if require_complete_authority and set(root.attrib) != root_attributes:
        raise NormalizationError(f"{path}: Catch2 root attributes are incomplete")
    _require_container_text(root, f"{path}: Catch2TestRun")
    allowed_root_children = {"TestCase", "OverallResults", "OverallResultsCases"}
    if any(child.tag not in allowed_root_children for child in root):
        raise NormalizationError(f"{path}: unknown Catch2 root sibling")
    test_cases = [child for child in root if child.tag == "TestCase"]
    if len(test_cases) != 1:
        raise NormalizationError(f"{path}: expected exactly one benchmark TestCase")
    test_case = test_cases[0]
    allowed_test_attributes = {"name", "tags", "filename", "line"}
    if set(test_case.attrib) - allowed_test_attributes:
        raise NormalizationError(f"{path}: unknown TestCase attributes")
    if test_case.attrib.get("name") != TREND_TEST_NAME:
        raise NormalizationError(f"{path}: unknown benchmark test name")
    if require_complete_authority and set(test_case.attrib) != allowed_test_attributes:
        raise NormalizationError(f"{path}: TestCase attributes are incomplete")
    _require_container_text(test_case, f"{path}: TestCase")
    allowed_test_children = {"BenchmarkResults", "OverallResult"}
    if any(child.tag not in allowed_test_children for child in test_case):
        raise NormalizationError(f"{path}: unknown TestCase sibling")
    result_summaries = [
        child for child in test_case if child.tag == "OverallResult"
    ]
    if len(result_summaries) > 1 or (
        require_complete_authority and len(result_summaries) != 1
    ):
        raise NormalizationError(f"{path}: OverallResult topology is invalid")
    for summary in result_summaries:
        _validate_result_summary(summary, f"{path}: OverallResult")

    root_summaries = {
        tag: [child for child in root if child.tag == tag]
        for tag in ("OverallResults", "OverallResultsCases")
    }
    if any(len(elements) > 1 for elements in root_summaries.values()) or (
        require_complete_authority
        and any(len(elements) != 1 for elements in root_summaries.values())
    ):
        raise NormalizationError(f"{path}: root result-summary topology is invalid")
    for tag, elements in root_summaries.items():
        for summary in elements:
            _validate_count_summary(summary, f"{path}: {tag}")

    source_with_parser = {
        **source,
        "source_kind": "catch2_xml",
        "parser_version": PARSER_VERSION,
    }
    seen_orders: set[int] = set()
    result: list[dict[str, Any]] = []
    allowed_benchmark_attributes = {
        "name",
        "samples",
        "resamples",
        "iterations",
        "clockResolution",
        "estimatedDuration",
    }
    for benchmark in (
        child for child in test_case if child.tag == "BenchmarkResults"
    ):
        if set(benchmark.attrib) - allowed_benchmark_attributes:
            raise NormalizationError(f"{path}: unknown BenchmarkResults attributes")
        if require_complete_authority and set(benchmark.attrib) != (
            allowed_benchmark_attributes
        ):
            raise NormalizationError(
                f"{path}: BenchmarkResults attributes are incomplete"
            )
        _require_container_text(benchmark, f"{path}: BenchmarkResults")
        name = benchmark.attrib.get("name", "")
        match = re.fullmatch(r"Order: ([1-9][0-9]*)", name)
        if match is None:
            raise NormalizationError(f"{path}: unknown benchmark name {name!r}")
        order = int(match.group(1))
        if order not in TREND_ORDERS:
            raise NormalizationError(f"{path}: unknown benchmark name {name!r}")
        if order in seen_orders:
            raise NormalizationError(f"{path}: duplicate trend order {order}")
        seen_orders.add(order)
        try:
            samples_text = benchmark.attrib["samples"]
        except KeyError as error:
            raise NormalizationError(f"{path}: {name} has missing samples") from error
        benchmark_evidence: dict[str, int | float] = {
            "samples": _positive_integer(samples_text, f"{path}: {name}.samples")
        }
        for attribute in ("resamples", "iterations"):
            if attribute in benchmark.attrib:
                benchmark_evidence[attribute] = _positive_integer(
                    benchmark.attrib[attribute], f"{path}: {name}.{attribute}"
                )
        for attribute in ("clockResolution", "estimatedDuration"):
            if attribute in benchmark.attrib:
                benchmark_evidence[attribute] = _finite_number(
                    benchmark.attrib[attribute],
                    f"{path}: {name}.{attribute}",
                    positive=True,
                )
        children: dict[str, list[ET.Element]] = {}
        for child in benchmark:
            if child.tag not in {"mean", "standardDeviation", "outliers"}:
                raise NormalizationError(
                    f"{path}: {name} has unknown statistic sibling"
                )
            children.setdefault(child.tag, []).append(child)
        if len(children.get("mean", [])) != 1:
            raise NormalizationError(f"{path}: {name} must have exactly one mean")
        if any(
            len(children.get(tag, [])) > 1
            for tag in ("standardDeviation", "outliers")
        ):
            raise NormalizationError(f"{path}: {name} has duplicate statistics")
        if require_complete_authority and any(
            len(children.get(tag, [])) != 1
            for tag in ("standardDeviation", "outliers")
        ):
            raise NormalizationError(f"{path}: {name} statistics are incomplete")
        mean = _statistic(children["mean"][0], f"{path}: {name}.mean", positive=True)
        record: dict[str, Any] = {
            "parser_version": PARSER_VERSION,
            "source": source_with_parser,
            "source_metadata": dict(root.attrib),
            "test_name": TREND_TEST_NAME,
            "test_case": dict(test_case.attrib),
            "benchmark_name": name,
            "benchmark": benchmark_evidence,
            "order": order,
            "mean": mean,
        }
        if children.get("standardDeviation"):
            record["standard_deviation"] = _statistic(
                children["standardDeviation"][0],
                f"{path}: {name}.standardDeviation",
                positive=False,
            )
        if children.get("outliers"):
            outlier = children["outliers"][0]
            expected_outlier_attributes = {
                "variance",
                "lowMild",
                "lowSevere",
                "highMild",
                "highSevere",
            }
            _require_empty_element(
                outlier,
                expected_outlier_attributes,
                f"{path}: {name}.outliers",
            )
            record["outliers"] = {
                "variance": _finite_number(
                    outlier.attrib["variance"],
                    f"{path}: {name}.outliers.variance",
                    nonnegative=True,
                ),
                **{
                    key: _positive_integer(
                        outlier.attrib[key],
                        f"{path}: {name}.outliers.{key}",
                        allow_zero=True,
                    )
                    for key in ("lowMild", "lowSevere", "highMild", "highSevere")
                },
            }
        result.append(record)
    if not result:
        raise NormalizationError(f"{path}: no inverse-only degree trends found")
    if require_complete_authority and tuple(
        record["order"] for record in result
    ) != TREND_ORDERS:
        raise NormalizationError(f"{path}: historical trend order set is incomplete")
    return result


def parse_historical_trends(
    path: str | Path, *, expected_bytes: int, expected_sha256: str
) -> list[dict[str, Any]]:
    """Parse one attested Catch2 trend artifact into a rich historical view."""

    resolved = Path(path)
    content, source = _attested_source(
        resolved,
        expected_bytes=expected_bytes,
        expected_sha256=expected_sha256,
    )
    return _parse_historical_trends(
        resolved,
        source,
        content,
        require_complete_authority=True,
    )


def _trend_rows(path: Path) -> Iterable[dict[str, Any]]:
    content, source_identity = _read_source(path)
    for trend in _parse_historical_trends(
        path,
        source_identity,
        content,
        require_complete_authority=False,
    ):
        source = {
            key: trend["source"][key] for key in ("path", "sha256", "bytes")
        }
        yield {
            "schema_version": SCHEMA_VERSION,
            "reference_kind": "inverse_only_degree_trend",
            "comparison_class": "trend_only_non_comparable",
            "source": source,
            "campaign_scope": "inverse_only",
            "order": trend["order"],
            "samples": trend["benchmark"]["samples"],
            "mean_ns": trend["mean"]["value_ns"],
            "mean_lower_ns": trend["mean"]["lower_ns"],
            "mean_upper_ns": trend["mean"]["upper_ns"],
            "confidence": trend["mean"]["confidence"],
            "provenance": {
                "source_commit": None,
                "host": None,
                "compiler_flags": None,
            },
        }


def _nonnegative_number(value: Any, where: str) -> int | float:
    if not _is_number(value) or not math.isfinite(value) or value < 0:
        raise NormalizationError(f"{where} must be a finite nonnegative number")
    return value


def _positive_count(value: Any, where: str) -> int:
    if not isinstance(value, int) or isinstance(value, bool) or value <= 0:
        raise NormalizationError(f"{where} must be a positive integer")
    return value


def _validate_normalized_case(row: Any, where: str) -> dict[str, Any]:
    row = _exact_object(row, _NORMALIZED_CASE_KEYS, where)
    if (
        row["schema_version"] != SCHEMA_VERSION
        or row["reference_kind"] != "case_pipeline"
    ):
        raise NormalizationError(f"{where}: case reference kind/version is invalid")
    if row["comparison_class"] != "historical_non_comparable":
        raise NormalizationError(f"{where}: classification disagrees with case kind")
    _validate_embedded_source(row["source"], f"{where}.source")
    language = row["language"]
    pipeline = row["pipeline"]
    if language not in {"cpp", "python"} or pipeline not in PIPELINES:
        raise NormalizationError(f"{where}: language/pipeline is invalid")
    expected_scope = "solver" if pipeline == "solver" else None
    if row["campaign_scope"] != expected_scope:
        raise NormalizationError(f"{where}: legacy campaign scope is inconsistent")
    if not isinstance(row["case_id"], str) or not row["case_id"]:
        raise NormalizationError(f"{where}: case_id must be non-empty")
    if row["status"] not in {"ok", "error", "skipped"}:
        raise NormalizationError(f"{where}: status is invalid")
    duration = row["duration_ns"]
    samples = row["duration_samples_ns"]
    if (
        not isinstance(duration, int)
        or isinstance(duration, bool)
        or duration < 0
        or not isinstance(samples, list)
        or any(
            not isinstance(sample, int)
            or isinstance(sample, bool)
            or sample <= 0
            for sample in samples
        )
    ):
        raise NormalizationError(f"{where}: timing payload is invalid")
    if row["status"] == "ok" and (duration <= 0 or not samples):
        raise NormalizationError(f"{where}: successful timing payload is incomplete")
    if row["status"] != "ok" and (duration != 0 or samples):
        raise NormalizationError(f"{where}: failed timing payload must be empty")
    metrics = _exact_object(
        row["metrics"], _NORMALIZED_CASE_METRIC_KEYS, f"{where}.metrics"
    )
    for key in _NORMALIZED_CASE_METRIC_KEYS - {"gamma_count"}:
        _nonnegative_number(metrics[key], f"{where}.metrics.{key}")
    gamma_count = metrics["gamma_count"]
    if (
        not isinstance(gamma_count, int)
        or isinstance(gamma_count, bool)
        or gamma_count < 0
    ):
        raise NormalizationError(f"{where}.metrics.gamma_count is invalid")
    provenance = _exact_object(
        row["provenance"],
        _NORMALIZED_CASE_PROVENANCE_KEYS,
        f"{where}.provenance",
    )
    source_commit = provenance["source_commit"]
    if not isinstance(source_commit, str) or not SOURCE_COMMIT_PATTERN.fullmatch(
        source_commit
    ):
        raise NormalizationError(f"{where}.provenance.source_commit is invalid")
    for key in ("repository_dirty", "input_files_dirty"):
        if not isinstance(provenance[key], bool):
            raise NormalizationError(f"{where}.provenance.{key} must be boolean")
    if provenance["host"] is not None or provenance["compiler_flags"] is not None:
        raise NormalizationError(
            f"{where}: unavailable host/compiler evidence is non-null"
        )
    if not isinstance(provenance["tool_versions"], dict):
        raise NormalizationError(f"{where}.provenance.tool_versions must be an object")
    if not isinstance(provenance["timestamp_utc"], str) or not provenance[
        "timestamp_utc"
    ]:
        raise NormalizationError(f"{where}.provenance.timestamp_utc is invalid")
    return row


def _validate_normalized_trend(row: Any, where: str) -> dict[str, Any]:
    row = _exact_object(row, _NORMALIZED_TREND_KEYS, where)
    if (
        row["schema_version"] != SCHEMA_VERSION
        or row["reference_kind"] != "inverse_only_degree_trend"
    ):
        raise NormalizationError(f"{where}: trend reference kind/version is invalid")
    if row["comparison_class"] != "trend_only_non_comparable":
        raise NormalizationError(f"{where}: classification disagrees with trend kind")
    _validate_embedded_source(row["source"], f"{where}.source")
    if row["campaign_scope"] != "inverse_only":
        raise NormalizationError(f"{where}: trend scope is invalid")
    order = _positive_count(row["order"], f"{where}.order")
    if order not in TREND_ORDERS:
        raise NormalizationError(f"{where}: trend order is unknown")
    _positive_count(row["samples"], f"{where}.samples")
    value = _nonnegative_number(row["mean_ns"], f"{where}.mean_ns")
    lower = _nonnegative_number(row["mean_lower_ns"], f"{where}.mean_lower_ns")
    upper = _nonnegative_number(row["mean_upper_ns"], f"{where}.mean_upper_ns")
    if min(value, lower, upper) <= 0 or not lower <= value <= upper:
        raise NormalizationError(f"{where}: trend mean bounds are invalid")
    confidence = row["confidence"]
    if (
        not _is_number(confidence)
        or not math.isfinite(confidence)
        or not 0.0 < confidence < 1.0
    ):
        raise NormalizationError(f"{where}: trend confidence is invalid")
    provenance = _exact_object(
        row["provenance"],
        _NORMALIZED_TREND_PROVENANCE_KEYS,
        f"{where}.provenance",
    )
    if any(value is not None for value in provenance.values()):
        raise NormalizationError(f"{where}: unavailable trend provenance is non-null")
    return row


def load_historical_references(
    path: str | Path,
    *,
    expected_bytes: int,
    expected_sha256: str,
    trend_xml: str | Path,
    trend_expected_bytes: int,
    trend_expected_sha256: str,
) -> dict[str, Any]:
    """Load legacy rows into a dedicated, explicitly non-comparable view."""

    normalized_path = Path(path)
    content, normalized_source = _attested_source(
        normalized_path,
        expected_bytes=expected_bytes,
        expected_sha256=expected_sha256,
    )
    try:
        lines = content.decode("utf-8").splitlines()
    except UnicodeDecodeError as error:
        raise NormalizationError(
            f"cannot decode {normalized_path} as UTF-8: {error}"
        ) from error
    if not lines:
        raise NormalizationError(f"{normalized_path}: normalized reference is empty")
    legacy_rows: list[dict[str, Any]] = []
    for line_number, line in enumerate(lines, start=1):
        if not line:
            raise NormalizationError(f"{normalized_path}:{line_number}: empty row")
        try:
            row = json.loads(
                line,
                object_pairs_hook=_strict_json_object,
                parse_constant=_reject_json_constant,
            )
        except json.JSONDecodeError as error:
            raise NormalizationError(
                f"{normalized_path}:{line_number}: {error}"
            ) from error
        where = f"{normalized_path}:{line_number}"
        reference_kind = row.get("reference_kind") if isinstance(row, dict) else None
        if reference_kind == "case_pipeline":
            legacy_rows.append(_validate_normalized_case(row, where))
        elif reference_kind == "inverse_only_degree_trend":
            legacy_rows.append(_validate_normalized_trend(row, where))
        else:
            raise NormalizationError(f"{where}: unknown reference kind")

    cases = [row for row in legacy_rows if row["reference_kind"] == "case_pipeline"]
    trends = [
        row
        for row in legacy_rows
        if row["reference_kind"] == "inverse_only_degree_trend"
    ]
    case_keys = {
        (row["language"], row["case_id"], row["pipeline"]) for row in cases
    }
    if len(cases) != 248 or len(case_keys) != 248:
        raise NormalizationError(
            f"{normalized_path}: expected 248 unique historical case rows"
        )
    case_matrix: dict[tuple[str, str], set[str]] = {}
    for row in cases:
        case_matrix.setdefault((row["language"], row["case_id"]), set()).add(
            row["pipeline"]
        )
    cases_by_language = {
        language: {
            case_id
            for row_language, case_id in case_matrix
            if row_language == language
        }
        for language in ("cpp", "python")
    }
    if (
        len(case_matrix) != 2 * CASE_COUNT
        or any(pipelines != PIPELINES for pipelines in case_matrix.values())
        or any(
            len(case_ids) != CASE_COUNT
            for case_ids in cases_by_language.values()
        )
        or cases_by_language["cpp"] != cases_by_language["python"]
    ):
        raise NormalizationError(
            f"{normalized_path}: historical language/case/pipeline matrix is incomplete"
        )
    rich_trends = parse_historical_trends(
        trend_xml,
        expected_bytes=trend_expected_bytes,
        expected_sha256=trend_expected_sha256,
    )
    if tuple(row["order"] for row in rich_trends) != TREND_ORDERS:
        raise NormalizationError("Catch2 trend authority has an incomplete order set")
    if len(trends) != len(TREND_ORDERS) or tuple(
        row["order"] for row in trends
    ) != TREND_ORDERS:
        raise NormalizationError(
            f"{normalized_path}: normalized trend order set is incomplete"
        )
    rich_by_order = {row["order"]: row for row in rich_trends}
    for row in trends:
        rich = rich_by_order[row["order"]]
        expected_source = {
            key: rich["source"][key] for key in ("path", "sha256", "bytes")
        }
        if row["source"] != expected_source:
            raise NormalizationError(
                "normalized trend source identity disagrees with XML"
            )
        expected_statistics = (
            rich["benchmark"]["samples"],
            rich["mean"]["value_ns"],
            rich["mean"]["lower_ns"],
            rich["mean"]["upper_ns"],
            rich["mean"]["confidence"],
        )
        observed_statistics = (
            row["samples"],
            row["mean_ns"],
            row["mean_lower_ns"],
            row["mean_upper_ns"],
            row["confidence"],
        )
        if observed_statistics != expected_statistics:
            raise NormalizationError("normalized trend statistics disagree with XML")

    records: list[dict[str, Any]] = []
    for row in legacy_rows:
        unavailable_evidence = (
            CASE_UNAVAILABLE_EVIDENCE
            if row["reference_kind"] == "case_pipeline"
            else TREND_UNAVAILABLE_EVIDENCE
        )
        common = {
            "record_kind": "historical_reference",
            "source_schema_version": SCHEMA_VERSION,
            "reference_kind": row["reference_kind"],
            "comparison_class": row["comparison_class"],
            "unavailable_evidence": list(unavailable_evidence),
        }
        if row["reference_kind"] == "case_pipeline":
            source = {
                **row["source"],
                "source_kind": "historical_jsonl",
                "parser_version": PARSER_VERSION,
            }
            descriptive = {
                key: row[key]
                for key in (
                    "language",
                    "pipeline",
                    "campaign_scope",
                    "case_id",
                    "status",
                    "duration_ns",
                    "duration_samples_ns",
                    "metrics",
                    "provenance",
                )
            }
        else:
            rich = rich_by_order[row["order"]]
            source = rich["source"]
            descriptive = {
                "campaign_scope": row["campaign_scope"],
                "test_name": rich["test_name"],
                "benchmark_name": rich["benchmark_name"],
                "order": row["order"],
                "samples": row["samples"],
                "mean_ns": row["mean_ns"],
                "mean_lower_ns": row["mean_lower_ns"],
                "mean_upper_ns": row["mean_upper_ns"],
                "source_confidence": row["confidence"],
                "benchmark": rich["benchmark"],
                "standard_deviation": rich.get("standard_deviation"),
                "outliers": rich.get("outliers"),
            }
        records.append({**common, "source": source, "descriptive": descriptive})
    return {
        "record_kind": "historical_reference_set",
        "artifact": {
            "path": str(normalized_path.resolve()),
            "bytes": normalized_source["bytes"],
            "sha256": normalized_source["sha256"],
            "source_kind": "normalized_jsonl",
            "parser_version": PARSER_VERSION,
        },
        "records": records,
    }


def render_historical_trend_report(references: dict[str, Any]) -> dict[str, Any]:
    """Render descriptive historical trends without comparison semantics."""

    if not isinstance(references, dict) or references.get("record_kind") != (
        "historical_reference_set"
    ):
        raise NormalizationError("historical reference set is invalid")
    records = references.get("records")
    if not isinstance(records, list):
        raise NormalizationError("historical reference records are invalid")
    trends = sorted(
        (
            row
            for row in records
            if row.get("comparison_class") == "trend_only_non_comparable"
        ),
        key=lambda row: row["descriptive"]["order"],
    )
    if tuple(row["descriptive"]["order"] for row in trends) != TREND_ORDERS:
        raise NormalizationError("historical trend view is incomplete")
    source = trends[0]["source"]
    rendered = []
    for row in trends:
        descriptive = row["descriptive"]
        rendered.append(
            {
                key: descriptive[key]
                for key in (
                    "test_name",
                    "benchmark_name",
                    "order",
                    "samples",
                    "mean_ns",
                    "mean_lower_ns",
                    "mean_upper_ns",
                    "source_confidence",
                    "benchmark",
                    "standard_deviation",
                    "outliers",
                )
            }
        )
    return {
        "schema_version": "nlft-historical-trend-report-1",
        "comparison_class": "trend_only_non_comparable",
        "label": "historical descriptive trend only; not comparable",
        "source": source,
        "records": rendered,
    }


def normalize_references(
    cpp_results: str | Path,
    python_results: str | Path,
    trend_xml: str | Path,
    output: str | Path,
    *,
    qsvt_paper_repository: str | Path,
    qsvt_paper_commit: str,
) -> None:
    cpp_path = Path(cpp_results)
    python_path = Path(python_results)
    source_commit, repository_dirty, input_files_dirty = _repository_snapshot(
        qsvt_paper_repository,
        qsvt_paper_commit,
        (cpp_path, python_path),
    )
    cpp_rows = _jsonl_rows(
        cpp_path,
        "cpp",
        source_commit,
        repository_dirty,
        input_files_dirty,
    )
    python_rows = _jsonl_rows(
        python_path,
        "python",
        source_commit,
        repository_dirty,
        input_files_dirty,
    )
    cpp_cases = {row["case_id"] for row in cpp_rows}
    python_cases = {row["case_id"] for row in python_rows}
    if cpp_cases != python_cases:
        raise NormalizationError("C++ and Python reference case-ID sets differ")
    rows = [*cpp_rows, *python_rows, *_trend_rows(Path(trend_xml))]
    destination = Path(output)
    encoded = "".join(
        json.dumps(
            row,
            sort_keys=True,
            separators=(",", ":"),
            allow_nan=False,
        )
        + "\n"
        for row in rows
    )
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
            temporary.write(encoded)
            temporary.flush()
            os.fsync(temporary.fileno())
        os.replace(temporary_name, destination)
    except BaseException as error:
        if temporary_name is not None:
            Path(temporary_name).unlink(missing_ok=True)
        if isinstance(error, OSError):
            raise NormalizationError(
                f"cannot publish {destination}: {error}"
            ) from error
        raise


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cpp-results", type=Path, required=True)
    parser.add_argument("--python-results", type=Path, required=True)
    parser.add_argument("--trend-xml", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--qsvt-paper-repository", type=Path, required=True)
    parser.add_argument("--qsvt-paper-commit", required=True)
    return parser


def main(argv: list[str] | None = None) -> int:
    arguments = _parser().parse_args(argv)
    try:
        normalize_references(
            arguments.cpp_results,
            arguments.python_results,
            arguments.trend_xml,
            arguments.output,
            qsvt_paper_repository=arguments.qsvt_paper_repository,
            qsvt_paper_commit=arguments.qsvt_paper_commit,
        )
    except NormalizationError as error:
        print(f"reference normalizer: {error}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
