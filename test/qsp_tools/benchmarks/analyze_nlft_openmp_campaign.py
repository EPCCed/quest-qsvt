#!/usr/bin/env python3
"""Analyze a validated schema-0.4 NLFT timing campaign deterministically."""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
import random
import shutil
import sys
import tempfile
from collections import Counter, defaultdict
from collections.abc import Iterable
from pathlib import Path
from typing import Any

from campaign_validation import (
    Campaign,
    COMPARISON_CLASSES,
    GATING_COMPARISON_CLASSES,
    HISTORICAL_COMPARISON_CLASSES,
    SCHEMA_VERSION,
    ValidationError,
    load_campaign,
    missing_evidence_paths,
)


BOOTSTRAP_ITERATIONS = 20_000
BOOTSTRAP_CONFIDENCE = 0.95

_PER_CASE_FIELDS = [
    "run_id",
    "implementation_id",
    "build_id",
    "case_id",
    "family",
    "source_basis",
    "degree",
    "scope_contract_id",
    "status",
    "error_stage",
    "error_code",
    "duration_samples_ns",
    "median_ns",
    "mad_ns",
    "normalized_mad",
    "timed_input_sha256",
    "executor_kind",
    "requested_workers",
    "effective_workers",
    "resource_policy_id",
    "resource_admitted",
    "logical_work",
    "work_limit",
    "workspace_limit_bytes",
    "completion_error_l2",
    "inlft_error_l2",
    "inlft_error_linf",
    "forward_error_linf",
    "forward_reference_role",
    "gamma_count",
    "solver_response_linf",
    "unavailable_evidence",
]

_COMPARISON_FIELDS = [
    "comparison_id",
    "comparison_class",
    "semantic_equivalence_class",
    "reference_run_id",
    "target_run_id",
    "case_id",
    "family",
    "source_basis",
    "degree",
    "scope_contract_id",
    "eligible",
    "exclusion_reason",
    "reference_status",
    "target_status",
    "reference_error_code",
    "target_error_code",
    "reference_median_ns",
    "target_median_ns",
    "ratio",
    "speedup",
    "reference_timed_input_sha256",
    "target_timed_input_sha256",
    "reference_resource_admitted",
    "target_resource_admitted",
]

_AGGREGATE_FIELDS = [
    "comparison_id",
    "comparison_class",
    "semantic_equivalence_class",
    "reference_run_id",
    "target_run_id",
    "scope_contract_id",
    "pair_count",
    "geometric_mean_ratio",
    "ratio_ci_low",
    "ratio_ci_high",
    "geometric_mean_speedup",
    "speedup_ci_low",
    "speedup_ci_high",
]


def _format_number(value: int | float | None) -> str:
    if value is None:
        return ""
    if isinstance(value, int):
        return str(value)
    return format(value, ".15g")


def _format_bool(value: bool | None) -> str:
    if value is None:
        return ""
    return "true" if value else "false"


def _geometric_mean(values: Iterable[float]) -> float:
    materialized = list(values)
    if not materialized:
        raise ValueError("geometric mean requires at least one value")
    return math.exp(
        math.fsum(math.log(value) for value in materialized) / len(materialized)
    )


def _percentile(sorted_values: list[float], probability: float) -> float:
    position = probability * (len(sorted_values) - 1)
    lower = math.floor(position)
    upper = math.ceil(position)
    if lower == upper:
        return sorted_values[lower]
    fraction = position - lower
    return sorted_values[lower] * (1.0 - fraction) + sorted_values[upper] * fraction


def _bootstrap_interval(
    strata: dict[tuple[str, ...], list[float]], seed_material: str
) -> tuple[float, float]:
    """Bootstrap paired log-ratios while retaining stratum cardinality."""

    seed = int.from_bytes(hashlib.sha256(seed_material.encode()).digest()[:16], "big")
    generator = random.Random(seed)
    ordered = [(key, tuple(values)) for key, values in sorted(strata.items())]
    total = sum(len(values) for _, values in ordered)
    replicates = [
        math.exp(
            math.fsum(
                values[generator.randrange(len(values))]
                for _, values in ordered
                for _ in range(len(values))
            )
            / total
        )
        for _ in range(BOOTSTRAP_ITERATIONS)
    ]
    replicates.sort()
    tail = (1.0 - BOOTSTRAP_CONFIDENCE) / 2.0
    return _percentile(replicates, tail), _percentile(replicates, 1.0 - tail)


