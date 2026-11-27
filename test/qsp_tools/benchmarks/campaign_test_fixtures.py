from __future__ import annotations

import hashlib
import json
from pathlib import Path
from typing import Any

import campaign_validation as contract


SCOPES = list(contract.SCOPES)
MAIN_COMMIT = "a932e7e081ac3766cad19ad6f8f4b920c8fa7fcf"
SERIAL_COMMIT = "37b5f974a77dceefb53f5c5f60cbc1fef13e21a3"
# Synthetic native-HPX fixture identity; the frozen a073... commit is OpenMP 0.4.
CANDIDATE_COMMIT = "c" * 40
NATIVE_COMMIT = "e" * 40
SYSTEM_ALLOCATOR_IDENTITY = contract.canonical_sha256(
    {
        "schema_version": "nlft-allocator-1",
        "kind": "system",
        "provider": "libc",
        "version": "system-default",
        "library": None,
        "configuration": {},
    }
)


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def provenance_hash(provenance: dict[str, Any]) -> str:
    return contract.canonical_sha256(provenance)


def _build_provenance(task_runtime: str, marker: str) -> dict[str, Any]:
    runtime = None
    if task_runtime == "hpx":
        runtime = {
            "kind": "hpx",
            "name": "HPX",
            "version": "1.11.0",
            "absolute_path": "/opt/hpx/lib/libhpx.so.1.11.0",
            "sha256": "9" * 64,
        }
    result = {
        "host": {
            "cpu_model": "Unit Test CPU",
            "cpu_arch": "arm64",
            "logical_cores": 11,
            "os_name": "macOS",
            "os_version": "26.0",
            "kernel_version": "25.0.0",
        },
        "compiler": {
            "id": "AppleClang",
            "version": "18.0.0",
            "target": "arm64-apple-darwin",
            "c_executable": "/opt/homebrew/opt/llvm/bin/clang",
            "cxx_executable": "/opt/homebrew/opt/llvm/bin/clang++",
        },
        "build": {
            "build_type": "Release",
            "configure_release_flags": ["-O3", "-DNDEBUG"],
            "release_flags": ["-O3", "-DNDEBUG"],
            "interprocedural_optimization": False,
            "shared_libraries": False,
            "compiler_cache": "none",
            "dependency_set_sha256": marker * 64,
            "cmake_generator": "Ninja",
        },
        "runtime": runtime,
    }

    dependency_payload = {
        "roots": [
            {"id": "dependency_0", "absolute_path": "/nix/store/111-eigen"},
            {"id": "dependency_1", "absolute_path": "/nix/store/222-boost"},
        ],
        "identity_files": [
            {
                "root_id": "dependency_0",
                "path": "include/Eigen/Core",
                "kind": "header",
                "sha256": "1" * 64,
            },
            {
                "root_id": "dependency_1",
                "path": "include/boost/math/constants/constants.hpp",
                "kind": "header",
                "sha256": "2" * 64,
            },
        ],
    }
    result["build"]["dependency_provenance"] = {
        **dependency_payload,
        "canonical_sha256": provenance_hash(dependency_payload),
    }
    result["build"]["dependency_set_sha256"] = provenance_hash(
        dependency_payload
    )
    compiler_inputs = {
        "c": {
            "invoked_path": "/nix/store/333-clang-wrapper/bin/clang",
            "invoked_sha256": "3" * 64,
            "resolved_path": "/nix/store/444-clang/bin/clang",
            "resolved_sha256": "4" * 64,
            "configuration_files": [],
            "support_files": [
                {"absolute_path": "/nix/store/333-clang-wrapper/nix-support/cc-cflags", "sha256": "5" * 64}
            ],
            "support_symlinks": [],
        },
        "cxx": {
            "invoked_path": "/nix/store/333-clang-wrapper/bin/clang++",
            "invoked_sha256": "6" * 64,
            "resolved_path": "/nix/store/444-clang/bin/clang++",
            "resolved_sha256": "7" * 64,
            "configuration_files": [],
            "support_files": [
                {"absolute_path": "/nix/store/333-clang-wrapper/nix-support/cc-cflags", "sha256": "5" * 64}
            ],
            "support_symlinks": [],
        },
    }
    toolchain_environment = {
        "NIX_CFLAGS_COMPILE": "-isystem /nix/store/555-libcxx/include/c++/v1",
        "NIX_LDFLAGS": "-L/nix/store/555-libcxx/lib",
    }
    toolchain_payload = {
        "environment": toolchain_environment,
        "compilers": compiler_inputs,
    }
    result["build"]["toolchain_provenance"] = {
        **toolchain_payload,
        "environment_sha256": provenance_hash(toolchain_environment),
        "canonical_sha256": provenance_hash(toolchain_payload),
    }
    result["build"]["dependency_prefixes"] = [root["absolute_path"] for root in dependency_payload["roots"]]
    return result


