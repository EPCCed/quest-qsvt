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

BASELINE_COMMIT = "37b5f974a77dceefb53f5c5f60cbc1fef13e21a3"
CANDIDATE_COMMIT = "2" * 40
OPENMP_RUNTIME = {
    "name": "libomp",
    "version": "20.1.0",
    "absolute_path": "/opt/openmp/lib/libomp.so.5",
    "sha256": "9" * 64,
}


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def provenance_hash(provenance: dict[str, Any]) -> str:
    encoded = json.dumps(provenance, sort_keys=True, separators=(",", ":")).encode()
    return _sha256(encoded)


def fixture_corpus_contract(manifest: dict[str, Any]) -> dict[str, Any]:
    """Return the explicit non-production corpus contract for a test fixture."""

    corpus = manifest["corpus"]
    return {
        key: corpus[key]
        for key in (
            "path",
            "sha256",
            "bytes",
            "schema_version",
            "profile",
            "seed",
            "ordered_case_ids_sha256",
        )
    } | {"case_count": len(manifest["cases"])}


def validate_fixture_manifest(
    manifest: dict[str, Any], manifest_path: Path
) -> dict[str, Any]:
    """Validate a synthetic manifest without weakening the production contract."""

    import campaign_validation as contract

    return contract._validate_manifest(
        manifest,
        manifest_path,
        expected_corpus=fixture_corpus_contract(manifest),
        expected_snapshot=manifest["corpus"]["snapshot"],
    )


def load_fixture_campaign(
    manifest_path: str | Path,
    results_path: str | Path,
    *,
    allow_partial: bool = False,
    compile_contract_index_path: str | Path | None = None,
):
    """Load a synthetic campaign through the explicit fixture-only seam."""

    import campaign_validation as contract

    manifest_file = Path(manifest_path)
    manifest = json.loads(manifest_file.read_text())
    expected_build_stamps: dict[str, str] | None = None
    if compile_contract_index_path is None:
        expected_build_stamps = {
            configuration_id: "b" * 64
            for configuration_id, _, _ in CONFIGURATIONS
        }
        seen: set[str] = set()
        try:
            for line in Path(results_path).read_text().splitlines():
                row = json.loads(line)
                configuration_id = row.get("implementation", {}).get("label")
                build_stamp = row.get("build_stamp_sha256")
                if (
                    configuration_id in expected_build_stamps
                    and configuration_id not in seen
                    and isinstance(build_stamp, str)
                ):
                    expected_build_stamps[configuration_id] = build_stamp
                    seen.add(configuration_id)
        except (AttributeError, json.JSONDecodeError, OSError):
            pass
    return contract.load_campaign(
        manifest_file,
        results_path,
        allow_partial=allow_partial,
        compile_contract_index_path=compile_contract_index_path,
        _expected_corpus=fixture_corpus_contract(manifest),
        _expected_snapshot=manifest["corpus"]["snapshot"],
        _expected_build_stamps=expected_build_stamps,
    )


def write_compile_contract_index(
    root: Path,
    manifest_path: Path,
    build_stamps: dict[str, str] | None = None,
) -> Path:
    """Write the strict preflight-index shape used by campaign fixtures."""

    configured = {
        configuration_id: "b" * 64
        for configuration_id, _, _ in CONFIGURATIONS
    }
    if build_stamps is not None:
        configured.update(build_stamps)
    index = {
        "schema_version": "0.1.0",
        "manifest_sha256": _sha256(manifest_path.read_bytes()),
        "normalized_contract_sha256": "a" * 64,
        "build_stamps": {
            configuration_id: {
                "stamp": {
                    "absolute_path": str((root / f"{configuration_id}.json").resolve()),
                    "sha256": configured[configuration_id],
                },
                "build_directory": str(
                    (root / "builds" / configuration_id).resolve()
                ),
                "executable": str(
                    (root / "executables" / configuration_id).resolve()
                ),
                "baseline_install_prefix": (
                    str((root / "baseline-install").resolve())
                    if configuration_id == "baseline"
                    else None
                ),
            }
            for configuration_id, _, _ in CONFIGURATIONS
        },
    }
    path = root / "compile-contract-index.json"
    path.write_text(json.dumps(index, indent=2, sort_keys=True) + "\n")
    return path


