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
CASE_COUNT = 62
PIPELINES = frozenset({"solver", "kernel"})
SOURCE_COMMIT_PATTERN = re.compile(r"[0-9a-f]{40}(?:[0-9a-f]{24})?")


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
    seen_orders: set[int] = set()
    trend_count = 0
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
        if order <= 0:
            raise NormalizationError(f"{path}: {name} order must be positive")
        if order in seen_orders:
            raise NormalizationError(f"{path}: duplicate trend order {order}")
        if samples <= 0:
            raise NormalizationError(f"{path}: {name} samples must be positive")
        if not all(math.isfinite(statistic) and statistic > 0.0
                   for statistic in (value, lower, upper)):
            raise NormalizationError(f"{path}: {name} timing bounds must be positive finite")
        if not lower <= value <= upper:
            raise NormalizationError(f"{path}: {name} timing bounds are inconsistent")
        if not math.isfinite(confidence) or not 0.0 < confidence < 1.0:
            raise NormalizationError(f"{path}: {name} confidence must be in (0, 1)")
        seen_orders.add(order)
        trend_count += 1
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
    if trend_count == 0:
        raise NormalizationError(f"{path}: no inverse-only degree trends found")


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