def _implementation_records() -> list[dict[str, Any]]:
    serial_scopes = list(contract.SCOPES[:-1])
    correctness = [
        field
        for field in contract.CORRECTNESS_FIELDS
        if field != "solver_response_linf"
    ]
    resource = list(contract.RESOURCE_POLICY_FIELDS)
    return [
        {
            "id": "serial-0.3",
            "label": "pre-HPX baseline sequenced",
            "git_commit": SERIAL_COMMIT,
            "git_dirty": False,
            "project_generation": "0.3",
            "api_generation": "0.3",
            "capabilities": {
                "scope_contract_ids": serial_scopes,
                "executor_kinds": ["sequenced"],
                "fft_backends": ["pocketfft"],
                "evidence": {
                    "correctness": correctness,
                    "resource_policy": resource,
                    "task_policy": [],
                },
            },
        },
        {
            "id": "hpx-0.4",
            "label": "HPX 0.4 candidate",
            "git_commit": CANDIDATE_COMMIT,
            "git_dirty": False,
            "project_generation": "0.4",
            "api_generation": "0.4",
            "capabilities": {
                "scope_contract_ids": serial_scopes,
                "executor_kinds": ["sequenced", "hpx"],
                "fft_backends": ["pocketfft"],
                "evidence": {
                    "correctness": correctness,
                    "resource_policy": resource,
                    "task_policy": [
                        "coefficient_cutoff",
                        "weiss_pointwise_cutoff",
                        "weiss_residual_pair_cutoff",
                    ],
                },
            },
        },
    ]


def generation_capability_fixtures() -> dict[str, dict[str, Any]]:
    """Return the honest frozen-main and native-candidate capability leaves."""

    raw_correctness = [
        field
        for field in contract.CORRECTNESS_FIELDS
        if field != "solver_response_linf"
    ]
    return {
        "main-0.2": {
            "git_commit": MAIN_COMMIT,
            "scope_contract_ids": ["inverse_only", "forward_only"],
            "executor_kinds": ["sequenced"],
            "correctness": raw_correctness,
            "resource_policy": [],
            "task_policy": [],
        },
        "native-current": {
            "git_commit": NATIVE_COMMIT,
            "scope_contract_ids": list(contract.SCOPES),
            "executor_kinds": ["sequenced", "hpx"],
            "correctness": list(contract.CORRECTNESS_FIELDS),
            "resource_policy": list(contract.RESOURCE_POLICY_FIELDS),
            "task_policy": [
                "coefficient_cutoff",
                "weiss_pointwise_cutoff",
                "weiss_residual_pair_cutoff",
            ],
        },
    }


def _build_records() -> list[dict[str, Any]]:
    return [
        {
            "id": "serial-pocketfft",
            "implementation_id": "serial-0.3",
            "fft_backend": "pocketfft",
            "task_runtime": "none",
            "cplusplus": 202302,
            "binary_sha256": "a" * 64,
            "build_stamp_sha256": "b" * 64,
            "instrumentation_kind": "none",
            "instrumentation_identity_sha256": "0" * 64,
            "allocator_identity_sha256": SYSTEM_ALLOCATOR_IDENTITY,
            "provenance": _build_provenance("none", "a"),
        },
        {
            "id": "hpx-pocketfft",
            "implementation_id": "hpx-0.4",
            "fft_backend": "pocketfft",
            "task_runtime": "hpx",
            "cplusplus": 202302,
            "binary_sha256": "c" * 64,
            "build_stamp_sha256": "d" * 64,
            "instrumentation_kind": "none",
            "instrumentation_identity_sha256": "0" * 64,
            "allocator_identity_sha256": SYSTEM_ALLOCATOR_IDENTITY,
            "provenance": _build_provenance("hpx", "c"),
        },
    ]


