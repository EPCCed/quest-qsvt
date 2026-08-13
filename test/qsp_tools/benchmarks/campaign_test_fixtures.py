from __future__ import annotations

import hashlib
import json
from pathlib import Path
from typing import Any


SCOPES = [
    "inverse_only",
    "completion_inverse",
    "validated_roundtrip",
    "solver",
]

CONFIGURATIONS = [
    ("baseline", False, None),
    ("candidate_openmp_off", False, None),
    ("candidate_openmp_1", True, 1),
    ("candidate_openmp_2", True, 2),
    ("candidate_openmp_4", True, 4),
    ("candidate_openmp_8", True, 8),
    ("candidate_openmp_11", True, 11),
]


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def make_fixture(
    root: Path, case_count: int = 62
) -> tuple[dict[str, Any], list[dict[str, Any]]]:
    cases = [
        {
            "case_id": f"case_{index:03d}",
            "family": "random" if index % 2 == 0 else "filter",
            "source_basis": "Monomial" if index % 3 else "Chebyshev",
            "degree": 10 + index,
        }
        for index in range(case_count)
    ]
    corpus_document = {
        "schema_version": "1.0.0",
        "campaign_profile": "unit-test-full",
        "seed": 1337,
        "cases": cases,
    }
    corpus_bytes = (
        json.dumps(corpus_document, sort_keys=True, separators=(",", ":")) + "\n"
    ).encode()
    corpus_path = root / "corpus.json"
    corpus_path.write_bytes(corpus_bytes)

    corpus = {
        "path": corpus_path.name,
        "sha256": _sha256(corpus_bytes),
        "bytes": len(corpus_bytes),
        "schema_version": "1.0.0",
        "profile": "unit-test-full",
        "seed": 1337,
    }
    configurations = []
    for index, (config_id, available, requested) in enumerate(CONFIGURATIONS):
        configurations.append(
            {
                "id": config_id,
                "run_id": f"run-{config_id}",
                "implementation": {
                    "label": config_id,
                    "git_commit": f"{index + 1:040x}",
                    "git_dirty": False,
                },
                "openmp_available": available,
                "requested_threads": requested,
                "provenance_sha256": f"{index + 11:064x}",
            }
        )

    manifest = {
        "schema_version": "0.2.0",
        "campaign_id": "unit-test-campaign",
        "corpus": corpus,
        "scopes": SCOPES,
        "mode": "canonical",
        "warmup_count": 1,
        "sample_count": 5,
        "configurations": configurations,
        "cases": cases,
        "expected_invalid": {cases[-1]["case_id"]: "noncontractive"},
    }
    rows = [
        make_row(manifest, config, case, scope)
        for config in configurations
        for case in cases
        for scope in SCOPES
    ]
    return manifest, rows


def make_row(
    manifest: dict[str, Any],
    config: dict[str, Any],
    case: dict[str, Any],
    scope: str,
    *,
    samples: list[int] | None = None,
    status: str = "ok",
    error_stage: str | None = None,
    metrics: dict[str, Any] | None = None,
) -> dict[str, Any]:
    samples = samples or [80, 90, 100, 130, 140]
    sorted_samples = sorted(samples)
    median = sorted_samples[len(sorted_samples) // 2]
    deviations = sorted(abs(value - median) for value in samples)
    mad = deviations[len(deviations) // 2]
    if metrics is None:
        metrics = {
            "completion_error_l2": 1.0e-12,
            "inlft_error_l2": 2.0e-12,
            "inlft_error_linf": 3.0e-12,
            "gamma_count": case["degree"] + 1,
        }
    if status != "ok":
        samples = []
        median = None
        mad = None
        metrics = None
        error_stage = error_stage or "admission"

    requested = config["requested_threads"]
    effective = requested if requested is not None else 1
    return {
        "schema_version": "0.2.0",
        "run_id": config["run_id"],
        "implementation": config["implementation"],
        "corpus": manifest["corpus"],
        "case_id": case["case_id"],
        "family": case["family"],
        "source_basis": case["source_basis"],
        "degree": case["degree"],
        "scope": scope,
        "mode": "canonical",
        "status": status,
        "error_stage": error_stage,
        "duration_ns": median,
        "median_ns": median,
        "mad_ns": mad,
        "warmup_count": 1,
        "sample_count": 5,
        "duration_samples_ns": samples,
        "execution_route": {
            "openmp_available": config["openmp_available"],
            "requested_threads": requested,
            "effective_max_threads": effective,
            "task_cutoff_coefficients": 2048,
            "phases": ["admission", "weiss", "nlft"],
        },
        "metrics": metrics,
        "provenance_sha256": config["provenance_sha256"],
        "timestamp_utc": "2026-08-13T12:00:00Z",
    }


def write_campaign(
    root: Path, manifest: dict[str, Any], rows: list[dict[str, Any]]
) -> tuple[Path, Path]:
    manifest_path = root / "manifest.json"
    results_path = root / "results.jsonl"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")
    results_path.write_text("".join(json.dumps(row) + "\n" for row in rows))
    return manifest_path, results_path
