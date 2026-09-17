#!/usr/bin/env python3
"""Analyze a validated NLFT OpenMP timing campaign deterministically."""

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
from pathlib import Path
from typing import Any, Iterable

from campaign_validation import (
    Campaign,
    ValidationError,
    expects_admission_error,
    load_campaign,
)


BOOTSTRAP_ITERATIONS = 20_000
BOOTSTRAP_CONFIDENCE = 0.95
_CROSSOVER_RULE = "first degree faster at every tested larger degree"

_PER_CASE_FIELDS = [
    "case_id",
    "family",
    "source_basis",
    "degree",
    "scope",
    "configuration",
    "status",
    "error_stage",
    "expected_invalid",
    "correctness_pass",
    "correctness_violations",
    "median_ns",
    "mad_ns",
    "normalized_mad",
    "baseline_status",
    "baseline_ratio",
    "baseline_speedup",
    "one_thread_status",
    "scaling_ratio",
    "scaling_speedup",
    "efficiency",
    "completion_error_l2",
    "inlft_error_l2",
    "inlft_error_linf",
    "solver_response_linf",
    "gamma_count",
]

_AGGREGATE_FIELDS = [
    "comparison_kind",
    "reference_configuration",
    "configuration",
    "requested_threads",
    "group_level",
    "scope",
    "family",
    "source_basis",
    "total_pair_count",
    "case_count",
    "expected_invalid_count",
    "non_ok_pair_count",
    "geometric_mean_ratio",
    "ratio_ci_low",
    "ratio_ci_high",
    "geometric_mean_speedup",
    "speedup_ci_low",
    "speedup_ci_high",
    "efficiency",
    "slowdown_flag",
]