def _run_records() -> list[dict[str, Any]]:
    records = [
        {
            "id": "serial",
            "build_id": "serial-pocketfft",
            "executor": {
                "kind": "sequenced",
                "hpx_version": None,
                "requested_workers": None,
                "effective_workers": 1,
                "scheduler": None,
                "pool": None,
            },
            "affinity": "cpu-set:0",
        },
        {
            "id": "candidate-1",
            "build_id": "hpx-pocketfft",
            "executor": {
                "kind": "sequenced",
                "hpx_version": None,
                "requested_workers": None,
                "effective_workers": 1,
                "scheduler": None,
                "pool": None,
            },
            "affinity": "cpu-set:0",
        },
        {
            "id": "candidate-4",
            "build_id": "hpx-pocketfft",
            "executor": {
                "kind": "hpx",
                "hpx_version": "1.11.0",
                "requested_workers": 4,
                "effective_workers": 4,
                "scheduler": "local-priority-fifo",
                "pool": "default",
            },
            "affinity": "cpu-set:0-3",
        },
    ]
    for record in records:
        record["record_kinds"] = ["timing"]
        record["environment"] = contract.canonical_run_environment(
            record["executor"]
        )
    return records


def _comparison_records() -> list[dict[str, Any]]:
    return [
        {
            "id": "raw-serial-candidate",
            "reference_run_id": "serial",
            "target_run_id": "candidate-1",
            "scope_contract_ids": ["inverse_only", "forward_only"],
            "comparison_class": "raw_exact_input",
            "semantic_equivalence_class": "nlft-canonical-0.4",
            "require_timed_input_identity": True,
            "require_common_resource_admission": False,
        },
        {
            "id": "certified-serial-candidate",
            "reference_run_id": "serial",
            "target_run_id": "candidate-1",
            "scope_contract_ids": [
                "completion_inverse",
                "validated_roundtrip",
            ],
            "comparison_class": "certified_common_admission",
            "semantic_equivalence_class": "weiss-certified-0.4",
            "require_timed_input_identity": False,
            "require_common_resource_admission": True,
        },
        {
            "id": "raw-hpx-scaling",
            "reference_run_id": "candidate-1",
            "target_run_id": "candidate-4",
            "scope_contract_ids": ["inverse_only", "forward_only"],
            "comparison_class": "raw_exact_input",
            "semantic_equivalence_class": "nlft-canonical-0.4",
            "require_timed_input_identity": True,
            "require_common_resource_admission": False,
        },
        {
            "id": "mathematical-only",
            "reference_run_id": "serial",
            "target_run_id": "candidate-4",
            "scope_contract_ids": ["completion_inverse"],
            "comparison_class": "mathematical_non_gating",
            "semantic_equivalence_class": "mathematical-target-only",
            "require_timed_input_identity": False,
            "require_common_resource_admission": False,
        },
    ]


