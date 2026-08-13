#!/usr/bin/env python3
"""Run one validated NLFT campaign configuration from a schema-0.2 manifest."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import shlex
from typing import Any

import campaign_validation as contract


HARNESS_SOURCES = (
    "nlft_bench_harness.cpp",
    "nlft_bench_campaign.hpp",
    "nlft_bench_io.hpp",
    "nlft_bench_models.hpp",
)
ADAPTER_CMAKE = Path("benchmarks/baseline_adapter/CMakeLists.txt.in")


class CampaignRunError(RuntimeError):
    """The executable or source state disagrees with the campaign manifest."""


@dataclass(frozen=True)
class RunContext:
    manifest_path: Path
    manifest: dict[str, Any]
    configuration: dict[str, Any]
    corpus_path: Path
    harness: Path
    output: Path
    environment: dict[str, str]


@dataclass(frozen=True)
class BuildContext:
    manifest_path: Path
    manifest: dict[str, Any]
    configuration: dict[str, Any]
    implementation_source: Path
    method_source: Path


def _canonical_sha256(value: Any) -> str:
    encoded = json.dumps(value, sort_keys=True, separators=(",", ":")).encode()
    return hashlib.sha256(encoded).hexdigest()


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    try:
        with path.open("rb") as source:
            for block in iter(lambda: source.read(1024 * 1024), b""):
                digest.update(block)
    except OSError as error:
        raise CampaignRunError(f"cannot hash {path}: {error}") from error
    return digest.hexdigest()


def materialize_baseline_adapter(
    method_source: str | Path, destination: str | Path
) -> Path:
    """Copy the hash-pinned standalone CMake template into a temporary project."""

    method_root = Path(method_source).resolve()
    output_directory = Path(destination).resolve()
    template = method_root / ADAPTER_CMAKE
    try:
        content = template.read_bytes()
        output_directory.mkdir(parents=True, exist_ok=False)
        cmake_file = output_directory / "CMakeLists.txt"
        cmake_file.write_bytes(content)
    except OSError as error:
        raise CampaignRunError(f"cannot materialize baseline adapter: {error}") from error
    return cmake_file


def build_baseline_adapter_configure_command(
    *,
    adapter_source: Path,
    build_directory: Path,
    install_prefix: Path,
    method_source: Path,
    provenance: dict[str, Any],
) -> list[str]:
    """Return the pinned configure command for the standalone 0.3 adapter."""

    compiler = provenance["compiler"]
    build = provenance["build"]
    return [
        "cmake",
        "-S",
        str(adapter_source),
        "-B",
        str(build_directory),
        "-G",
        build["cmake_generator"],
        "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_C_COMPILER={compiler['c_executable']}",
        f"-DCMAKE_CXX_COMPILER={compiler['cxx_executable']}",
        f"-DCMAKE_TOOLCHAIN_FILE={build['vcpkg_toolchain_file']}",
        f"-DVCPKG_INSTALLED_DIR={build['vcpkg_installed_dir']}",
        f"-DVCPKG_TARGET_TRIPLET={build['vcpkg_target_triplet']}",
        f"-DVCPKG_MANIFEST_DIR={build['dependency_manifest_dir']}",
        f"-DCMAKE_PREFIX_PATH={install_prefix}",
        f"-Dquest_qsvt_DIR={install_prefix / 'lib/cmake/quest_qsvt'}",
        "-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=TRUE",
        f"-DQUEST_QSVT_BENCH_SOURCE_DIR={method_source}",
    ]


def build_candidate_configure_command(
    *,
    implementation_source: Path,
    build_directory: Path,
    provenance: dict[str, Any],
) -> list[str]:
    """Return the pinned configure command for one candidate build route."""

    compiler = provenance["compiler"]
    build = provenance["build"]
    disable_openmp = "TRUE" if not build["openmp_enabled"] else "FALSE"
    return [
        "cmake",
        "-S",
        str(implementation_source),
        "-B",
        str(build_directory),
        "-G",
        build["cmake_generator"],
        "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_C_COMPILER={compiler['c_executable']}",
        f"-DCMAKE_CXX_COMPILER={compiler['cxx_executable']}",
        f"-DCMAKE_TOOLCHAIN_FILE={build['vcpkg_toolchain_file']}",
        f"-DVCPKG_INSTALLED_DIR={build['vcpkg_installed_dir']}",
        f"-DVCPKG_TARGET_TRIPLET={build['vcpkg_target_triplet']}",
        f"-DVCPKG_MANIFEST_DIR={build['dependency_manifest_dir']}",
        f"-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP={disable_openmp}",
        "-DBUILD_TESTING=ON",
        "-Dquest_qsvt_ENABLE_QUEST=OFF",
    ]


def verify_compile_flags(
    candidate_command: str,
    baseline_command: str,
    recorded_common_flags: list[str],
) -> tuple[str, ...]:
    """Verify both harness translation units use every recorded common flag."""

    commands = {
        "candidate": set(shlex.split(candidate_command)),
        "baseline": set(shlex.split(baseline_command)),
    }
    for label, tokens in commands.items():
        missing = [flag for flag in recorded_common_flags if flag not in tokens]
        if missing:
            raise CampaignRunError(
                f"{label} harness compile command misses recorded flags: "
                + ", ".join(missing)
            )
    return tuple(recorded_common_flags)


def source_bundle_sha256(source_directory: str | Path) -> str:
    """Hash the ordered relative names and bytes of the shared harness sources."""

    root = Path(source_directory)
    digest = hashlib.sha256()
    for relative_name in HARNESS_SOURCES:
        path = root / relative_name
        try:
            content = path.read_bytes()
        except OSError as error:
            raise CampaignRunError(f"cannot read harness source {path}: {error}") from error
        digest.update(relative_name.encode())
        digest.update(b"\0")
        digest.update(content)
    return digest.hexdigest()


def _load_object(path: Path, label: str) -> dict[str, Any]:
    try:
        value = json.loads(path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise CampaignRunError(f"cannot read {label} {path}: {error}") from error
    if not isinstance(value, dict):
        raise CampaignRunError(f"{label} must be a JSON object")
    return value


def _exact_keys(value: dict[str, Any], expected: set[str], label: str) -> None:
    actual = set(value)
    if actual != expected:
        missing = sorted(expected - actual)
        extra = sorted(actual - expected)
        raise CampaignRunError(f"{label} keys differ: missing={missing} extra={extra}")


def materialize_manifest(
    *,
    corpus_path: str | Path,
    corpus_record_path: str,
    context_path: str | Path,
    method_source: str | Path,
    output: str | Path,
) -> dict[str, Any]:
    """Create the exact seven-configuration manifest from corpus and provenance."""

    corpus_file = Path(corpus_path).resolve()
    context_file = Path(context_path).resolve()
    method_root = Path(method_source).resolve()
    context = _load_object(context_file, "provenance context")
    context_keys = {
        "schema_version",
        "campaign_id",
        "candidate_commit",
        "openmp_runtime",
        "host",
        "compiler",
        "build_common",
        "timing_scopes",
        "tolerances",
    }
    _exact_keys(context, context_keys, "provenance context")
    if context["schema_version"] != "0.1.0":
        raise CampaignRunError("provenance context schema_version must be 0.1.0")

    candidate_commit = context["candidate_commit"]
    _require_clean_commit(method_root, candidate_commit, "method harness")
    corpus_document = _load_object(corpus_file, "corpus")
    required_corpus_keys = {
        "schema_version",
        "campaign_profile",
        "seed",
        "generation_timestamp_utc",
        "cases",
    }
    _exact_keys(corpus_document, required_corpus_keys, "corpus")
    cases = corpus_document["cases"]
    if not isinstance(cases, list) or len(cases) != contract.FULL_CASE_COUNT:
        raise CampaignRunError(
            f"campaign corpus must contain exactly {contract.FULL_CASE_COUNT} cases"
        )
    case_metadata: list[dict[str, Any]] = []
    expected_invalid: dict[str, str] = {}
    for index, case in enumerate(cases):
        if not isinstance(case, dict):
            raise CampaignRunError(f"corpus case {index} must be an object")
        try:
            metadata = {key: case[key] for key in contract._CASE_KEYS}
            sup_norm = case["sup_norm_estimate"]
        except KeyError as error:
            raise CampaignRunError(f"corpus case {index} misses {error.args[0]}") from error
        case_metadata.append(metadata)
        if not isinstance(sup_norm, (int, float)) or isinstance(sup_norm, bool):
            raise CampaignRunError(f"corpus case {index} sup_norm_estimate is invalid")
        if sup_norm > 1.0:
            expected_invalid[metadata["case_id"]] = "noncontractive"

    corpus_bytes = corpus_file.stat().st_size
    corpus_hash = _sha256_file(corpus_file)
    corpus = {
        "path": corpus_record_path,
        "sha256": corpus_hash,
        "bytes": corpus_bytes,
        "schema_version": corpus_document["schema_version"],
        "profile": corpus_document["campaign_profile"],
        "seed": corpus_document["seed"],
    }
    harness_hash = source_bundle_sha256(method_root)
    adapter_hash = _sha256_file(method_root / ADAPTER_CMAKE)
    timing_scopes = context["timing_scopes"]
    tolerances = context["tolerances"]
    method = {
        "corpus_sha256": corpus_hash,
        "harness_source_sha256": harness_hash,
        "baseline_adapter_cmake_sha256": adapter_hash,
        "timing_scopes": timing_scopes,
        "timing_scopes_sha256": _canonical_sha256(timing_scopes),
        "tolerances": tolerances,
        "tolerances_sha256": _canonical_sha256(tolerances),
    }

    configurations = []
    for config_id, available, requested in contract.CONFIGURATIONS:
        enabled = available and requested is not None
        build = {
            **context["build_common"],
            "openmp_enabled": enabled,
            "openmp_cmake_flag": (
                "CMAKE_DISABLE_FIND_PACKAGE_OpenMP=OFF"
                if enabled
                else "CMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON"
            ),
        }
        provenance = {
            "host": context["host"],
            "compiler": context["compiler"],
            "build": build,
            "runtime": {
                "openmp_runtime": context["openmp_runtime"] if enabled else None,
                "omp_dynamic": "FALSE",
                "omp_num_threads": requested,
            },
            "method": method,
        }
        commit = contract.BASELINE_COMMIT if config_id == "baseline" else candidate_commit
        configurations.append(
            {
                "id": config_id,
                "run_id": f"{context['campaign_id']}-{config_id}",
                "implementation": {
                    "label": config_id,
                    "git_commit": commit,
                    "git_dirty": False,
                },
                "openmp_available": available,
                "requested_threads": requested,
                "provenance": provenance,
                "provenance_sha256": _canonical_sha256(provenance),
            }
        )

    manifest = {
        "schema_version": contract.SCHEMA_VERSION,
        "campaign_id": context["campaign_id"],
        "corpus": corpus,
        "source_commits": {
            "baseline": contract.BASELINE_COMMIT,
            "candidate": candidate_commit,
        },
        "openmp_runtime": context["openmp_runtime"],
        "scopes": list(contract.SCOPES),
        "mode": "canonical",
        "warmup_count": 1,
        "sample_count": 5,
        "configurations": configurations,
        "cases": case_metadata,
        "expected_invalid": expected_invalid,
    }
    destination = Path(output).resolve()
    destination.parent.mkdir(parents=True, exist_ok=True)
    try:
        validated = contract._validate_manifest(manifest, destination)
    except contract.ValidationError as error:
        raise CampaignRunError(f"materialized manifest is invalid: {error}") from error
    encoded = json.dumps(validated, indent=2, sort_keys=True) + "\n"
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
        raise CampaignRunError(f"cannot publish manifest {destination}: {error}") from error
    return validated


def _git(source: Path, *arguments: str) -> str:
    try:
        completed = subprocess.run(
            ["git", "-C", str(source), *arguments],
            check=True,
            capture_output=True,
            text=True,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        detail = getattr(error, "stderr", "") or str(error)
        raise CampaignRunError(f"cannot inspect Git source {source}: {detail.strip()}") from error
    return completed.stdout.strip()


def _require_clean_commit(source: Path, expected_commit: str, label: str) -> None:
    actual = _git(source, "rev-parse", "HEAD")
    if actual != expected_commit:
        raise CampaignRunError(
            f"{label} commit mismatch: manifest={expected_commit} actual={actual}"
        )
    if _git(source, "status", "--porcelain", "--untracked-files=all"):
        raise CampaignRunError(f"{label} source is dirty: {source}")


def _load_validated_manifest(path: str | Path) -> tuple[Path, dict[str, Any]]:
    manifest_file = Path(path).resolve()
    try:
        document = json.loads(manifest_file.read_text())
        return manifest_file, contract._validate_manifest(document, manifest_file)
    except (OSError, json.JSONDecodeError, contract.ValidationError) as error:
        raise CampaignRunError(f"invalid campaign manifest: {error}") from error


def load_build_context(
    *,
    manifest_path: str | Path,
    configuration_id: str,
    implementation_source: str | Path,
    method_source: str | Path,
) -> BuildContext:
    """Validate source and method state before creating a build directory."""

    manifest_file, manifest = _load_validated_manifest(manifest_path)
    configurations = {item["id"]: item for item in manifest["configurations"]}
    if configuration_id not in configurations:
        raise CampaignRunError(f"unknown campaign configuration: {configuration_id}")
    configuration = configurations[configuration_id]
    implementation_root = Path(implementation_source).resolve()
    method_root = Path(method_source).resolve()
    _require_clean_commit(
        implementation_root,
        configuration["implementation"]["git_commit"],
        "implementation",
    )
    _require_clean_commit(
        method_root, manifest["source_commits"]["candidate"], "method harness"
    )
    method = configuration["provenance"]["method"]
    if source_bundle_sha256(method_root) != method["harness_source_sha256"]:
        raise CampaignRunError("shared harness source hash disagrees with manifest")
    if _sha256_file(method_root / ADAPTER_CMAKE) != method[
        "baseline_adapter_cmake_sha256"
    ]:
        raise CampaignRunError("baseline adapter CMake hash disagrees with manifest")
    return BuildContext(
        manifest_path=manifest_file,
        manifest=manifest,
        configuration=configuration,
        implementation_source=implementation_root,
        method_source=method_root,
    )


def build_configuration_commands(
    context: BuildContext,
    *,
    build_directory: str | Path,
    adapter_source: str | Path | None = None,
    baseline_install_prefix: str | Path | None = None,
) -> tuple[list[str], list[str]]:
    """Build configure and serialized compile commands from manifest provenance."""

    build_root = Path(build_directory).resolve()
    configuration_id = context.configuration["id"]
    provenance = context.configuration["provenance"]
    if configuration_id == "baseline":
        if adapter_source is None or baseline_install_prefix is None:
            raise CampaignRunError(
                "baseline builds require adapter source and install prefix"
            )
        configure = build_baseline_adapter_configure_command(
            adapter_source=Path(adapter_source).resolve(),
            build_directory=build_root,
            install_prefix=Path(baseline_install_prefix).resolve(),
            method_source=context.method_source,
            provenance=provenance,
        )
        target = "nlft_bench_harness_0_3"
    else:
        configure = build_candidate_configure_command(
            implementation_source=context.implementation_source,
            build_directory=build_root,
            provenance=provenance,
        )
        target = "nlft_bench_harness"
    build = [
        "cmake",
        "--build",
        str(build_root),
        "--target",
        target,
        "--parallel",
        "1",
    ]
    return configure, build


def configure_build(
    context: BuildContext,
    *,
    build_directory: str | Path,
    adapter_source: str | Path | None = None,
    baseline_install_prefix: str | Path | None = None,
    dry_run: bool = False,
) -> int:
    """Configure and compile exactly one manifest configuration."""

    if context.configuration["id"] == "baseline" and not dry_run:
        if adapter_source is None:
            raise CampaignRunError("baseline builds require --adapter-source")
        materialize_baseline_adapter(context.method_source, adapter_source)
    configure, build = build_configuration_commands(
        context,
        build_directory=build_directory,
        adapter_source=adapter_source,
        baseline_install_prefix=baseline_install_prefix,
    )
    if dry_run:
        print(" ".join(configure))
        print(" ".join(build))
        return 0
    configured = subprocess.run(configure, check=False)
    if configured.returncode != 0:
        return configured.returncode
    return subprocess.run(build, check=False).returncode


def load_run_context(
    *,
    manifest_path: str | Path,
    configuration_id: str,
    implementation_source: str | Path,
    method_source: str | Path,
    harness: str | Path,
    output: str | Path,
) -> RunContext:
    build_context = load_build_context(
        manifest_path=manifest_path,
        configuration_id=configuration_id,
        implementation_source=implementation_source,
        method_source=method_source,
    )
    manifest_file = build_context.manifest_path
    manifest = build_context.manifest
    configuration = build_context.configuration

    executable = Path(harness).resolve()
    if not executable.is_file() or not os.access(executable, os.X_OK):
        raise CampaignRunError(f"harness is not executable: {executable}")
    corpus_path = Path(manifest["corpus"]["path"])
    if not corpus_path.is_absolute():
        corpus_path = manifest_file.parent / corpus_path

    environment = os.environ.copy()
    environment["OMP_DYNAMIC"] = "FALSE"
    requested = configuration["requested_threads"]
    if requested is None:
        environment.pop("OMP_NUM_THREADS", None)
    else:
        environment["OMP_NUM_THREADS"] = str(requested)

    return RunContext(
        manifest_path=manifest_file,
        manifest=manifest,
        configuration=configuration,
        corpus_path=corpus_path.resolve(),
        harness=executable,
        output=Path(output).resolve(),
        environment=environment,
    )


def build_harness_command(
    context: RunContext,
    *,
    case_id: str | None = None,
    scope: str | None = None,
    dry_run: bool = False,
) -> list[str]:
    configuration = context.configuration
    manifest = context.manifest
    command = [
        str(context.harness),
        "--corpus",
        str(context.corpus_path),
        "--corpus-record-path",
        manifest["corpus"]["path"],
        "--output",
        str(context.output),
        "--run-id",
        configuration["run_id"],
        "--implementation",
        configuration["id"],
        "--git-commit",
        configuration["implementation"]["git_commit"],
        "--provenance-sha256",
        configuration["provenance_sha256"],
        "--corpus-sha256",
        manifest["corpus"]["sha256"],
    ]
    requested = configuration["requested_threads"]
    if requested is not None:
        command.extend(["--requested-threads", str(requested)])
    if case_id is not None:
        command.extend(["--case-id", case_id])
    if scope is not None:
        command.extend(["--scope", scope])
    if dry_run:
        command.append("--dry-run")
    return command


def _existing_keys(context: RunContext) -> set[tuple[str, str, str]]:
    if not context.output.exists():
        return set()
    try:
        campaign = contract.load_campaign(
            context.manifest_path, context.output, allow_partial=True
        )
    except contract.ValidationError as error:
        raise CampaignRunError(f"existing output is invalid: {error}") from error
    return {
        (row["implementation"]["label"], row["case_id"], row["scope"])
        for row in campaign.rows
    }


def run_configuration(
    context: RunContext,
    *,
    case_id: str | None = None,
    scope: str | None = None,
    dry_run: bool = False,
) -> int:
    command = build_harness_command(
        context, case_id=case_id, scope=scope, dry_run=dry_run
    )
    if dry_run:
        print(" ".join(command))
        return subprocess.run(command, env=context.environment, check=False).returncode

    existing = _existing_keys(context)
    selected_cases = (
        [case_id]
        if case_id is not None
        else [item["case_id"] for item in context.manifest["cases"]]
    )
    selected_scopes = [scope] if scope is not None else list(contract.SCOPES)
    requested_keys = {
        (context.configuration["id"], selected_case, selected_scope)
        for selected_case in selected_cases
        for selected_scope in selected_scopes
    }
    duplicate = sorted(existing & requested_keys)
    if duplicate:
        raise CampaignRunError(f"output already contains {len(duplicate)} selected rows")

    completed = subprocess.run(command, env=context.environment, check=False)
    if completed.returncode != 0:
        return completed.returncode
    try:
        contract.load_campaign(context.manifest_path, context.output, allow_partial=True)
    except contract.ValidationError as error:
        raise CampaignRunError(f"harness output failed validation: {error}") from error
    return 0


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="operation", required=True)
    materialize = subparsers.add_parser(
        "materialize", help="derive and validate a complete campaign manifest"
    )
    materialize.add_argument("--corpus", type=Path, required=True)
    materialize.add_argument("--corpus-record-path", required=True)
    materialize.add_argument("--context", type=Path, required=True)
    materialize.add_argument("--method-source", type=Path, required=True)
    materialize.add_argument("--output", type=Path, required=True)

    configure = subparsers.add_parser(
        "configure", help="configure and build one manifest-pinned harness"
    )
    configure.add_argument("--manifest", type=Path, required=True)
    configure.add_argument("--configuration", required=True)
    configure.add_argument("--implementation-source", type=Path, required=True)
    configure.add_argument("--method-source", type=Path, required=True)
    configure.add_argument("--build-dir", type=Path, required=True)
    configure.add_argument("--adapter-source", type=Path)
    configure.add_argument("--baseline-install-prefix", type=Path)
    configure.add_argument("--dry-run", action="store_true")

    run = subparsers.add_parser(
        "run", help="execute one manifest configuration into one JSONL"
    )
    run.add_argument("--manifest", type=Path, required=True)
    run.add_argument("--configuration", required=True)
    run.add_argument("--implementation-source", type=Path, required=True)
    run.add_argument("--method-source", type=Path, required=True)
    run.add_argument("--harness", type=Path, required=True)
    run.add_argument("--output", type=Path, required=True)
    run.add_argument("--case-id")
    run.add_argument("--scope", choices=contract.SCOPES)
    run.add_argument("--dry-run", action="store_true")
    return parser


def main(argv: list[str] | None = None) -> int:
    arguments = _parser().parse_args(argv)
    try:
        if arguments.operation == "materialize":
            materialize_manifest(
                corpus_path=arguments.corpus,
                corpus_record_path=arguments.corpus_record_path,
                context_path=arguments.context,
                method_source=arguments.method_source,
                output=arguments.output,
            )
            return 0
        if arguments.operation == "configure":
            context = load_build_context(
                manifest_path=arguments.manifest,
                configuration_id=arguments.configuration,
                implementation_source=arguments.implementation_source,
                method_source=arguments.method_source,
            )
            return configure_build(
                context,
                build_directory=arguments.build_dir,
                adapter_source=arguments.adapter_source,
                baseline_install_prefix=arguments.baseline_install_prefix,
                dry_run=arguments.dry_run,
            )
        context = load_run_context(
            manifest_path=arguments.manifest,
            configuration_id=arguments.configuration,
            implementation_source=arguments.implementation_source,
            method_source=arguments.method_source,
            harness=arguments.harness,
            output=arguments.output,
        )
        return run_configuration(
            context,
            case_id=arguments.case_id,
            scope=arguments.scope,
            dry_run=arguments.dry_run,
        )
    except CampaignRunError as error:
        print(f"campaign runner: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