_CHANGE_FIELDS = [
    "case_id",
    "family",
    "source_basis",
    "degree",
    "scope",
    "configuration",
    "expected_invalid",
    "change_kinds",
    "route_changed",
    "status_changed",
    "error_stage_changed",
    "metrics_changed",
    "baseline_status",
    "candidate_status",
    "baseline_error_stage",
    "candidate_error_stage",
    "baseline_route",
    "candidate_route",
    "completion_error_l2_delta",
    "inlft_error_l2_delta",
    "inlft_error_linf_delta",
    "gamma_count_delta",
    "baseline_solver_response_linf",
    "candidate_solver_response_linf",
    "solver_response_linf_delta",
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


def _algorithmic_route(row: dict[str, Any]) -> tuple[str, ...]:
    """Return route semantics, excluding the intentionally varied runtime shape."""

    return tuple(row["execution_route"]["phases"])


def _geometric_mean(values: Iterable[float]) -> float:
    logs = [math.log(value) for value in values]
    return math.exp(math.fsum(logs) / len(logs))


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
    """Bootstrap paired log-ratios, retaining each stratum's cardinality."""

    seed = int.from_bytes(hashlib.sha256(seed_material.encode()).digest()[:16], "big")
    generator = random.Random(seed)
    ordered = [(key, sorted(values)) for key, values in sorted(strata.items())]
    total = sum(len(values) for _, values in ordered)
    replicates: list[float] = []
    append = replicates.append
    for _ in range(BOOTSTRAP_ITERATIONS):
        log_sum = 0.0
        for _, values in ordered:
            count = len(values)
            log_sum += math.fsum(values[generator.randrange(count)] for _ in range(count))
        append(math.exp(log_sum / total))
    replicates.sort()
    tail = (1.0 - BOOTSTRAP_CONFIDENCE) / 2.0
    return _percentile(replicates, tail), _percentile(replicates, 1.0 - tail)


def _index_rows(campaign: Campaign) -> dict[tuple[str, str, str], dict[str, Any]]:
    return {
        (row["implementation"]["label"], row["case_id"], row["scope"]): row
        for row in campaign.rows
    }


def _comparison_specs(campaign: Campaign) -> list[dict[str, Any]]:
    configs = {item["id"]: item for item in campaign.manifest["configurations"]}
    result = []
    for target in (
        "candidate_openmp_off",
        "candidate_openmp_1",
        "candidate_openmp_2",
        "candidate_openmp_4",
        "candidate_openmp_8",
        "candidate_openmp_11",
    ):
        result.append(
            {
                "kind": "baseline",
                "reference": "baseline",
                "target": target,
                "threads": configs[target]["requested_threads"],
            }
        )
    for target in (
        "candidate_openmp_2",
        "candidate_openmp_4",
        "candidate_openmp_8",
        "candidate_openmp_11",
    ):
        result.append(
            {
                "kind": "scaling",
                "reference": "candidate_openmp_1",
                "target": target,
                "threads": configs[target]["requested_threads"],
            }
        )
    return result


def _pair_data(
    campaign: Campaign,
    index: dict[tuple[str, str, str], dict[str, Any]],
    spec: dict[str, Any],
) -> list[dict[str, Any]]:
    invalid = set(campaign.manifest["expected_invalid"])
    pairs = []
    for case in campaign.manifest["cases"]:
        for scope in campaign.manifest["scopes"]:
            reference = index.get((spec["reference"], case["case_id"], scope))
            target = index.get((spec["target"], case["case_id"], scope))
            expected_invalid = expects_admission_error(case, scope, invalid)
            is_valid = (
                not expected_invalid
                and reference is not None
                and target is not None
                and reference["status"] == "ok"
                and target["status"] == "ok"
            )
            ratio = None
            if is_valid:
                ratio = target["median_ns"] / reference["median_ns"]
            pairs.append(
                {
                    "case_id": case["case_id"],
                    "family": case["family"],
                    "source_basis": case["source_basis"],
                    "degree": case["degree"],
                    "scope": scope,
                    "expected_invalid": expected_invalid,
                    "reference_status": (
                        reference["status"] if reference is not None else "missing"
                    ),
                    "target_status": target["status"] if target is not None else "missing",
                    "ratio": ratio,
                }
            )
    return pairs


def _aggregate_record(
    spec: dict[str, Any],
    pairs: list[dict[str, Any]],
    *,
    group_level: str,
    scope: str,
    family: str,
    source_basis: str,
) -> dict[str, Any]:
    valid = [pair for pair in pairs if pair["ratio"] is not None]
    invalid_count = len(
        {pair["case_id"] for pair in pairs if pair["expected_invalid"]}
    )
    non_ok_count = sum(
        not pair["expected_invalid"]
        and (pair["reference_status"] != "ok" or pair["target_status"] != "ok")
        for pair in pairs
    )
    ratio = low = high = speedup = speedup_low = speedup_high = efficiency = None
    slowdown_flag = None
    if valid:
        ratios = [pair["ratio"] for pair in valid]
        ratio = _geometric_mean(ratios)
        if group_level == "campaign":
            stratum = lambda pair: (
                pair["scope"],
                pair["family"],
                pair["source_basis"],
            )
        elif group_level == "scope":
            stratum = lambda pair: (pair["family"], pair["source_basis"])
        else:
            stratum = lambda pair: (pair["family"], pair["source_basis"])
        strata: dict[tuple[str, ...], list[float]] = defaultdict(list)
        for pair in valid:
            strata[stratum(pair)].append(math.log(pair["ratio"]))
        seed_material = "|".join(
            (
                spec["kind"],
                spec["reference"],
                spec["target"],
                group_level,
                scope,
                family,
                source_basis,
            )
        )
        low, high = _bootstrap_interval(dict(strata), seed_material)
        speedup = 1.0 / ratio
        speedup_low = 1.0 / high
        speedup_high = 1.0 / low
        if spec["kind"] == "scaling":
            efficiency = speedup / spec["threads"]
        if spec["kind"] == "baseline":
            slowdown_flag = ratio > 1.10 and low > 1.0

    return {
        "comparison_kind": spec["kind"],
        "reference_configuration": spec["reference"],
        "configuration": spec["target"],
        "requested_threads": _format_number(spec["threads"]),
        "group_level": group_level,
        "scope": scope,
        "family": family,
        "source_basis": source_basis,
        "total_pair_count": len(pairs),
        "case_count": len({pair["case_id"] for pair in valid}),
        "expected_invalid_count": invalid_count,
        "non_ok_pair_count": non_ok_count,
        "geometric_mean_ratio": _format_number(ratio),
        "ratio_ci_low": _format_number(low),
        "ratio_ci_high": _format_number(high),
        "geometric_mean_speedup": _format_number(speedup),
        "speedup_ci_low": _format_number(speedup_low),
        "speedup_ci_high": _format_number(speedup_high),
        "efficiency": _format_number(efficiency),
        "slowdown_flag": _format_bool(slowdown_flag),
    }


def _aggregate_rows(
    campaign: Campaign, index: dict[tuple[str, str, str], dict[str, Any]]
) -> tuple[list[dict[str, Any]], dict[tuple[str, str], list[dict[str, Any]]]]:
    rows = []
    pair_sets: dict[tuple[str, str], list[dict[str, Any]]] = {}
    for spec in _comparison_specs(campaign):
        pairs = _pair_data(campaign, index, spec)
        if not pairs:
            continue
        pair_sets[(spec["kind"], spec["target"])] = pairs
        rows.append(
            _aggregate_record(
                spec,
                pairs,
                group_level="campaign",
                scope="all",
                family="all",
                source_basis="all",
            )
        )
        for scope in campaign.manifest["scopes"]:
            scoped = [pair for pair in pairs if pair["scope"] == scope]
            if not scoped:
                continue
            rows.append(
                _aggregate_record(
                    spec,
                    scoped,
                    group_level="scope",
                    scope=scope,
                    family="all",
                    source_basis="all",
                )
            )
            exact_groups: dict[tuple[str, str], list[dict[str, Any]]] = defaultdict(list)
            for pair in scoped:
                exact_groups[(pair["family"], pair["source_basis"])].append(pair)
            for (family, source_basis), group in sorted(exact_groups.items()):
                rows.append(
                    _aggregate_record(
                        spec,
                        group,
                        group_level="scope_family_basis",
                        scope=scope,
                        family=family,
                        source_basis=source_basis,
                    )
                )
    return rows, pair_sets


def _per_case_rows(
    campaign: Campaign, index: dict[tuple[str, str, str], dict[str, Any]]
) -> list[dict[str, Any]]:
    invalid = set(campaign.manifest["expected_invalid"])
    tolerances = campaign.manifest["configurations"][0]["provenance"]["method"][
        "tolerances"
    ]
    config_order = [config["id"] for config in campaign.manifest["configurations"]]
    result = []
    for scope in campaign.manifest["scopes"]:
        for case in campaign.manifest["cases"]:
            for config_id in config_order:
                row = index.get((config_id, case["case_id"], scope))
                if row is None:
                    continue
                expected_invalid = expects_admission_error(case, scope, invalid)
                baseline = index.get(("baseline", case["case_id"], scope))
                one_thread = index.get(
                    ("candidate_openmp_1", case["case_id"], scope)
                )
                baseline_ratio = baseline_speedup = None
                scaling_ratio = scaling_speedup = efficiency = None
                if not expected_invalid and row["status"] == "ok":
                    if baseline is not None and baseline["status"] == "ok":
                        baseline_ratio = row["median_ns"] / baseline["median_ns"]
                        baseline_speedup = 1.0 / baseline_ratio
                    if (
                        config_id.startswith("candidate_openmp_")
                        and config_id != "candidate_openmp_off"
                    ):
                        if one_thread is not None and one_thread["status"] == "ok":
                            scaling_ratio = row["median_ns"] / one_thread["median_ns"]
                            scaling_speedup = 1.0 / scaling_ratio
                            threads = row["execution_route"]["requested_threads"]
                            efficiency = scaling_speedup / threads
                metrics = row["metrics"] or {}
                correctness_violations = []
                if not expected_invalid:
                    if row["status"] != "ok":
                        correctness_violations.append(f"status:{row['status']}")
                    else:
                        correctness_violations.extend(
                            key
                            for key, limit in tolerances.items()
                            if metrics[key] is not None and metrics[key] > limit
                        )
                    if config_id != "baseline" and baseline is not None:
                        if row["status"] != baseline["status"]:
                            correctness_violations.append("status_changed")
                        if row["error_stage"] != baseline["error_stage"]:
                            correctness_violations.append("error_stage_changed")
                        if _algorithmic_route(row) != _algorithmic_route(baseline):
                            correctness_violations.append("route_changed")
                correctness_pass = expected_invalid or not correctness_violations
                normalized_mad = None
                if row["status"] == "ok":
                    normalized_mad = row["mad_ns"] / row["median_ns"]
                result.append(
                    {
                        "case_id": case["case_id"],
                        "family": case["family"],
                        "source_basis": case["source_basis"],
                        "degree": case["degree"],
                        "scope": scope,
                        "configuration": config_id,
                        "status": row["status"],
                        "error_stage": row["error_stage"] or "",
                        "expected_invalid": _format_bool(expected_invalid),
                        "correctness_pass": _format_bool(correctness_pass),
                        "correctness_violations": ";".join(correctness_violations),
                        "median_ns": _format_number(row["median_ns"]),
                        "mad_ns": _format_number(row["mad_ns"]),
                        "normalized_mad": _format_number(normalized_mad),
                        "baseline_status": baseline["status"] if baseline else "missing",
                        "baseline_ratio": _format_number(baseline_ratio),
                        "baseline_speedup": _format_number(baseline_speedup),
                        "one_thread_status": one_thread["status"] if one_thread else "missing",
                        "scaling_ratio": _format_number(scaling_ratio),
                        "scaling_speedup": _format_number(scaling_speedup),
                        "efficiency": _format_number(efficiency),
                        "completion_error_l2": _format_number(
                            metrics.get("completion_error_l2")
                        ),
                        "inlft_error_l2": _format_number(
                            metrics.get("inlft_error_l2")
                        ),
                        "inlft_error_linf": _format_number(
                            metrics.get("inlft_error_linf")
                        ),
                        "solver_response_linf": _format_number(
                            metrics.get("solver_response_linf")
                        ),
                        "gamma_count": _format_number(metrics.get("gamma_count")),
                    }
                )
    return result


def _metric_deltas(
    baseline: dict[str, Any], candidate: dict[str, Any]
) -> dict[str, str]:
    if baseline["metrics"] is None or candidate["metrics"] is None:
        return {
            "completion_error_l2_delta": "",
            "inlft_error_l2_delta": "",
            "inlft_error_linf_delta": "",
            "gamma_count_delta": "",
            "baseline_solver_response_linf": "",
            "candidate_solver_response_linf": "",
            "solver_response_linf_delta": "",
        }
    result = {
        key + "_delta": _format_number(candidate["metrics"][key] - baseline["metrics"][key])
        for key in (
            "completion_error_l2",
            "inlft_error_l2",
            "inlft_error_linf",
            "gamma_count",
        )
    }
    baseline_response = baseline["metrics"]["solver_response_linf"]
    candidate_response = candidate["metrics"]["solver_response_linf"]
    response_delta = None
    if baseline_response is not None and candidate_response is not None:
        response_delta = candidate_response - baseline_response
    result.update(
        {
            "baseline_solver_response_linf": _format_number(baseline_response),
            "candidate_solver_response_linf": _format_number(candidate_response),
            "solver_response_linf_delta": _format_number(response_delta),
        }
    )
    return result


def _change_rows(
    campaign: Campaign, index: dict[tuple[str, str, str], dict[str, Any]]
) -> list[dict[str, Any]]:
    invalid = set(campaign.manifest["expected_invalid"])
    targets = [config["id"] for config in campaign.manifest["configurations"]][1:]
    result = []
    for scope in campaign.manifest["scopes"]:
        for case in campaign.manifest["cases"]:
            baseline = index.get(("baseline", case["case_id"], scope))
            if baseline is None:
                continue
            for target in targets:
                candidate = index.get((target, case["case_id"], scope))
                if candidate is None:
                    continue
                changes = {
                    "route": _algorithmic_route(candidate)
                    != _algorithmic_route(baseline),
                    "status": candidate["status"] != baseline["status"],
                    "error_stage": candidate["error_stage"] != baseline["error_stage"],
                    "metrics": candidate["metrics"] != baseline["metrics"],
                }
                if not any(changes.values()):
                    continue
                result.append(
                    {
                        "case_id": case["case_id"],
                        "family": case["family"],
                        "source_basis": case["source_basis"],
                        "degree": case["degree"],
                        "scope": scope,
                        "configuration": target,
                        "expected_invalid": _format_bool(
                            expects_admission_error(case, scope, invalid)
                        ),
                        "change_kinds": ";".join(
                            name for name, changed in changes.items() if changed
                        ),
                        "route_changed": _format_bool(changes["route"]),
                        "status_changed": _format_bool(changes["status"]),
                        "error_stage_changed": _format_bool(changes["error_stage"]),
                        "metrics_changed": _format_bool(changes["metrics"]),
                        "baseline_status": baseline["status"],
                        "candidate_status": candidate["status"],
                        "baseline_error_stage": baseline["error_stage"] or "",
                        "candidate_error_stage": candidate["error_stage"] or "",
                        "baseline_route": json.dumps(
                            baseline["execution_route"], sort_keys=True, separators=(",", ":")
                        ),
                        "candidate_route": json.dumps(
                            candidate["execution_route"], sort_keys=True, separators=(",", ":")
                        ),
                        **_metric_deltas(baseline, candidate),
                    }
                )
    return result


def _crossovers(
    pair_sets: dict[tuple[str, str], list[dict[str, Any]]]
) -> list[dict[str, Any]]:
    result = []
    for (kind, configuration), pairs in sorted(pair_sets.items()):
        if kind != "scaling":
            continue
        for scope in sorted({pair["scope"] for pair in pairs}):
            expected_valid = [
                pair
                for pair in pairs
                if pair["scope"] == scope and not pair["expected_invalid"]
            ]
            incomplete = [pair for pair in expected_valid if pair["ratio"] is None]
            degrees = sorted({pair["degree"] for pair in expected_valid})
            if incomplete:
                result.append(
                    {
                        "configuration": configuration,
                        "scope": scope,
                        "degree": None,
                        "tested_degrees": degrees,
                        "complete_evidence": False,
                        "reason": "missing_or_non_ok_expected_valid_evidence",
                        "incomplete_pairs": [
                            {
                                "case_id": pair["case_id"],
                                "degree": pair["degree"],
                                "reference_status": pair["reference_status"],
                                "target_status": pair["target_status"],
                            }
                            for pair in incomplete
                        ],
                        "rule": _CROSSOVER_RULE,
                    }
                )
                continue
            by_degree: dict[int, list[float]] = defaultdict(list)
            for pair in expected_valid:
                if pair["ratio"] is not None:
                    by_degree[pair["degree"]].append(pair["ratio"])
            degree_ratios = {
                degree: _geometric_mean(by_degree[degree]) for degree in degrees
            }
            crossover = None
            for index, degree in enumerate(degrees):
                if all(degree_ratios[later] < 1.0 for later in degrees[index:]):
                    crossover = degree
                    break
            result.append(
                {
                    "configuration": configuration,
                    "scope": scope,
                    "degree": crossover,
                    "tested_degrees": degrees,
                    "complete_evidence": True,
                    "reason": "observed" if crossover is not None else "no_stable_speedup",
                    "incomplete_pairs": [],
                    "rule": _CROSSOVER_RULE,
                }
            )
    return result


def _write_csv(path: Path, fields: list[str], rows: list[dict[str, Any]]) -> None:
    with path.open("w", newline="", encoding="utf-8") as destination:
        writer = csv.DictWriter(destination, fieldnames=fields, lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def analyze_campaign(campaign: Campaign, output_directory: str | Path) -> dict[str, Any]:
    """Write the four deterministic campaign analysis artifacts."""

    output = Path(output_directory)
    if output.exists():
        if not output.is_dir() or any(output.iterdir()):
            raise FileExistsError(f"output directory is nonempty or not a directory: {output}")
    output.parent.mkdir(parents=True, exist_ok=True)
    index = _index_rows(campaign)
    per_case = _per_case_rows(campaign, index)
    aggregates, pair_sets = _aggregate_rows(campaign, index)
    changes = _change_rows(campaign, index)
    crossovers = _crossovers(pair_sets)

    correctness_rows = [
        row for row in per_case if row["expected_invalid"] != "true"
    ]
    correctness_failures = [
        row for row in correctness_rows if row["correctness_pass"] != "true"
    ]
    correctness_violations = [
        {
            "configuration": row["configuration"],
            "case_id": row["case_id"],
            "scope": row["scope"],
            "violations": row["correctness_violations"].split(";"),
        }
        for row in correctness_failures
    ]

    expected_invalid = set(campaign.manifest["expected_invalid"])
    cases_by_id = {
        case["case_id"]: case for case in campaign.manifest["cases"]
    }
    invalid_rows = [
        row
        for row in campaign.rows
        if expects_admission_error(
            cases_by_id[row["case_id"]], row["scope"], expected_invalid
        )
    ]
    status_counts: dict[str, Counter[str]] = defaultdict(Counter)
    build_stamps: dict[str, str] = {}
    for row in campaign.rows:
        configuration = row["implementation"]["label"]
        status_counts[configuration][row["status"]] += 1
        build_stamps[configuration] = row["build_stamp_sha256"]
    expected_rows = (
        len(campaign.manifest["cases"])
        * len(campaign.manifest["scopes"])
        * len(campaign.manifest["configurations"])
    )
    slowdown_flags = [
        {
            "configuration": row["configuration"],
            "group_level": row["group_level"],
            "scope": row["scope"],
            "family": row["family"],
            "source_basis": row["source_basis"],
        }
        for row in aggregates
        if row["slowdown_flag"] == "true"
    ]
    summary = {
        "schema_version": campaign.manifest["schema_version"],
        "campaign_id": campaign.manifest["campaign_id"],
        "source_commits": campaign.manifest["source_commits"],
        "openmp_runtime": campaign.manifest["openmp_runtime"],
        "dependency_provenance": campaign.manifest["configurations"][0]["provenance"][
            "build"
        ]["dependency_provenance"],
        "toolchain_provenance": campaign.manifest["configurations"][0]["provenance"][
            "build"
        ]["toolchain_provenance"],
        "complete": len(campaign.rows) == expected_rows,
        "rows": len(campaign.rows),
        "expected_rows": expected_rows,
        "cases": len(campaign.manifest["cases"]),
        "scopes": campaign.manifest["scopes"],
        "configurations": [
            config["id"] for config in campaign.manifest["configurations"]
        ],
        "build_stamps": dict(sorted(build_stamps.items())),
        "bootstrap": {
            "iterations": BOOTSTRAP_ITERATIONS,
            "confidence": BOOTSTRAP_CONFIDENCE,
            "method": "deterministic paired percentile bootstrap of log-ratios",
            "strata": ["scope", "family", "source_basis"],
        },
        "comparability": {
            "same_host_build_method": True,
            "validated_before_pairing": True,
            "invariants": [
                "host",
                "compiler",
                "source commits",
                "Release flags",
                "dependency set",
                "dependency roots/files and compiler wrapper inputs",
                "OpenMP runtime",
                "corpus",
                "timing scopes",
                "tolerances",
            ],
        },
        "status_counts": {
            config: dict(sorted(counts.items()))
            for config, counts in sorted(status_counts.items())
        },
        "expected_invalid": {
            "analytic_cases": len(expected_invalid),
            "excluded_endpoint_rows": len(invalid_rows),
            "excluded_from_timing_aggregates": True,
        },
        "correctness": {
            "pass": not correctness_failures,
            "evaluated_rows": len(correctness_rows),
            "failed_rows": len(correctness_failures),
            "tolerances": campaign.manifest["configurations"][0]["provenance"][
                "method"
            ]["tolerances"],
            "violations": correctness_violations,
            "performance_is_ci_gate": False,
        },
        "changes": {
            "rows": len(changes),
            "route_rows": sum(row["route_changed"] == "true" for row in changes),
            "status_rows": sum(row["status_changed"] == "true" for row in changes),
            "error_stage_rows": sum(
                row["error_stage_changed"] == "true" for row in changes
            ),
            "metric_rows": sum(row["metrics_changed"] == "true" for row in changes),
        },
        "aggregate_groups": len(aggregates),
        "slowdown_flags": slowdown_flags,
        "crossovers": crossovers,
        "crossover_rule": _CROSSOVER_RULE,
    }
    stage = Path(
        tempfile.mkdtemp(prefix=f".{output.name}.stage-", dir=output.parent)
    )
    try:
        _write_csv(stage / "per_case.csv", _PER_CASE_FIELDS, per_case)
        _write_csv(stage / "aggregate.csv", _AGGREGATE_FIELDS, aggregates)
        _write_csv(stage / "route_changes.csv", _CHANGE_FIELDS, changes)
        (stage / "summary.json").write_text(
            json.dumps(summary, indent=2, sort_keys=True) + "\n", encoding="utf-8"
        )
        if output.exists():
            output.rmdir()
        stage.rename(output)
    except BaseException:
        shutil.rmtree(stage, ignore_errors=True)
        raise
    return summary


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=(
            "Validate and analyze NLFT OpenMP campaign schema 0.4.0, writing "
            "per_case.csv, aggregate.csv, route_changes.csv, and summary.json."
        )
    )
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--input", type=Path, required=True, dest="results")
    parser.add_argument("--compile-contract-index", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument(
        "--allow-partial",
        action="store_true",
        help="analyze a strict subset of manifest rows (never the default)",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    args = _parser().parse_args(argv)
    try:
        campaign = load_campaign(
            args.manifest,
            args.results,
            allow_partial=args.allow_partial,
            compile_contract_index_path=args.compile_contract_index,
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