def _expected_row_count(campaign: Campaign) -> int:
    implementations = {
        implementation["id"]: implementation
        for implementation in campaign.manifest["implementations"]
    }
    builds = {build["id"]: build for build in campaign.manifest["builds"]}
    return sum(
        len(campaign.manifest["cases"])
        * len(
            implementations[builds[run["build_id"]]["implementation_id"]][
                "capabilities"
            ]["scope_contract_ids"]
        )
        for run in campaign.manifest["runs"]
    )


def _per_case_rows(campaign: Campaign) -> list[dict[str, Any]]:
    result = []
    for row in sorted(
        campaign.rows,
        key=lambda value: (
            value["run_id"],
            value["case_id"],
            value["scope_contract_id"],
        ),
    ):
        median = row["median_ns"]
        task_workspace = row["task_policy"]["workspace_limit_bytes"]
        resource_workspace = row["resource_policy"]["workspace_limit_bytes"]
        result.append(
            {
                "run_id": row["run_id"],
                "implementation_id": row["implementation_id"],
                "build_id": row["build_id"],
                "case_id": row["case_id"],
                "family": row["family"],
                "source_basis": row["source_basis"],
                "degree": row["degree"],
                "scope_contract_id": row["scope_contract_id"],
                "status": row["status"],
                "error_stage": row["error_stage"] or "",
                "error_code": row["error_code"] or "",
                "duration_samples_ns": json.dumps(
                    row["duration_samples_ns"], separators=(",", ":")
                ),
                "median_ns": row["median_ns"],
                "mad_ns": row["mad_ns"],
                "normalized_mad": (
                    row["mad_ns"] / median if median is not None else None
                ),
                "timed_input_sha256": row["timed_input_sha256"] or "",
                "executor_kind": row["executor"]["kind"],
                "requested_workers": row["executor"]["requested_workers"],
                "effective_workers": row["executor"]["effective_workers"],
                "resource_policy_id": row["resource_policy"]["policy_id"] or "",
                "resource_admitted": row["resource_policy"]["admitted"],
                "logical_work": row["resource_policy"]["logical_work"],
                "work_limit": row["resource_policy"]["work_limit"],
                "workspace_limit_bytes": (
                    resource_workspace
                    if resource_workspace is not None
                    else task_workspace
                ),
                **row["correctness"],
                "unavailable_evidence": json.dumps(
                    row["unavailable_evidence"], separators=(",", ":")
                ),
            }
        )
    return result


def _resource_signature(row: dict[str, Any]) -> tuple[Any, ...]:
    policy = row["resource_policy"]
    return (
        policy["policy_id"],
        policy["work_limit"],
        policy["workspace_limit_bytes"],
    )


def _comparison_exclusion(
    comparison: dict[str, Any],
    reference: dict[str, Any] | None,
    target: dict[str, Any] | None,
) -> str:
    comparison_class = comparison["comparison_class"]
    if comparison_class in HISTORICAL_COMPARISON_CLASSES:
        raise ValidationError("historical records cannot enter campaign comparisons")
    if comparison_class not in GATING_COMPARISON_CLASSES:
        return "non_gating_class"
    if reference is None or target is None:
        return "missing_row"
    if reference["scope_contract_id"] != target["scope_contract_id"]:
        raise ValidationError("comparison rows disagree on scope-contract boundary")
    if reference["status"] != target["status"]:
        return "status_drift"
    if reference["status"] != "ok":
        return "both_non_ok"
    if comparison_class == "raw_exact_input":
        reference_hash = reference["timed_input_sha256"]
        target_hash = target["timed_input_sha256"]
        if reference_hash is None or reference_hash != target_hash:
            raise ValidationError(
                "raw comparison has unequal or unavailable timed-input identity"
            )
        return ""
    reference_admitted = reference["resource_policy"]["admitted"]
    target_admitted = target["resource_policy"]["admitted"]
    if reference_admitted != target_admitted:
        return "resource_admission_drift"
    if reference_admitted is not True:
        return "not_common_admission"
    if _resource_signature(reference) != _resource_signature(target):
        return "resource_policy_drift"
    return ""