def _extend_generation_matrix(manifest: dict[str, Any]) -> None:
    capabilities = generation_capability_fixtures()
    manifest["implementations"].extend(
        [
            {
                "id": implementation_id,
                "label": (
                    "raw serial 0.2"
                    if implementation_id == "main-0.2"
                    else "native current candidate"
                ),
                "git_commit": capability["git_commit"],
                "git_dirty": False,
                "project_generation": (
                    "0.2" if implementation_id == "main-0.2" else "0.4"
                ),
                "api_generation": (
                    "0.2" if implementation_id == "main-0.2" else "0.4"
                ),
                "capabilities": {
                    "scope_contract_ids": capability["scope_contract_ids"],
                    "executor_kinds": capability["executor_kinds"],
                    "fft_backends": ["pocketfft"],
                    "evidence": {
                        "correctness": capability["correctness"],
                        "resource_policy": capability["resource_policy"],
                        "task_policy": capability["task_policy"],
                    },
                },
            }
            for implementation_id, capability in capabilities.items()
        ]
    )
    manifest["builds"].extend(
        [
            {
                "id": "main-0.2-pocketfft",
                "implementation_id": "main-0.2",
                "fft_backend": "pocketfft",
                "task_runtime": "none",
                "cplusplus": 202302,
                "binary_sha256": "0" * 64,
                "build_stamp_sha256": "1" * 64,
                "instrumentation_kind": "none",
                "instrumentation_identity_sha256": "0" * 64,
                "allocator_identity_sha256": SYSTEM_ALLOCATOR_IDENTITY,
                "provenance": _build_provenance("none", "0"),
            },
            {
                "id": "native-current-pocketfft",
                "implementation_id": "native-current",
                "fft_backend": "pocketfft",
                "task_runtime": "hpx",
                "cplusplus": 202302,
                "binary_sha256": "e" * 64,
                "build_stamp_sha256": "f" * 64,
                "instrumentation_kind": "none",
                "instrumentation_identity_sha256": "0" * 64,
                "allocator_identity_sha256": SYSTEM_ALLOCATOR_IDENTITY,
                "provenance": _build_provenance("hpx", "e"),
            },
        ]
    )
    added_runs = [
            {
                "id": "main-0.2",
                "build_id": "main-0.2-pocketfft",
                "executor": {
                    "kind": "sequenced",
                    "hpx_version": None,
                    "requested_workers": None,
                    "effective_workers": 1,
                    "scheduler": None,
                    "pool": None,
                },
                "affinity": "cpu-set:0",
            },
            {
                "id": "native-current-1",
                "build_id": "native-current-pocketfft",
                "executor": {
                    "kind": "sequenced",
                    "hpx_version": None,
                    "requested_workers": None,
                    "effective_workers": 1,
                    "scheduler": None,
                    "pool": None,
                },
                "affinity": "cpu-set:0",
            },
        ]
    for run in added_runs:
        run["record_kinds"] = ["timing"]
        run["environment"] = contract.canonical_run_environment(run["executor"])
    manifest["runs"].extend(added_runs)
    manifest["comparisons"].insert(
        3,
        {
            "id": "full-pipeline-candidate",
            "reference_run_id": None,
            "target_run_id": "native-current-1",
            "scope_contract_ids": ["full_pipeline_numerical"],
            "comparison_class": "candidate_only",
            "semantic_equivalence_class": "qsp-production-graph",
            "require_timed_input_identity": False,
            "require_common_resource_admission": False,
        },
    )


