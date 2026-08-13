#!/usr/bin/env python3
"""Run one validated NLFT campaign configuration from a schema-0.2 manifest."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import shlex
from typing import Any, Callable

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
    build_directory: Path
    baseline_install_prefix: Path | None
    build_stamp: Path
    build_stamp_sha256: str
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


def build_identity_sha256(
    manifest: dict[str, Any], configuration: dict[str, Any]
) -> str:
    """Bind a compiled harness to one complete manifest configuration."""

    identity = {
        "schema_version": manifest["schema_version"],
        "campaign_id": manifest["campaign_id"],
        "configuration": configuration,
        "source_commits": manifest["source_commits"],
        "method": configuration["provenance"]["method"],
    }
    return _canonical_sha256(identity)


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    try:
        with path.open("rb") as source:
            for block in iter(lambda: source.read(1024 * 1024), b""):
                digest.update(block)
    except OSError as error:
        raise CampaignRunError(f"cannot hash {path}: {error}") from error
    return digest.hexdigest()


def _sha256_tree(path: Path) -> str:
    digest = hashlib.sha256()
    try:
        files = sorted(item for item in path.rglob("*") if item.is_file())
        if not files:
            raise CampaignRunError(f"package directory is empty: {path}")
        for item in files:
            relative = item.relative_to(path).as_posix()
            digest.update(relative.encode())
            digest.update(b"\0")
            digest.update(item.read_bytes())
    except OSError as error:
        raise CampaignRunError(f"cannot hash package directory {path}: {error}") from error
    return digest.hexdigest()


def _sha256_paths(paths: list[Path]) -> str:
    digest = hashlib.sha256()
    for path in sorted(item.resolve() for item in paths):
        if not path.is_file():
            raise CampaignRunError(f"package identity file is missing: {path}")
        digest.update(str(path).encode())
        digest.update(b"\0")
        digest.update(path.read_bytes())
    return digest.hexdigest()


def _atomic_write_text(destination: Path, content: str) -> None:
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
            temporary.write(content)
            temporary.flush()
            os.fsync(temporary.fileno())
        os.replace(temporary_name, destination)
        directory = os.open(destination.parent, os.O_RDONLY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
    except OSError as error:
        if temporary_name is not None:
            Path(temporary_name).unlink(missing_ok=True)
        raise CampaignRunError(f"cannot publish {destination}: {error}") from error


_SEMANTIC_FLAG_PREFIXES = (
    "-O",
    "-std=",
    "-mmacosx-version-min=",
    "-g",
    "-f",
    "-m",
    "-stdlib=",
    "-nostdinc",
    "-pthread",
    "-pipe",
)
_NON_SEMANTIC_FLAG_PREFIXES = (
    "-fcolor-diagnostics",
    "-fno-color-diagnostics",
    "-fdiagnostics-",
    "-fansi-escape-codes",
)


def _semantic_flags(argv: list[str]) -> list[str]:
    flags: list[str] = []
    index = 1
    while index < len(argv):
        token = argv[index]
        if token.startswith(_NON_SEMANTIC_FLAG_PREFIXES):
            index += 1
            continue
        if token in {
            "-arch",
            "-target",
            "--target",
            "-isysroot",
            "--sysroot",
            "-resource-dir",
            "-B",
            "-mllvm",
            "-Xclang",
            "-Xpreprocessor",
        }:
            if index + 1 >= len(argv):
                raise CampaignRunError(f"compile flag {token} has no value")
            flags.extend([token, argv[index + 1]])
            index += 2
            continue
        if token in {"-U", "-D"}:
            if index + 1 >= len(argv):
                raise CampaignRunError(f"compile flag {token} has no value")
            if argv[index + 1] == "NDEBUG":
                flags.extend([token, argv[index + 1]])
            index += 2
            continue
        if token == "-DNDEBUG" or token == "-UNDEBUG" or token.startswith(
            _SEMANTIC_FLAG_PREFIXES
        ):
            flags.append(token)
        index += 1
    return flags


def validate_compile_argv(
    argv: list[str],
    *,
    expected_release_flags: list[str],
    expected_compiler: Path,
    openmp_enabled: bool,
) -> dict[str, Any]:
    """Reject any compile command whose effective semantics drift."""

    if not argv:
        raise CampaignRunError("compile command is empty")
    observed_compiler = Path(argv[0]).resolve()
    expected_compiler = expected_compiler.resolve()
    if observed_compiler != expected_compiler:
        raise CampaignRunError(
            f"compiler mismatch: expected={expected_compiler} actual={observed_compiler}"
        )
    semantic = _semantic_flags(argv)
    openmp_indexes = {
        index
        for index, item in enumerate(semantic)
        if item.startswith("-fopenmp")
    }
    openmp_indexes.update(
        index - 1
        for index in tuple(openmp_indexes)
        if index > 0 and semantic[index - 1] == "-Xpreprocessor"
    )
    openmp_flags = [
        item for index, item in enumerate(semantic) if index in openmp_indexes
    ]
    release = [item for index, item in enumerate(semantic) if index not in openmp_indexes]
    if release != expected_release_flags:
        raise CampaignRunError(
            f"effective Release flags disagree: expected={expected_release_flags} "
            f"actual={release}"
        )
    if openmp_enabled:
        if openmp_flags not in (["-fopenmp"], ["-fopenmp=libomp"], ["-Xpreprocessor", "-fopenmp"]):
            raise CampaignRunError("OpenMP build requires one supported compile-flag group")
    elif openmp_flags:
        raise CampaignRunError("OpenMP-off build contains an OpenMP compile flag")
    return {
        "argv_sha256": _canonical_sha256(argv),
        "semantic_flags": semantic,
        "effective_release_flags": release,
        "openmp_flags": openmp_flags,
    }


def _run_build_description(executable: Path) -> dict[str, Any]:
    try:
        completed = subprocess.run(
            [str(executable), "--describe-build"],
            check=True,
            capture_output=True,
            text=True,
        )
        value = json.loads(completed.stdout)
    except (OSError, subprocess.CalledProcessError, json.JSONDecodeError) as error:
        raise CampaignRunError(f"cannot describe build {executable}: {error}") from error
    if not isinstance(value, dict):
        raise CampaignRunError("described build must be a JSON object")
    return value


def inspect_openmp_linkage(executable: Path) -> Path | None:
    """Discover a linked OpenMP runtime on Darwin; fail closed elsewhere."""

    if sys.platform != "darwin":
        raise CampaignRunError("OpenMP linkage inspection is unsupported on this host")
    try:
        completed = subprocess.run(
            ["otool", "-L", str(executable)],
            check=True,
            capture_output=True,
            text=True,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect OpenMP linkage: {error}") from error
    matches = []
    for line in completed.stdout.splitlines()[1:]:
        candidate = line.strip().split(" ", maxsplit=1)[0]
        if "libomp" in candidate:
            matches.append(candidate)
    if not matches:
        return None
    if len(matches) != 1 or matches[0].startswith("@"):
        raise CampaignRunError("OpenMP linkage is ambiguous or unresolved")
    return Path(matches[0]).resolve()


def _file_records(paths: list[Path], label: str) -> list[dict[str, str]]:
    records = []
    for path in paths:
        resolved = path.resolve()
        if not resolved.is_file():
            raise CampaignRunError(f"{label} file is missing: {resolved}")
        records.append({"absolute_path": str(resolved), "sha256": _sha256_file(resolved)})
    return records


def expected_build_description(
    *, configuration_id: str, build_identity: str, openmp_enabled: bool
) -> dict[str, Any]:
    return {
        "schema_version": "0.1.0",
        "build_identity_sha256": build_identity,
        "api_generation": "0.3" if configuration_id == "baseline" else "0.4",
        "project_version": "0.3.0" if configuration_id == "baseline" else "0.4.0",
        "openmp_compiled": openmp_enabled,
        "uses_openmp": openmp_enabled,
        "cutoffs": (
            None
            if configuration_id == "baseline"
            else {
                "nlft_coefficients": 2048,
                "weiss_pointwise": 16384,
                "weiss_residual_pairs": 65536,
            }
        ),
    }


def publish_build_stamp(
    *,
    destination: str | Path,
    configuration_id: str,
    manifest_sha256: str,
    build_identity_sha256: str,
    implementation_commit: str,
    method_commit: str,
    harness_source_sha256: str,
    executable: str | Path,
    build_directory: str | Path,
    baseline_install_prefix: str | Path | None,
    expected_release_flags: list[str],
    openmp_enabled: bool,
    compiler: str | Path,
    c_compiler: str | Path,
    expected_compiler_identity: dict[str, str],
    compiler_identity_inspector: Callable[[Path], dict[str, str]] = (
        lambda compiler: _compiler_identity(compiler)
    ),
    compiler_configuration_discoverer: Callable[[Path], list[Path]] = (
        lambda compiler: _compiler_configuration_files(compiler)
    ),
    dependency_status: str | Path,
    expected_dependency_sha256: str,
    linkage_inspector: Callable[[Path], Path | None] = inspect_openmp_linkage,
    description_runner: Callable[[Path], dict[str, Any]] = _run_build_description,
) -> dict[str, Any]:
    """Publish an external, non-self-referential identity stamp."""

    binary = Path(executable).resolve()
    compiler_path = Path(compiler).resolve()
    c_compiler_path = Path(c_compiler).resolve()
    dependency_path = Path(dependency_status).resolve()
    build_root = Path(build_directory).resolve()
    install_root = (
        Path(baseline_install_prefix).resolve()
        if baseline_install_prefix is not None
        else build_root.parent / f"{build_root.name}-install"
    )
    source_build = build_root.parent / f"{build_root.name}-source"
    package_path = install_root if configuration_id == "baseline" else build_root
    if not binary.is_file():
        raise CampaignRunError(f"executable is missing: {binary}")
    if build_identity_sha256 == "0" * 64:
        raise CampaignRunError("zero build identity is forbidden for campaign evidence")
    compile_argv = _harness_compile_argv(build_root)
    compile_record = validate_compile_argv(
        compile_argv,
        expected_release_flags=expected_release_flags,
        expected_compiler=compiler_path,
        openmp_enabled=openmp_enabled,
    )
    actual_dependency = _sha256_file(dependency_path)
    if actual_dependency != expected_dependency_sha256:
        raise CampaignRunError(
            "dependency status disagrees with manifest: "
            f"expected={expected_dependency_sha256} actual={actual_dependency}"
        )
    description = description_runner(binary)
    linked = linkage_inspector(binary)
    expected_openmp = openmp_enabled
    expected_description = expected_build_description(
        configuration_id=configuration_id,
        build_identity=build_identity_sha256,
        openmp_enabled=expected_openmp,
    )
    for key, expected in expected_description.items():
        if description.get(key) != expected:
            raise CampaignRunError(
                f"described build {key} mismatch: expected={expected!r} "
                f"actual={description.get(key)!r}"
            )
    if expected_openmp != (linked is not None):
        raise CampaignRunError("OpenMP linkage disagrees with compiled route")
    compiler_files = _file_records(
        compiler_configuration_discoverer(compiler_path),
        "compiler configuration",
    )
    toolchain = {
        "c": _compiler_record(
            c_compiler_path,
            expected_compiler_identity,
            compiler_identity_inspector,
        ),
        "cxx": _compiler_record(
            compiler_path,
            expected_compiler_identity,
            compiler_identity_inspector,
        ),
    }
    package_identity = _package_identity(
        configuration_id, build_root, source_build, install_root
    )
    record = {
        "schema_version": "0.1.0",
        "configuration_id": configuration_id,
        "manifest_sha256": manifest_sha256,
        "build_identity_sha256": build_identity_sha256,
        "implementation_commit": implementation_commit,
        "method_commit": method_commit,
        "harness_source_sha256": harness_source_sha256,
        "executable": {
            "absolute_path": str(binary),
            "sha256": _sha256_file(binary),
        },
        "toolchain": toolchain,
        "compile": {
            "compiler_realpath": str(compiler_path),
            "compiler_sha256": _sha256_file(compiler_path),
            "compiler_configuration_files": compiler_files,
            **compile_record,
        },
        "dependency": {
            "status_path": str(dependency_path),
            "sha256": actual_dependency,
        },
        "package": {
            "root": str(package_path),
            "identity_files": [label for label, _ in package_identity],
            "sha256": _identity_sha256(package_identity),
        },
        "link": (
            None
            if linked is None
            else {
                "openmp_runtime": str(linked.resolve()),
                "sha256": _sha256_file(linked.resolve()),
            }
        ),
        "describe": description,
    }
    _atomic_write_text(
        Path(destination).resolve(),
        json.dumps(record, indent=2, sort_keys=True) + "\n",
    )
    return record


def verify_build_stamp(
    stamp_path: str | Path,
    *,
    configuration_id: str,
    executable: str | Path,
    compiler: str | Path,
    c_compiler: str | Path,
    expected_compiler_identity: dict[str, str],
    compiler_identity_inspector: Callable[[Path], dict[str, str]],
    compiler_configuration_discoverer: Callable[[Path], list[Path]],
    build_directory: str | Path,
    baseline_install_prefix: str | Path | None,
    dependency_status: str | Path,
    manifest_sha256: str,
    build_identity_sha256: str,
    expected_release_flags: list[str],
    openmp_enabled: bool,
    linkage_inspector: Callable[[Path], Path | None] = inspect_openmp_linkage,
    description_runner: Callable[[Path], dict[str, Any]] = _run_build_description,
) -> dict[str, Any]:
    """Recompute every mutable stamp input before campaign execution."""

    stamp = _load_object(Path(stamp_path).resolve(), "build stamp")
    if stamp.get("configuration_id") != configuration_id:
        raise CampaignRunError("configuration disagrees with build stamp")
    if stamp.get("manifest_sha256") != manifest_sha256:
        raise CampaignRunError("manifest disagrees with build stamp")
    if stamp.get("build_identity_sha256") != build_identity_sha256:
        raise CampaignRunError("build identity disagrees with build stamp")
    binary = Path(executable).resolve()
    if stamp.get("executable") != {
        "absolute_path": str(binary),
        "sha256": _sha256_file(binary),
    }:
        raise CampaignRunError("executable disagrees with build stamp")
    compiler_path = Path(compiler).resolve()
    c_compiler_path = Path(c_compiler).resolve()
    expected_toolchain = {
        "c": _compiler_record(
            c_compiler_path,
            expected_compiler_identity,
            compiler_identity_inspector,
        ),
        "cxx": _compiler_record(
            compiler_path,
            expected_compiler_identity,
            compiler_identity_inspector,
        ),
    }
    if stamp.get("toolchain") != expected_toolchain:
        raise CampaignRunError("compiler toolchain disagrees with build stamp")
    compile_record = stamp.get("compile", {})
    if compile_record.get("compiler_realpath") != str(compiler_path) or compile_record.get(
        "compiler_sha256"
    ) != _sha256_file(compiler_path):
        raise CampaignRunError("compiler disagrees with build stamp")
    current_configs = _file_records(
        compiler_configuration_discoverer(compiler_path),
        "compiler configuration",
    )
    if compile_record.get("compiler_configuration_files") != current_configs:
        raise CampaignRunError("compiler configuration disagrees with build stamp")
    dependency_path = Path(dependency_status).resolve()
    if stamp.get("dependency") != {
        "status_path": str(dependency_path),
        "sha256": _sha256_file(dependency_path),
    }:
        raise CampaignRunError("dependency disagrees with build stamp")
    current_compile = validate_compile_argv(
        _harness_compile_argv(Path(build_directory).resolve()),
        expected_release_flags=expected_release_flags,
        expected_compiler=compiler_path,
        openmp_enabled=openmp_enabled,
    )
    for key in (
        "argv_sha256",
        "semantic_flags",
        "effective_release_flags",
        "openmp_flags",
    ):
        if compile_record.get(key) != current_compile[key]:
            raise CampaignRunError("compile command disagrees with build stamp")
    build_root = Path(build_directory).resolve()
    install_root = (
        Path(baseline_install_prefix).resolve()
        if baseline_install_prefix is not None
        else build_root.parent / f"{build_root.name}-install"
    )
    source_build = build_root.parent / f"{build_root.name}-source"
    package_identity = _package_identity(
        configuration_id, build_root, source_build, install_root
    )
    package_path = install_root if configuration_id == "baseline" else build_root
    expected_package = {
        "root": str(package_path),
        "identity_files": [label for label, _ in package_identity],
        "sha256": _identity_sha256(package_identity),
    }
    if stamp.get("package") != expected_package:
        raise CampaignRunError("package disagrees with build stamp")
    linked = linkage_inspector(binary)
    current_link = (
        None
        if linked is None
        else {
            "openmp_runtime": str(linked.resolve()),
            "sha256": _sha256_file(linked.resolve()),
        }
    )
    if stamp.get("link") != current_link:
        raise CampaignRunError("OpenMP linkage disagrees with build stamp")
    if stamp.get("describe") != description_runner(binary):
        raise CampaignRunError("described build disagrees with build stamp")
    return stamp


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
    build_identity: str,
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
        f"-DQUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256={build_identity}",
        "-DCMAKE_DISABLE_FIND_PACKAGE_MPI=TRUE",
        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
        f"-DCMAKE_C_FLAGS_RELEASE={' '.join(build['configure_release_flags'])}",
        f"-DCMAKE_CXX_FLAGS_RELEASE={' '.join(build['configure_release_flags'])}",
    ]


def build_candidate_configure_command(
    *,
    implementation_source: Path,
    build_directory: Path,
    provenance: dict[str, Any],
    build_identity: str,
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
        f"-DQUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256={build_identity}",
        f"-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP={disable_openmp}",
        "-DCMAKE_DISABLE_FIND_PACKAGE_MPI=TRUE",
        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
        "-DBUILD_TESTING=ON",
        "-Dquest_qsvt_ENABLE_QUEST=OFF",
        "-Dquest_qsvt_ENABLE_DOCS=OFF",
        "-Dquest_qsvt_ENABLE_IO_TESTS=OFF",
        "-Dquest_qsvt_ENABLE_BENCHMARKS=OFF",
        "-Dquest_qsvt_ENABLE_MPI_TESTS=OFF",
        "-Dquest_qsvt_ENABLE_IPO=OFF",
        "-Dquest_qsvt_ENABLE_CACHE=OFF",
        f"-DCMAKE_C_FLAGS_RELEASE={' '.join(build['configure_release_flags'])}",
        f"-DCMAKE_CXX_FLAGS_RELEASE={' '.join(build['configure_release_flags'])}",
    ]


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
    if tolerances.get("solver_response_linf") != 5.0e-8:
        raise CampaignRunError(
            "solver_response_linf tolerance must equal the empirical 5e-8 control bound"
        )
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
) -> tuple[list[str], ...]:
    """Build configure and serialized compile commands from manifest provenance."""

    build_root = Path(build_directory).resolve()
    configuration_id = context.configuration["id"]
    provenance = context.configuration["provenance"]
    identity = build_identity_sha256(context.manifest, context.configuration)
    if configuration_id == "baseline":
        adapter_root = (
            Path(adapter_source).resolve()
            if adapter_source is not None
            else build_root.parent / f"{build_root.name}-adapter-source"
        )
        install_root = (
            Path(baseline_install_prefix).resolve()
            if baseline_install_prefix is not None
            else build_root.parent / f"{build_root.name}-install"
        )
        source_build = build_root.parent / f"{build_root.name}-source"
        source_configure = build_candidate_configure_command(
            implementation_source=context.implementation_source,
            build_directory=source_build,
            provenance=provenance,
            build_identity=identity,
        )
        source_configure = [
            item
            for item in source_configure
            if item
            not in {
                "-DBUILD_TESTING=ON",
                "-Dquest_qsvt_ENABLE_INSTALL=OFF",
            }
        ]
        source_configure.extend(
            [
                "-DBUILD_TESTING=OFF",
                "-Dquest_qsvt_ENABLE_INSTALL=ON",
                f"-DCMAKE_INSTALL_PREFIX={install_root}",
            ]
        )
        source_install = [
            "cmake",
            "--build",
            str(source_build),
            "--target",
            "install",
            "--parallel",
            "1",
        ]
        configure = build_baseline_adapter_configure_command(
            adapter_source=adapter_root,
            build_directory=build_root,
            install_prefix=install_root,
            method_source=context.method_source,
            provenance=provenance,
            build_identity=identity,
        )
        target = "nlft_bench_harness_0_3"
    else:
        configure = build_candidate_configure_command(
            implementation_source=context.implementation_source,
            build_directory=build_root,
            provenance=provenance,
            build_identity=identity,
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
    if configuration_id == "baseline":
        return source_configure, source_install, configure, build
    return configure, build


def require_fresh_baseline_directories(
    *,
    build_directory: str | Path,
    adapter_source: str | Path,
    install_prefix: str | Path,
    source_build: str | Path | None = None,
) -> None:
    """Reject reuse of any baseline evidence directory."""

    for label, value in (
        ("baseline build", build_directory),
        ("baseline adapter", adapter_source),
        ("baseline install", install_prefix),
        *((("baseline source build", source_build),) if source_build is not None else ()),
    ):
        path = Path(value).resolve()
        if path.exists():
            try:
                occupied = path.is_file() or next(path.iterdir(), None) is not None
            except OSError as error:
                raise CampaignRunError(f"cannot inspect {label} directory: {error}") from error
            if occupied:
                raise CampaignRunError(f"{label} directory must be fresh: {path}")


def _dependency_status(configuration: dict[str, Any]) -> Path:
    return (
        Path(configuration["provenance"]["build"]["vcpkg_installed_dir"])
        / "vcpkg"
        / "status"
    ).resolve()


def _verify_dependency_status(configuration: dict[str, Any]) -> Path:
    status = _dependency_status(configuration)
    expected = configuration["provenance"]["build"]["dependency_set_sha256"]
    actual = _sha256_file(status)
    if actual != expected:
        raise CampaignRunError(
            f"dependency status mismatch: expected={expected} actual={actual}"
        )
    return status


def _compiler_configuration_files(compiler: Path) -> list[Path]:
    try:
        completed = subprocess.run(
            [str(compiler), "-###", "-x", "c++", "-c", "/dev/null"],
            check=True,
            capture_output=True,
            text=True,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect compiler configuration: {error}") from error
    prefix = "Configuration file: "
    files = [
        Path(line[len(prefix) :]).resolve()
        for line in completed.stderr.splitlines()
        if line.startswith(prefix)
    ]
    return [Path(item["absolute_path"]) for item in _file_records(files, "compiler configuration")]


def _compiler_identity(compiler: Path) -> dict[str, str]:
    try:
        version = subprocess.run(
            [str(compiler), "--version"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.splitlines()[0]
        target = subprocess.run(
            [str(compiler), "-dumpmachine"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()
    except (OSError, subprocess.CalledProcessError, IndexError) as error:
        raise CampaignRunError(f"cannot inspect compiler identity: {error}") from error
    lowered = version.lower()
    compiler_id = (
        "AppleClang"
        if "apple clang" in lowered
        else "Clang"
        if "clang" in lowered
        else "GNU"
        if "gcc" in lowered or "g++" in lowered
        else ""
    )
    match = re.search(r"(?:version\s+|\)\s+)(\d+\.\d+(?:\.\d+)?)", version)
    if not compiler_id or match is None or not target:
        raise CampaignRunError(f"unrecognized compiler identity: {version}")
    return {"id": compiler_id, "version": match.group(1), "target": target}


def _compiler_record(
    compiler: Path,
    expected: dict[str, str],
    inspector: Callable[[Path], dict[str, str]],
) -> dict[str, Any]:
    resolved = compiler.resolve()
    if not resolved.is_file():
        raise CampaignRunError(f"compiler is missing: {resolved}")
    actual = inspector(resolved)
    if actual != expected:
        raise CampaignRunError(
            f"compiler identity mismatch: expected={expected} actual={actual}"
        )
    return {
        "absolute_path": str(resolved),
        "sha256": _sha256_file(resolved),
        "identity": actual,
    }


def _harness_compile_argv(build_directory: Path) -> list[str]:
    commands_path = build_directory / "compile_commands.json"
    try:
        entries = json.loads(commands_path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise CampaignRunError(f"cannot read compile commands: {error}") from error
    matches = [
        entry
        for entry in entries
        if Path(entry.get("file", "")).name == "nlft_bench_harness.cpp"
    ]
    if len(matches) != 1:
        raise CampaignRunError(
            f"expected exactly one harness compile command, found {len(matches)}"
        )
    entry = matches[0]
    if "arguments" in entry:
        return list(entry["arguments"])
    try:
        return shlex.split(entry["command"])
    except (KeyError, ValueError) as error:
        raise CampaignRunError(f"invalid harness compile command: {error}") from error


def _package_identity(
    configuration_id: str,
    build_root: Path,
    source_build: Path,
    install_root: Path,
) -> list[tuple[str, Path]]:
    if configuration_id == "baseline":
        installed = sorted(item for item in install_root.rglob("*") if item.is_file())
        return [
            *[
                (f"install/{item.relative_to(install_root).as_posix()}", item)
                for item in installed
            ],
            ("source-build/CMakeCache.txt", source_build / "CMakeCache.txt"),
            (
                "source-build/compile_commands.json",
                source_build / "compile_commands.json",
            ),
            ("adapter-build/CMakeCache.txt", build_root / "CMakeCache.txt"),
            (
                "adapter-build/compile_commands.json",
                build_root / "compile_commands.json",
            ),
        ]
    return [
        ("build/CMakeCache.txt", build_root / "CMakeCache.txt"),
        ("build/compile_commands.json", build_root / "compile_commands.json"),
        ("build/quest_qsvtConfig.cmake", build_root / "quest_qsvtConfig.cmake"),
        (
            "build/quest_qsvtConfigVersion.cmake",
            build_root / "quest_qsvtConfigVersion.cmake",
        ),
    ]


def _identity_sha256(identity: list[tuple[str, Path]]) -> str:
    digest = hashlib.sha256()
    labels: set[str] = set()
    for label, path in sorted(identity, key=lambda item: item[0]):
        pure = Path(label)
        if pure.is_absolute() or ".." in pure.parts or label in labels:
            raise CampaignRunError(f"invalid package identity label: {label}")
        labels.add(label)
        if not path.is_file():
            raise CampaignRunError(f"package identity file is missing: {path}")
        digest.update(label.encode())
        digest.update(b"\0")
        digest.update(path.read_bytes())
    if not labels:
        raise CampaignRunError("package identity is empty")
    return digest.hexdigest()


def configure_build(
    context: BuildContext,
    *,
    build_directory: str | Path,
    adapter_source: str | Path | None = None,
    baseline_install_prefix: str | Path | None = None,
    build_stamp: str | Path | None = None,
    dry_run: bool = False,
) -> int:
    """Configure and compile exactly one manifest configuration."""

    build_root = Path(build_directory).resolve()
    configuration_id = context.configuration["id"]
    adapter_root = (
        Path(adapter_source).resolve()
        if adapter_source is not None
        else build_root.parent / f"{build_root.name}-adapter-source"
    )
    install_root = (
        Path(baseline_install_prefix).resolve()
        if baseline_install_prefix is not None
        else build_root.parent / f"{build_root.name}-install"
    )
    source_build = build_root.parent / f"{build_root.name}-source"
    commands = build_configuration_commands(
        context,
        build_directory=build_root,
        adapter_source=adapter_root,
        baseline_install_prefix=install_root,
    )
    if dry_run:
        for command in commands:
            print(" ".join(command))
        return 0
    if build_stamp is None:
        raise CampaignRunError("configure requires --build-stamp")
    _verify_dependency_status(context.configuration)
    if configuration_id == "baseline":
        require_fresh_baseline_directories(
            build_directory=build_root,
            adapter_source=adapter_root,
            install_prefix=install_root,
            source_build=source_build,
        )
        materialize_baseline_adapter(context.method_source, adapter_root)
    for command in commands:
        completed = subprocess.run(command, check=False)
        if completed.returncode != 0:
            return completed.returncode
        _verify_dependency_status(context.configuration)
    _require_clean_commit(
        context.implementation_source,
        context.configuration["implementation"]["git_commit"],
        "implementation",
    )
    _require_clean_commit(
        context.method_source,
        context.manifest["source_commits"]["candidate"],
        "method harness",
    )
    executable = (
        build_root / "nlft_bench_harness_0_3"
        if configuration_id == "baseline"
        else build_root / "test" / "qsp_tools" / "nlft_bench_harness"
    )
    compiler = Path(
        context.configuration["provenance"]["compiler"]["cxx_executable"]
    ).resolve()
    c_compiler = Path(
        context.configuration["provenance"]["compiler"]["c_executable"]
    ).resolve()
    compiler_identity = {
        key: context.configuration["provenance"]["compiler"][key]
        for key in ("id", "version", "target")
    }
    release_flags = context.configuration["provenance"]["build"]["release_flags"]
    openmp_enabled = context.configuration["provenance"]["build"]["openmp_enabled"]
    publish_build_stamp(
        destination=build_stamp,
        configuration_id=configuration_id,
        manifest_sha256=_sha256_file(context.manifest_path),
        build_identity_sha256=build_identity_sha256(
            context.manifest, context.configuration
        ),
        implementation_commit=context.configuration["implementation"]["git_commit"],
        method_commit=context.manifest["source_commits"]["candidate"],
        harness_source_sha256=context.configuration["provenance"]["method"][
            "harness_source_sha256"
        ],
        executable=executable,
        build_directory=build_root,
        baseline_install_prefix=(
            install_root if configuration_id == "baseline" else None
        ),
        expected_release_flags=release_flags,
        openmp_enabled=openmp_enabled,
        compiler=compiler,
        c_compiler=c_compiler,
        expected_compiler_identity=compiler_identity,
        dependency_status=_dependency_status(context.configuration),
        expected_dependency_sha256=context.configuration["provenance"]["build"][
            "dependency_set_sha256"
        ],
    )
    return 0


def load_run_context(
    *,
    manifest_path: str | Path,
    configuration_id: str,
    implementation_source: str | Path,
    method_source: str | Path,
    harness: str | Path,
    build_directory: str | Path,
    baseline_install_prefix: str | Path | None,
    build_stamp: str | Path,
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

    build_root = Path(build_directory).resolve()
    install_root = (
        Path(baseline_install_prefix).resolve()
        if baseline_install_prefix is not None
        else build_root.parent / f"{build_root.name}-install"
    )
    executable = Path(harness).resolve()
    expected_executable = (
        build_root / "nlft_bench_harness_0_3"
        if configuration_id == "baseline"
        else build_root / "test" / "qsp_tools" / "nlft_bench_harness"
    ).resolve()
    if executable != expected_executable:
        raise CampaignRunError(
            f"harness path disagrees with build directory: {executable}"
        )
    if not executable.is_file() or not os.access(executable, os.X_OK):
        raise CampaignRunError(f"harness is not executable: {executable}")
    stamp_path = Path(build_stamp).resolve()
    compiler = Path(configuration["provenance"]["compiler"]["cxx_executable"])
    c_compiler = Path(configuration["provenance"]["compiler"]["c_executable"])
    compiler_identity = {
        key: configuration["provenance"]["compiler"][key]
        for key in ("id", "version", "target")
    }
    dependency_status = _dependency_status(configuration)
    manifest_sha = _sha256_file(manifest_file)
    identity = build_identity_sha256(manifest, configuration)
    verify_build_stamp(
        stamp_path,
        configuration_id=configuration_id,
        executable=executable,
        compiler=compiler,
        c_compiler=c_compiler,
        expected_compiler_identity=compiler_identity,
        compiler_identity_inspector=_compiler_identity,
        compiler_configuration_discoverer=_compiler_configuration_files,
        build_directory=build_root,
        baseline_install_prefix=(install_root if configuration_id == "baseline" else None),
        dependency_status=dependency_status,
        manifest_sha256=manifest_sha,
        build_identity_sha256=identity,
        expected_release_flags=configuration["provenance"]["build"]["release_flags"],
        openmp_enabled=configuration["provenance"]["build"]["openmp_enabled"],
    )
    _verify_dependency_status(configuration)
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
        build_directory=build_root,
        baseline_install_prefix=(install_root if configuration_id == "baseline" else None),
        build_stamp=stamp_path,
        build_stamp_sha256=_sha256_file(stamp_path),
        output=Path(output).resolve(),
        environment=environment,
    )


def build_harness_command(
    context: RunContext,
    *,
    case_id: str | None = None,
    scope: str | None = None,
    output: str | Path | None = None,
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
        str(Path(output).resolve() if output is not None else context.output),
        "--run-id",
        configuration["run_id"],
        "--implementation",
        configuration["id"],
        "--git-commit",
        configuration["implementation"]["git_commit"],
        "--provenance-sha256",
        configuration["provenance_sha256"],
        "--build-stamp-sha256",
        context.build_stamp_sha256,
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
    selected = [
        row
        for row in campaign.rows
        if row["implementation"]["label"] == context.configuration["id"]
    ]
    if any(row["build_stamp_sha256"] != context.build_stamp_sha256 for row in selected):
        raise CampaignRunError("existing output uses a different build stamp")
    return {
        (row["implementation"]["label"], row["case_id"], row["scope"])
        for row in campaign.rows
    }


def missing_result_keys(
    manifest: dict[str, Any],
    *,
    configuration_id: str,
    existing: set[tuple[str, str, str]],
    case_id: str | None = None,
    scope: str | None = None,
) -> list[tuple[str, str, str]]:
    """Return missing selected keys in canonical corpus/scope order."""

    known_cases = {item["case_id"] for item in manifest["cases"]}
    if case_id is not None and case_id not in known_cases:
        raise CampaignRunError(f"unknown case_id: {case_id}")
    if scope is not None and scope not in contract.SCOPES:
        raise CampaignRunError(f"unknown scope: {scope}")
    selected_cases = [
        item["case_id"]
        for item in manifest["cases"]
        if case_id is None or item["case_id"] == case_id
    ]
    selected_scopes = [item for item in contract.SCOPES if scope is None or item == scope]
    return [
        (configuration_id, selected_case, selected_scope)
        for selected_case in selected_cases
        for selected_scope in selected_scopes
        if (configuration_id, selected_case, selected_scope) not in existing
    ]


def merge_result_delta(
    *,
    manifest_path: str | Path,
    output: str | Path,
    delta: str | Path,
    expected_key: tuple[str, str, str],
    expected_build_stamp_sha256: str,
) -> None:
    """Atomically append one validated unique campaign row."""

    manifest_file = Path(manifest_path).resolve()
    destination = Path(output).resolve()
    delta_path = Path(delta).resolve()
    try:
        delta_campaign = contract.load_campaign(
            manifest_file, delta_path, allow_partial=True
        )
    except contract.ValidationError as error:
        raise CampaignRunError(f"result delta is invalid: {error}") from error
    if len(delta_campaign.rows) != 1:
        raise CampaignRunError("result delta must contain exactly one row")
    row = delta_campaign.rows[0]
    actual_key = (row["implementation"]["label"], row["case_id"], row["scope"])
    if actual_key != expected_key:
        raise CampaignRunError(
            f"result delta key mismatch: expected={expected_key} actual={actual_key}"
        )
    if row["build_stamp_sha256"] != expected_build_stamp_sha256:
        raise CampaignRunError("result delta build stamp mismatch")
    existing_bytes = destination.read_bytes() if destination.exists() else b""
    delta_bytes = delta_path.read_bytes()
    separator = b"\n" if existing_bytes and not existing_bytes.endswith(b"\n") else b""
    merged = existing_bytes + separator + delta_bytes
    temporary_name: str | None = None
    try:
        destination.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(
            mode="wb",
            dir=destination.parent,
            prefix=f".{destination.name}.",
            suffix=".tmp",
            delete=False,
        ) as temporary:
            temporary_name = temporary.name
            temporary.write(merged)
            temporary.flush()
            os.fsync(temporary.fileno())
        try:
            contract.load_campaign(manifest_file, temporary_name, allow_partial=True)
        except contract.ValidationError as error:
            raise CampaignRunError(f"merged output is invalid: {error}") from error
        os.replace(temporary_name, destination)
        temporary_name = None
        directory = os.open(destination.parent, os.O_RDONLY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
    except (OSError, CampaignRunError) as error:
        if temporary_name is not None:
            Path(temporary_name).unlink(missing_ok=True)
        if isinstance(error, CampaignRunError):
            raise
        raise CampaignRunError(f"cannot merge result delta: {error}") from error


def _verify_context_build(context: RunContext) -> None:
    _verify_dependency_status(context.configuration)
    verify_build_stamp(
        context.build_stamp,
        configuration_id=context.configuration["id"],
        executable=context.harness,
        compiler=Path(
            context.configuration["provenance"]["compiler"]["cxx_executable"]
        ),
        c_compiler=Path(
            context.configuration["provenance"]["compiler"]["c_executable"]
        ),
        expected_compiler_identity={
            key: context.configuration["provenance"]["compiler"][key]
            for key in ("id", "version", "target")
        },
        compiler_identity_inspector=_compiler_identity,
        compiler_configuration_discoverer=_compiler_configuration_files,
        build_directory=context.build_directory,
        baseline_install_prefix=context.baseline_install_prefix,
        dependency_status=_dependency_status(context.configuration),
        manifest_sha256=_sha256_file(context.manifest_path),
        build_identity_sha256=build_identity_sha256(
            context.manifest, context.configuration
        ),
        expected_release_flags=context.configuration["provenance"]["build"][
            "release_flags"
        ],
        openmp_enabled=context.configuration["provenance"]["build"][
            "openmp_enabled"
        ],
    )
    if _sha256_file(context.build_stamp) != context.build_stamp_sha256:
        raise CampaignRunError("build stamp changed after context validation")


def run_configuration(
    context: RunContext,
    *,
    case_id: str | None = None,
    scope: str | None = None,
    dry_run: bool = False,
) -> int:
    _verify_context_build(context)
    if dry_run:
        command = build_harness_command(
            context, case_id=case_id, scope=scope, dry_run=True
        )
        print(" ".join(command))
        return subprocess.run(command, env=context.environment, check=False).returncode

    existing = _existing_keys(context)
    missing = missing_result_keys(
        context.manifest,
        configuration_id=context.configuration["id"],
        existing=existing,
        case_id=case_id,
        scope=scope,
    )
    if not missing:
        return 0

    context.output.parent.mkdir(parents=True, exist_ok=True)
    staging_name: str | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb",
            dir=context.output.parent,
            prefix=f".{context.output.name}.campaign.",
            suffix=".tmp",
            delete=False,
        ) as staging:
            staging_name = staging.name
            if context.output.exists():
                staging.write(context.output.read_bytes())
            staging.flush()
            os.fsync(staging.fileno())
        staging_path = Path(staging_name)

        for key in missing:
            _verify_context_build(context)
            delta_name: str | None = None
            try:
                with tempfile.NamedTemporaryFile(
                    mode="wb",
                    dir=context.output.parent,
                    prefix=f".{context.output.name}.delta.",
                    suffix=".jsonl",
                    delete=False,
                ) as delta:
                    delta_name = delta.name
                delta_path = Path(delta_name)
                command = build_harness_command(
                    context,
                    case_id=key[1],
                    scope=key[2],
                    output=delta_path,
                )
                completed = subprocess.run(
                    command, env=context.environment, check=False
                )
                if completed.returncode != 0:
                    return completed.returncode
                merge_result_delta(
                    manifest_path=context.manifest_path,
                    output=staging_path,
                    delta=delta_path,
                    expected_key=key,
                    expected_build_stamp_sha256=context.build_stamp_sha256,
                )
            finally:
                if delta_name is not None:
                    Path(delta_name).unlink(missing_ok=True)

        contract.load_campaign(
            context.manifest_path, staging_path, allow_partial=True
        )
        with staging_path.open("rb") as staged:
            os.fsync(staged.fileno())
        _verify_context_build(context)
        os.replace(staging_path, context.output)
        staging_name = None
        directory = os.open(context.output.parent, os.O_RDONLY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
        return 0
    except (OSError, contract.ValidationError) as error:
        raise CampaignRunError(f"campaign transaction failed: {error}") from error
    finally:
        if staging_name is not None:
            Path(staging_name).unlink(missing_ok=True)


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
    configure.add_argument("--build-stamp", type=Path)
    configure.add_argument("--dry-run", action="store_true")

    run = subparsers.add_parser(
        "run", help="execute one manifest configuration into one JSONL"
    )
    run.add_argument("--manifest", type=Path, required=True)
    run.add_argument("--configuration", required=True)
    run.add_argument("--implementation-source", type=Path, required=True)
    run.add_argument("--method-source", type=Path, required=True)
    run.add_argument("--harness", type=Path, required=True)
    run.add_argument("--build-dir", type=Path, required=True)
    run.add_argument("--baseline-install-prefix", type=Path)
    run.add_argument("--build-stamp", type=Path, required=True)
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
                build_stamp=arguments.build_stamp,
                dry_run=arguments.dry_run,
            )
        context = load_run_context(
            manifest_path=arguments.manifest,
            configuration_id=arguments.configuration,
            implementation_source=arguments.implementation_source,
            method_source=arguments.method_source,
            harness=arguments.harness,
            build_directory=arguments.build_dir,
            baseline_install_prefix=arguments.baseline_install_prefix,
            build_stamp=arguments.build_stamp,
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