def _comparison_rows(campaign: Campaign) -> list[dict[str, Any]]:
    for row in campaign.rows:
        if (
            row.get("record_kind") != "timing"
            or row.get("schema_version") != SCHEMA_VERSION
        ):
            kind = row.get("record_kind")
            if kind == "historical_reference" or row.get(
                "comparison_class"
            ) in HISTORICAL_COMPARISON_CLASSES:
                raise ValidationError("historical records cannot enter Campaign.rows")
            raise ValidationError(
                "campaign comparison rows must be schema-0.4 timing records"
            )
    index = {
        (row["run_id"], row["case_id"], row["scope_contract_id"]): row
        for row in campaign.rows
    }
    result = []
    for comparison in campaign.manifest["comparisons"]:
        for case in campaign.manifest["cases"]:
            for scope in comparison["scope_contract_ids"]:
                reference_id = comparison["reference_run_id"]
                reference = (
                    index.get((reference_id, case["case_id"], scope))
                    if reference_id is not None
                    else None
                )
                target = index.get(
                    (comparison["target_run_id"], case["case_id"], scope)
                )
                exclusion = _comparison_exclusion(comparison, reference, target)
                eligible = not exclusion
                ratio = (
                    target["median_ns"] / reference["median_ns"]
                    if eligible and reference is not None and target is not None
                    else None
                )
                result.append(
                    {
                        "comparison_id": comparison["id"],
                        "comparison_class": comparison["comparison_class"],
                        "semantic_equivalence_class": comparison[
                            "semantic_equivalence_class"
                        ],
                        "reference_run_id": reference_id or "",
                        "target_run_id": comparison["target_run_id"],
                        "case_id": case["case_id"],
                        "family": case["family"],
                        "source_basis": case["source_basis"],
                        "degree": case["degree"],
                        "scope_contract_id": scope,
                        "eligible": eligible,
                        "exclusion_reason": exclusion,
                        "reference_status": (
                            reference["status"] if reference is not None else ""
                        ),
                        "target_status": target["status"] if target is not None else "",
                        "reference_error_code": (
                            reference["error_code"] or ""
                            if reference is not None
                            else ""
                        ),
                        "target_error_code": (
                            target["error_code"] or ""
                            if target is not None
                            else ""
                        ),
                        "reference_median_ns": (
                            reference["median_ns"] if reference is not None else None
                        ),
                        "target_median_ns": (
                            target["median_ns"] if target is not None else None
                        ),
                        "ratio": ratio,
                        "speedup": (1.0 / ratio if ratio is not None else None),
                        "reference_timed_input_sha256": (
                            reference["timed_input_sha256"] or ""
                            if reference is not None
                            else ""
                        ),
                        "target_timed_input_sha256": (
                            target["timed_input_sha256"] or ""
                            if target is not None
                            else ""
                        ),
                        "reference_resource_admitted": (
                            reference["resource_policy"]["admitted"]
                            if reference is not None
                            else None
                        ),
                        "target_resource_admitted": (
                            target["resource_policy"]["admitted"]
                            if target is not None
                            else None
                        ),
                    }
                )
    return result


def _aggregate_rows(comparisons: list[dict[str, Any]]) -> list[dict[str, Any]]:
    groups: dict[tuple[str, str], list[dict[str, Any]]] = defaultdict(list)
    for row in comparisons:
        comparison_class = row.get("comparison_class")
        if comparison_class in HISTORICAL_COMPARISON_CLASSES:
            raise ValidationError("historical records cannot enter ratio aggregation")
        if comparison_class not in COMPARISON_CLASSES:
            raise ValidationError("unknown comparison class cannot enter aggregation")
        if not row["eligible"]:
            continue
        if comparison_class not in GATING_COMPARISON_CLASSES:
            raise ValidationError("non-gating comparison cannot be eligible")
        ratio = row.get("ratio")
        if (
            not isinstance(ratio, (int, float))
            or isinstance(ratio, bool)
            or not math.isfinite(ratio)
            or ratio <= 0.0
        ):
            raise ValidationError(
                "eligible comparison ratio must be finite and positive"
            )
        groups[(row["comparison_id"], row["scope_contract_id"])].append(row)
    result = []
    for (comparison_id, scope), rows in sorted(groups.items()):
        ratios = [row["ratio"] for row in rows]
        strata: dict[tuple[str, ...], list[float]] = defaultdict(list)
        for row in rows:
            strata[(row["family"], row["source_basis"])].append(math.log(row["ratio"]))
        ci_low, ci_high = _bootstrap_interval(
            strata, f"{comparison_id}:{scope}:{len(rows)}"
        )
        ratio = _geometric_mean(ratios)
        first = rows[0]
        result.append(
            {
                "comparison_id": comparison_id,
                "comparison_class": first["comparison_class"],
                "semantic_equivalence_class": first["semantic_equivalence_class"],
                "reference_run_id": first["reference_run_id"],
                "target_run_id": first["target_run_id"],
                "scope_contract_id": scope,
                "pair_count": len(rows),
                "geometric_mean_ratio": ratio,
                "ratio_ci_low": ci_low,
                "ratio_ci_high": ci_high,
                "geometric_mean_speedup": 1.0 / ratio,
                "speedup_ci_low": 1.0 / ci_high,
                "speedup_ci_high": 1.0 / ci_low,
            }
        )
    return result