def make_fixture(
    root: Path, case_count: int = 3, *, include_generation_matrix: bool = False
) -> tuple[dict[str, Any], list[dict[str, Any]]]:
    cases = [
        {
            "case_id": f"case_{index:03d}",
            "family": "random" if index % 2 == 0 else "filter",
            "source_basis": "Monomial" if index % 3 else "Chebyshev",
            "degree": 10 + index,
            "solver_route": "phases" if index % 2 == 0 else "controls",
        }
        for index in range(case_count)
    ]
    invalid_case_id = cases[-1]["case_id"] if case_count >= 3 else None
    corpus_cases = [
        {
            **{key: case[key] for key in ("case_id", "family", "source_basis", "degree")},
            "sup_norm_estimate": 2.0 if case["case_id"] == invalid_case_id else 0.5,
            "canonical_minimum_order": 0,
            "canonical_coefficients_real": (
                ([2.0] if case["solver_route"] == "phases" else [2.0, 0.0])
                if case["case_id"] == invalid_case_id
                else (
                    [0.2, 0.0, 0.1]
                    if case["solver_route"] == "phases"
                    else [0.2, 0.1]
                )
            ),
            "canonical_coefficients_imag": (
                ([0.0] if case["solver_route"] == "phases" else [0.0, 1.0])
                if case["case_id"] == invalid_case_id
                else (
                    [0.0, 0.0, 0.0]
                    if case["solver_route"] == "phases"
                    else [0.0, 0.1]
                )
            ),
        }
        for case in cases
    ]
    corpus_document = {
        "schema_version": "0.1.0",
        "campaign_profile": "fixture",
        "seed": 1337,
        "generation_timestamp_utc": "2026-08-13T10:00:00Z",
        "cases": corpus_cases,
    }
    corpus_bytes = (
        json.dumps(corpus_document, sort_keys=True, separators=(",", ":")) + "\n"
    ).encode()
    corpus_path = root / "corpus.json"
    corpus_path.write_bytes(corpus_bytes)
    manifest = {
        "schema_version": contract.SCHEMA_VERSION,
        "campaign_id": "unit-test-campaign",
        "input_generator": {
            "implementation_id": "native-input-generator",
            "commit": "e" * 40,
            "tree": "d" * 40,
            "source_inventory_sha256": "c" * 64,
            "build_identity_sha256": "b" * 64,
            "dependency_identity_sha256": "a" * 64,
            "binary_sha256": "9" * 64,
            "stamp_sha256": "8" * 64,
        },
        "corpus": {
            "path": corpus_path.name,
            "sha256": _sha256(corpus_bytes),
            "bytes": len(corpus_bytes),
            "schema_version": "0.1.0",
            "profile": "fixture",
            "seed": 1337,
            "ordered_case_ids_sha256": contract.canonical_sha256(
                [case["case_id"] for case in cases]
            ),
        },
        "mode": "canonical",
        "warmup_count": 1,
        "sample_count": 5,
        "implementations": _implementation_records(),
        "builds": _build_records(),
        "runs": _run_records(),
        "scope_contracts": [
            {"id": scope, **contract.SCOPE_CONTRACTS[scope]}
            for scope in contract.SCOPES
        ],
        "comparisons": _comparison_records(),
        "artifacts": [],
        "measurement_tools": [],
        "rss_plans": [],
        "profile_plans": [],
        "cases": cases,
        "expected_invalid": (
            {invalid_case_id: "analytic_noncontractive"} if invalid_case_id else {}
        ),
    }
    if include_generation_matrix:
        _extend_generation_matrix(manifest)
    rows = [
        make_row(manifest, run, case, scope)
        for run in manifest["runs"]
        for case in cases
        for scope in _implementation_for_run(manifest, run)["capabilities"][
            "scope_contract_ids"
        ]
    ]
    return manifest, rows


def _implementation_for_run(
    manifest: dict[str, Any], run: dict[str, Any]
) -> dict[str, Any]:
    build = next(build for build in manifest["builds"] if build["id"] == run["build_id"])
    return next(
        implementation
        for implementation in manifest["implementations"]
        if implementation["id"] == build["implementation_id"]
    )