def make_fixture(
    root: Path, case_count: int = 62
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
            **case,
            "sup_norm_estimate": 2.0 if case["case_id"] == invalid_case_id else 0.5,
            "canonical_minimum_order": 0,
            "canonical_coefficients_real": (
                [0.2, 0.0, 0.1]
                if case["solver_route"] == "phases"
                else [0.2, 0.1]
            ),
            "canonical_coefficients_imag": (
                [0.0, 0.0, 0.0]
                if case["solver_route"] == "phases"
                else [0.0, 0.1]
            ),
        }
        for case in cases
    ]
    corpus_document = {
        "schema_version": "0.1.0",
        "campaign_profile": "full",
        "seed": 1337,
        "generation_timestamp_utc": "2026-08-13T10:00:00Z",
        "cases": corpus_cases,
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
        "schema_version": "0.1.0",
        "profile": "full",
        "seed": 1337,
        "ordered_case_ids_sha256": _sha256(
            json.dumps(
                [case["case_id"] for case in cases], separators=(",", ":")
            ).encode()
        ),
        "snapshot": {
            "repository_root": str(root.resolve()),
            "git_commit": "9" * 40,
            "repository_dirty": True,
            "repository_status": [
                {
                    "status": "untracked",
                    "path": corpus_path.name,
                    "sha256": _sha256(corpus_bytes),
                    "bytes": len(corpus_bytes),
                },
            ],
            "input_files_dirty": False,
            "access_mode": "read_only",
            "tracked_reference_files": [
                {"path": "cpp_results.jsonl", "sha256": "c" * 64, "bytes": 1},
                {"path": "python_results.jsonl", "sha256": "d" * 64, "bytes": 1},
            ],
            "untracked_corpus": {
                "path": corpus_path.name,
                "sha256": _sha256(corpus_bytes),
                "bytes": len(corpus_bytes),
                "git_tracked": False,
            },
        },
    }
    configurations = []
    for index, (config_id, available, requested) in enumerate(CONFIGURATIONS):
        enabled = config_id.startswith("candidate_openmp_") and requested is not None
        timing_scopes = {
            "inverse_only": "inverse NLFT only; Weiss setup is outside the timer",
            "completion_inverse": "Weiss completion plus inverse NLFT",
            "validated_roundtrip": (
                "completion, inverse, forward reconstruction, and validation"
            ),
            "solver": "public phase/control synthesis",
        }
        tolerances = {
            "completion_error_l2": 1.0e-8,
            "inlft_error_l2": 1.0e-8,
            "inlft_error_linf": 1.0e-8,
            "solver_response_linf": 5.0e-8,
        }
        provenance = {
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
                "cmake_generator": "Ninja",
                "dependency_prefixes": [
                    "/nix/store/111-eigen",
                    "/nix/store/222-boost",
                ],
                "dependency_provenance": {},
                "toolchain_provenance": {},
                "openmp_enabled": enabled,
                "openmp_cmake_flag": (
                    "CMAKE_DISABLE_FIND_PACKAGE_OpenMP=OFF"
                    if enabled
                    else "CMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON"
                ),
            },
            "runtime": {
                "openmp_runtime": OPENMP_RUNTIME.copy() if enabled else None,
                "omp_dynamic": "FALSE",
                "omp_num_threads": requested,
            },
            "method": {
                "corpus_sha256": corpus["sha256"],
                "harness_source_sha256": "d" * 64,
                "baseline_adapter_cmake_sha256": "e" * 64,
                "baseline_build_overlay": {
                    "base_commit": BASELINE_COMMIT,
                    "patch_path": "benchmarks/baseline_overlay/CPM.cmake",
                    "patch_sha256": "f" * 64,
                    "allowed_modified_paths": ["cmake/CPM.cmake"],
                },
                "timing_scopes": timing_scopes,
                "timing_scopes_sha256": provenance_hash(timing_scopes),
                "tolerances": tolerances,
                "tolerances_sha256": provenance_hash(tolerances),
            },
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
        provenance["build"]["dependency_provenance"] = {
            **dependency_payload,
            "canonical_sha256": provenance_hash(dependency_payload),
        }
        provenance["build"]["dependency_set_sha256"] = provenance_hash(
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
        provenance["build"]["toolchain_provenance"] = {
            **toolchain_payload,
            "environment_sha256": provenance_hash(toolchain_environment),
            "canonical_sha256": provenance_hash(toolchain_payload),
        }
        configurations.append(
            {
                "id": config_id,
                "run_id": f"run-{config_id}",
                "implementation": {
                    "label": config_id,
                    "git_commit": (
                        BASELINE_COMMIT if index == 0 else CANDIDATE_COMMIT
                    ),
                    "git_dirty": False,
                },
                "openmp_available": available,
                "requested_threads": requested,
                "provenance": provenance,
                "provenance_sha256": provenance_hash(provenance),
            }
        )

    manifest = {
        "schema_version": "0.4.0",
        "campaign_id": "unit-test-campaign",
        "corpus": corpus,
        "source_commits": {
            "baseline": BASELINE_COMMIT,
            "candidate": CANDIDATE_COMMIT,
        },
        "openmp_runtime": OPENMP_RUNTIME.copy(),
        "scopes": SCOPES,
        "mode": "canonical",
        "warmup_count": 1,
        "sample_count": 5,
        "configurations": configurations,
        "cases": cases,
        "expected_invalid": (
            {invalid_case_id: "analytic_noncontractive"}
            if invalid_case_id
            else {}
        ),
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
    status: str | None = None,
    error_stage: str | None = None,
    metrics: dict[str, Any] | None = None,
) -> dict[str, Any]:
    expects_admission_error = case["case_id"] in manifest["expected_invalid"] and (
        scope != "solver" or case["solver_route"] == "controls"
    )
    if status is None:
        status = "error" if expects_admission_error else "ok"
        if status == "error":
            error_stage = "admission"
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
            "solver_response_linf": 4.0e-12 if scope == "solver" else None,
        }
    if status != "ok":
        samples = []
        median = None
        mad = None
        metrics = None
        error_stage = error_stage or "admission"

    requested = config["requested_threads"]
    effective = requested if requested is not None else 1
    candidate_cutoffs = config["id"] != "baseline"
    phases = {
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
            (
                "phase_synthesis"
                if case["solver_route"] == "phases"
                else "control_synthesis"
            ),
        ],
    }[scope]
    return {
        "schema_version": "0.4.0",
        "run_id": config["run_id"],
        "implementation": config["implementation"],
        "corpus": {
            key: manifest["corpus"][key]
            for key in (
                "path",
                "sha256",
                "bytes",
                "schema_version",
                "profile",
                "seed",
            )
        },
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
            "task_cutoff_coefficients": 2048 if candidate_cutoffs else None,
            "weiss_pointwise_cutoff": 16384 if candidate_cutoffs else None,
            "weiss_residual_pair_cutoff": 65536 if candidate_cutoffs else None,
            "phases": phases,
        },
        "metrics": metrics,
        "provenance_sha256": config["provenance_sha256"],
        "build_stamp_sha256": "b" * 64,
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