def _write_csv(path: Path, fields: list[str], rows: list[dict[str, Any]]) -> None:
    with path.open("w", newline="", encoding="utf-8") as destination:
        writer = csv.DictWriter(destination, fieldnames=fields, lineterminator="\n")
        writer.writeheader()
        for row in rows:
            writer.writerow(
                {
                    field: (
                        _format_bool(row[field])
                        if isinstance(row[field], bool)
                        or (
                            row[field] is None
                            and field.endswith("admitted")
                        )
                        else _format_number(row[field])
                        if isinstance(row[field], (int, float)) or row[field] is None
                        else row[field]
                    )
                    for field in fields
                }
            )


def analyze_campaign(
    campaign: Campaign, output_directory: str | Path
) -> dict[str, Any]:
    output = Path(output_directory)
    if output.exists():
        raise FileExistsError(f"analysis output already exists: {output}")
    output.parent.mkdir(parents=True, exist_ok=True)

    comparisons = _comparison_rows(campaign)
    per_case = _per_case_rows(campaign)
    aggregates = _aggregate_rows(comparisons)
    comparison_counts: dict[str, Counter[str]] = defaultdict(Counter)
    for row in comparisons:
        comparison_counts[row["comparison_id"]][
            "eligible" if row["eligible"] else row["exclusion_reason"]
        ] += 1
    declarations = {item["id"]: item for item in campaign.manifest["comparisons"]}
    comparison_summary = [
        {
            "id": comparison_id,
            "comparison_class": declarations[comparison_id]["comparison_class"],
            "reference_run_id": declarations[comparison_id]["reference_run_id"],
            "target_run_id": declarations[comparison_id]["target_run_id"],
            "eligible_pairs": counts["eligible"],
            "exclusions": {
                key: value for key, value in sorted(counts.items()) if key != "eligible"
            },
        }
        for comparison_id, counts in sorted(comparison_counts.items())
    ]
    summary = {
        "schema_version": campaign.manifest["schema_version"],
        "campaign_id": campaign.manifest["campaign_id"],
        "rows": len(campaign.rows),
        "expected_rows": _expected_row_count(campaign),
        "complete": len(campaign.rows) == _expected_row_count(campaign),
        "record_kind": "timing",
        "comparisons": comparison_summary,
        "aggregate_groups": len(aggregates),
        "bootstrap": {
            "iterations": BOOTSTRAP_ITERATIONS,
            "confidence": BOOTSTRAP_CONFIDENCE,
            "method": "deterministic paired percentile bootstrap of log-ratios",
            "strata": ["family", "source_basis"],
        },
        "non_gating_classes_aggregated": False,
    }

    stage = Path(tempfile.mkdtemp(prefix=f".{output.name}.stage-", dir=output.parent))
    try:
        _write_csv(stage / "per_case.csv", _PER_CASE_FIELDS, per_case)
        _write_csv(stage / "comparisons.csv", _COMPARISON_FIELDS, comparisons)
        _write_csv(stage / "aggregate.csv", _AGGREGATE_FIELDS, aggregates)
        (stage / "summary.json").write_text(
            json.dumps(summary, indent=2, sort_keys=True) + "\n", encoding="utf-8"
        )
        stage.rename(output)
    except BaseException:
        shutil.rmtree(stage, ignore_errors=True)
        raise
    return summary


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=(
            "Validate and analyze NLFT campaign schema 0.4.0, writing "
            "per_case.csv, comparisons.csv, aggregate.csv, and summary.json."
        )
    )
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--input", type=Path, required=True, dest="results")
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument(
        "--allow-partial",
        action="store_true",
        help="analyze a strict subset of manifest timing rows (never the default)",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    args = _parser().parse_args(argv)
    try:
        campaign = load_campaign(
            args.manifest,
            args.results,
            allow_partial=args.allow_partial,
        )
        summary = analyze_campaign(campaign, args.output_dir)
    except (ValidationError, OSError) as error:
        print(f"analysis failed: {error}", file=sys.stderr)
        return 2
    print(
        json.dumps(
            {
                "campaign_id": summary["campaign_id"],
                "rows": summary["rows"],
                "complete": summary["complete"],
                "output_dir": str(args.output_dir),
            },
            sort_keys=True,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