def make_row(
    manifest: dict[str, Any],
    run: dict[str, Any],
    case: dict[str, Any],
    scope: str,
    *,
    samples: list[int] | None = None,
    status: str | None = None,
    error_stage: str | None = None,
    error_code: str | None = None,
    forward_reference_role: str = "mathematical_oracle",
) -> dict[str, Any]:
    build = next(build for build in manifest["builds"] if build["id"] == run["build_id"])
    implementation = _implementation_for_run(manifest, run)
    invalid = case["case_id"] in manifest["expected_invalid"] and (
        scope in {"inverse_only", "completion_inverse", "validated_roundtrip"}
        or (scope == "full_pipeline_numerical" and case["solver_route"] == "controls")
    )
    raw_main_input_capability_failure = implementation["id"] == "main-0.2" and invalid
    if status is None:
        status = (
            "unsupported"
            if raw_main_input_capability_failure
            else ("error" if invalid else "ok")
        )
    if status != "ok":
        error_stage = error_stage or (
            "environment"
            if raw_main_input_capability_failure
            else ("admission" if invalid else "environment")
        )
        error_code = error_code or (
            "InputCapabilityUnavailable"
            if raw_main_input_capability_failure
            else ("InvalidPolynomial" if invalid else "EnvironmentFailure")
        )
    samples = samples or [80, 90, 100, 130, 140]
    median, mad = contract.median_and_mad(samples)
    correctness = {field: None for field in contract.CORRECTNESS_FIELDS}
    if status == "ok":
        if scope in {"inverse_only", "completion_inverse", "validated_roundtrip"}:
            correctness.update(
                {
                    "completion_error_l2": 1.0e-12,
                    "inlft_error_l2": 2.0e-12,
                    "inlft_error_linf": 3.0e-12,
                    "gamma_count": case["degree"] + 1,
                }
            )
        if scope == "forward_only":
            correctness.update(
                {
                    "forward_error_linf": 4.0e-12,
                    "forward_reference_role": forward_reference_role,
                    "gamma_count": case["degree"] + 1,
                }
            )
        if scope == "full_pipeline_numerical":
            correctness["gamma_count"] = case["degree"] + 1
            correctness["solver_response_linf"] = 5.0e-12
    task_policy = {field: None for field in contract.TASK_POLICY_FIELDS}
    if implementation["id"] in {"hpx-0.4", "native-current"}:
        task_policy.update(
            {
                "coefficient_cutoff": 2048,
                "weiss_pointwise_cutoff": 16384,
                "weiss_residual_pair_cutoff": 65536,
            }
        )
    resource_policy = {field: None for field in contract.RESOURCE_POLICY_FIELDS}
    completion_scope = scope in {
        "inverse_only",
        "completion_inverse",
        "validated_roundtrip",
        "full_pipeline_numerical",
    }
    supports_resource_policy = bool(
        implementation["capabilities"]["evidence"]["resource_policy"]
    )
    if status == "ok" and completion_scope and supports_resource_policy:
        resource_policy.update(
            {
                "policy_id": (
                    "weiss-v1-independent-stage-caps-tolerance-binary64-"
                    "3d719799812dea11-"
                    "max-iterations-10-grid-1048576-"
                    "workspace-1073741824-work-8589934592"
                ),
                "admitted": True,
                "logical_work": 1024,
                "work_limit": 1 << 33,
                "workspace_limit_bytes": 1 << 30,
            }
        )
    elif (
        invalid
        and completion_scope
        and supports_resource_policy
    ):
        resource_policy.update(
            {
                "policy_id": (
                    "weiss-v1-independent-stage-caps-tolerance-binary64-"
                    "3d719799812dea11-"
                    "max-iterations-10-grid-1048576-"
                    "workspace-1073741824-work-8589934592"
                ),
                "admitted": False,
                "work_limit": 1 << 33,
                "workspace_limit_bytes": 1 << 30,
            }
        )
    timed_input_sha256 = contract.canonical_sha256(
        {"case_id": case["case_id"], "scope_contract_id": scope}
    )
    if status != "ok":
        samples = []
        median = None
        mad = None
    row = {
        "schema_version": contract.SCHEMA_VERSION,
        "record_kind": "timing",
        "implementation_id": implementation["id"],
        "build_id": build["id"],
        "run_id": run["id"],
        "corpus": {
            key: manifest["corpus"][key]
            for key in contract._ROW_CORPUS_KEYS
        },
        "case_id": case["case_id"],
        "family": case["family"],
        "source_basis": case["source_basis"],
        "degree": case["degree"],
        "scope": scope,
        "scope_contract_id": scope,
        "timed_input_sha256": timed_input_sha256,
        "mode": "canonical",
        "status": status,
        "error_stage": error_stage,
        "error_code": error_code,
        "duration_ns": median,
        "median_ns": median,
        "mad_ns": mad,
        "warmup_count": manifest["warmup_count"],
        "sample_count": manifest["sample_count"],
        "duration_samples_ns": samples,
        "executor": run["executor"].copy(),
        "task_policy": task_policy,
        "resource_policy": resource_policy,
        "correctness": correctness,
        "unavailable_evidence": [],
        "provenance_sha256": contract.canonical_sha256(
            {"implementation": implementation, "build": build, "run": run}
        ),
        "build_stamp_sha256": build["build_stamp_sha256"],
        "timestamp_utc": "2026-08-13T12:00:00Z",
    }
    row["unavailable_evidence"] = contract.missing_evidence_paths(row)
    return row


def write_campaign(
    root: Path, manifest: dict[str, Any], rows: list[dict[str, Any]]
) -> tuple[Path, Path]:
    manifest_path = root / "manifest.json"
    results_path = root / "results.jsonl"
    manifest_path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    results_path.write_text("".join(json.dumps(row, sort_keys=True) + "\n" for row in rows))
    return manifest_path, results_path


def load_fixture_campaign(
    manifest_path: str | Path,
    results_path: str | Path,
    *,
    allow_partial: bool = False,
) -> contract.Campaign:
    return contract.load_campaign(
        manifest_path, results_path, allow_partial=allow_partial
    )
