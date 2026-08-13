#!/usr/bin/env python3
"""Normalize historical NLFT references without asserting cross-host parity."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import sys
import tempfile
import xml.etree.ElementTree as ET
from typing import Any, Iterable


SCHEMA_VERSION = "0.1.0"
CASE_COUNT = 62
PIPELINES = frozenset({"solver", "kernel"})


class NormalizationError(RuntimeError):
    """A historical input is malformed or cannot be read."""


def _source(path: Path) -> dict[str, Any]:
    try:
        content = path.read_bytes()
    except OSError as error:
        raise NormalizationError(f"cannot read {path}: {error}") from error
    return {
        "path": path.name,
        "sha256": hashlib.sha256(content).hexdigest(),
        "bytes": len(content),
    }


def _is_number(value: Any) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool)


def _validate_historical_row(
    row: Any, expected_language: str, path: Path, line_number: int
) -> tuple[str, str]:
    where = f"{path}:{line_number}"
    if not isinstance(row, dict):
        raise NormalizationError(f"{where}: row must be an object")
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
        not isinstance(sample, int) or isinstance(sample, bool) or sample < 0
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
    source = _source(path)
    try:
        lines = path.read_text().splitlines()
    except OSError as error:
        raise NormalizationError(f"cannot read {path}: {error}") from error
    normalized = []
    keys: set[tuple[str, str]] = set()
    case_pipelines: dict[str, set[str]] = {}
    for line_number, line in enumerate(lines, start=1):
        try:
            row = json.loads(line)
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


def _trend_rows(path: Path) -> Iterable[dict[str, Any]]:
    source = _source(path)
    try:
        root = ET.parse(path).getroot()
    except (OSError, ET.ParseError) as error:
        raise NormalizationError(f"cannot parse {path}: {error}") from error
    for benchmark in root.iter("BenchmarkResults"):
        name = benchmark.attrib.get("name", "")
        prefix = "Order: "
        if not name.startswith(prefix):
            continue
        mean = benchmark.find("mean")
        if mean is None:
            raise NormalizationError(f"{path}: {name} has no mean")
        try:
            order = int(name[len(prefix) :])
            samples = int(benchmark.attrib["samples"])
            value = float(mean.attrib["value"])
            lower = float(mean.attrib["lowerBound"])
            upper = float(mean.attrib["upperBound"])
            confidence = float(mean.attrib["ci"])
        except (KeyError, ValueError) as error:
            raise NormalizationError(f"{path}: malformed {name}") from error
        yield {
            "schema_version": SCHEMA_VERSION,
            "reference_kind": "inverse_only_degree_trend",
            "comparison_class": "trend_only_non_comparable",
            "source": source,
            "campaign_scope": "inverse_only",
            "order": order,
            "samples": samples,
            "mean_ns": value,
            "mean_lower_ns": lower,
            "mean_upper_ns": upper,
            "confidence": confidence,
            "provenance": {
                "source_commit": None,
                "host": None,
                "compiler_flags": None,
            },
        }


def normalize_references(
    cpp_results: str | Path,
    python_results: str | Path,
    trend_xml: str | Path,
    output: str | Path,
    *,
    qsvt_paper_commit: str | None = None,
    qsvt_paper_repository_dirty: bool | None = None,
    qsvt_paper_input_files_dirty: bool | None = None,
) -> None:
    cpp_rows = _jsonl_rows(
            Path(cpp_results),
            "cpp",
            qsvt_paper_commit,
            qsvt_paper_repository_dirty,
            qsvt_paper_input_files_dirty,
        )
    python_rows = _jsonl_rows(
            Path(python_results),
            "python",
            qsvt_paper_commit,
            qsvt_paper_repository_dirty,
            qsvt_paper_input_files_dirty,
        )
    cpp_cases = {row["case_id"] for row in cpp_rows}
    python_cases = {row["case_id"] for row in python_rows}
    if cpp_cases != python_cases:
        raise NormalizationError("C++ and Python reference case-ID sets differ")
    rows = [*cpp_rows, *python_rows, *_trend_rows(Path(trend_xml))]
    destination = Path(output)
    encoded = "".join(
        json.dumps(row, sort_keys=True, separators=(",", ":")) + "\n"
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
    except OSError as error:
        if temporary_name is not None:
            Path(temporary_name).unlink(missing_ok=True)
        raise NormalizationError(f"cannot publish {destination}: {error}") from error


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cpp-results", type=Path, required=True)
    parser.add_argument("--python-results", type=Path, required=True)
    parser.add_argument("--trend-xml", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--qsvt-paper-commit")
    parser.add_argument(
        "--qsvt-paper-repository-dirty", choices=("true", "false")
    )
    parser.add_argument(
        "--qsvt-paper-input-files-dirty", choices=("true", "false")
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    arguments = _parser().parse_args(argv)
    try:
        normalize_references(
            arguments.cpp_results,
            arguments.python_results,
            arguments.trend_xml,
            arguments.output,
            qsvt_paper_commit=arguments.qsvt_paper_commit,
            qsvt_paper_repository_dirty=(
                None
                if arguments.qsvt_paper_repository_dirty is None
                else arguments.qsvt_paper_repository_dirty == "true"
            ),
            qsvt_paper_input_files_dirty=(
                None
                if arguments.qsvt_paper_input_files_dirty is None
                else arguments.qsvt_paper_input_files_dirty == "true"
            ),
        )
    except NormalizationError as error:
        print(f"reference normalizer: {error}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
