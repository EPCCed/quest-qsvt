#!/usr/bin/env python3
"""Build and attest exact installed-package NLFT adapters."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile
from typing import Any

import frozen_adapter_contract as contract
import dependency_provenance as provenance


class MaterializationError(RuntimeError):
    """A frozen tree, install, adapter, or smoke failed attestation."""


_SOURCE_ROOT = Path(__file__).resolve().parent
_ADAPTER_SOURCE = _SOURCE_ROOT / "frozen_adapter"
_NEUTRAL_SOURCE = _SOURCE_ROOT.parent
_NEUTRAL_FILES = (
    "nlft_bench_contract.hpp",
    "nlft_bench_exchange.hpp",
    "nlft_bench_glaze.hpp",
    "nlft_bench_hash.hpp",
    "nlft_bench_file_io.hpp",
    "nlft_bench_input_bundle.hpp",
    "nlft_bench_measurement.hpp",
    "nlft_bench_process.hpp",
    "nlft_bench_schema_io.hpp",
)
_TRUSTED_GIT = contract._TRUSTED_GIT


def _run(
    command: list[str],
    *,
    cwd: Path | None = None,
    environment: dict[str, str] | None = None,
    expect_success: bool = True,
) -> subprocess.CompletedProcess[str]:
    try:
        completed = subprocess.run(
            command,
            cwd=cwd,
            env=environment,
            text=True,
            capture_output=True,
        )
    except OSError as error:
        raise MaterializationError(f"cannot execute {command[0]}: {error}") from error
    if (completed.returncode == 0) != expect_success:
        stream = completed.stderr or completed.stdout
        expectation = "succeed" if expect_success else "fail"
        raise MaterializationError(
            f"command was expected to {expectation}: {' '.join(command)}\n{stream}"
        )
    return completed


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _version(
    command: list[str], environment: dict[str, str] | None = None
) -> str:
    output = _run(command, environment=environment).stdout.strip().splitlines()
    if not output:
        raise MaterializationError(f"version command produced no output: {command}")
    return output[0]


def _git_environment(
    environment: dict[str, str] | None = None,
) -> dict[str, str]:
    base = environment or {}
    result = {
        "GIT_CONFIG_GLOBAL": os.devnull,
        "GIT_CONFIG_NOSYSTEM": "1",
        "GIT_OPTIONAL_LOCKS": "0",
        "GIT_TERMINAL_PROMPT": "0",
        "LANG": "C",
        "LC_ALL": "C",
        "PATH": str(_TRUSTED_GIT.parent),
        "TZ": "UTC",
    }
    for key in ("HOME", "TMPDIR"):
        if key in base:
            result[key] = base[key]
    return result


def _git_command(*arguments: str) -> list[str]:
    return [
        str(_TRUSTED_GIT),
        "-c",
        "core.fsmonitor=false",
        "-c",
        "core.untrackedCache=false",
        "-c",
        f"core.hooksPath={os.devnull}",
        *arguments,
    ]


def _git(
    repository: Path,
    *arguments: str,
    environment: dict[str, str] | None = None,
) -> str:
    return _run(
        _git_command(*arguments),
        cwd=repository,
        environment=_git_environment(environment),
    ).stdout.strip()


def _materialization_environment(
    *, cxx: Path, cmake: Path, ninja: Path, temporary: Path, cc: Path | None = None
) -> dict[str, str]:
    temporary.mkdir(parents=True, exist_ok=True)
    home = temporary.parent / "home"
    home.mkdir(parents=True, exist_ok=True)
    path_entries = []
    for value in ((cc or cxx).parent, cxx.parent, cmake.parent, ninja.parent, Path("/usr/bin"), Path("/bin")):
        resolved = str(value.resolve())
        if resolved not in path_entries:
            path_entries.append(resolved)
    return {
        "HOME": str(home.resolve()),
        "LANG": "C",
        "LC_ALL": "C",
        "PATH": os.pathsep.join(path_entries),
        "TMPDIR": str(temporary.resolve()),
        "TZ": "UTC",
    }


def _prepare_fresh_directory(path: Path, source: Path) -> Path:
    resolved = path.resolve()
    source_resolved = source.resolve()
    if resolved == source_resolved or source_resolved in resolved.parents:
        raise MaterializationError("build directory must be outside the source tree")
    if path.exists() and (not path.is_dir() or any(path.iterdir())):
        raise MaterializationError("build directory must be absent or empty")
    path.mkdir(parents=True, exist_ok=True)
    return resolved


def _validated_dependency_root(path: Path) -> Path:
    try:
        resolved = path.resolve(strict=True)
    except OSError as error:
        raise MaterializationError("installed dependency root is missing") from error
    if not resolved.is_dir():
        raise MaterializationError("installed dependency root is not a directory")
    return resolved


def _source_snapshot(
    repository: Path, environment: dict[str, str] | None = None
) -> dict[str, str]:
    snapshot = {
        "commit": _git(repository, "rev-parse", "HEAD", environment=environment),
        "tree": _git(repository, "rev-parse", "HEAD^{tree}", environment=environment),
        "status": _git(repository, "status", "--porcelain", environment=environment),
    }
    if (
        re.fullmatch(r"[0-9a-f]{40}", snapshot["commit"]) is None
        or re.fullmatch(r"[0-9a-f]{40}", snapshot["tree"]) is None
        or snapshot["status"]
    ):
        raise MaterializationError("frozen source checkout is not clean")
    return snapshot


def _require_source_snapshot(
    repository: Path,
    expected: dict[str, str],
    stage: str,
    environment: dict[str, str] | None = None,
) -> None:
    if _source_snapshot(repository, environment) != expected:
        raise MaterializationError(f"frozen source changed during {stage}")


def _validate_workspace(path: Path, repository: Path) -> Path:
    result = path.resolve()
    if result == repository.resolve() or repository.resolve() in result.parents:
        raise MaterializationError("materialization workspace must not be in the source tree")
    if path.exists() and any(path.iterdir()):
        raise MaterializationError("materialization workspace must be absent or empty")
    path.mkdir(parents=True, exist_ok=True)
    return result


def _source_files() -> list[Path]:
    adapter = sorted(
        path
        for path in _ADAPTER_SOURCE.iterdir()
        if path.is_file() and path.suffix in {".cmake", ".cpp", ".hpp", ".txt"}
    )
    neutral = [_NEUTRAL_SOURCE / name for name in _NEUTRAL_FILES]
    result = adapter + neutral
    if any(not path.is_file() for path in result):
        raise MaterializationError("adapter source bundle is incomplete")
    return result


def _toolchain_evidence(
    *,
    cxx: Path,
    cc: Path | None = None,
    cmake: Path,
    ninja: Path,
    dependency_prefixes: list[Path],
    expected_dependency_records: dict[str, Any],
    environment: dict[str, str],
) -> dict[str, Any]:
    for path in (cxx, cmake, ninja, _TRUSTED_GIT):
        if not path.is_file():
            raise MaterializationError(f"required provenance file is missing: {path}")
    dependency_records = provenance.capture_dependencies(dependency_prefixes)
    if dependency_records != expected_dependency_records:
        raise MaterializationError("installed dependency set changed during build")
    compiler_id = contract.compiler_id_from_banner(_version([str(cxx), "--version"], environment))
    return {
        "compiler_id": compiler_id,
        "compiler_version": _version(
            [str(cxx), contract.compiler_version_option(compiler_id)], environment
        ),
        "compiler_target": _version([str(cxx), "-dumpmachine"], environment),
        "cxx_executable": str(cxx.resolve()),
        "cxx_sha256": _sha256(cxx),
        "cmake_executable": str(cmake.resolve()),
        "cmake_version": _version([str(cmake), "--version"], environment),
        "cmake_sha256": _sha256(cmake),
        "ninja_executable": str(ninja.resolve()),
        "ninja_version": _version([str(ninja), "--version"], environment),
        "ninja_sha256": _sha256(ninja),
        "git_executable": str(_TRUSTED_GIT),
        "git_version": _version(
            [str(_TRUSTED_GIT), "--version"], _git_environment(environment)
        ),
        "git_sha256": _sha256(_TRUSTED_GIT),
        "generator": "Ninja",
        **dependency_records,
        "toolchain_provenance": provenance.capture_toolchain(cc or cxx, cxx, environment),
    }


def _frozen_configure_command(
    *,
    source: Path,
    build: Path,
    install: Path,
    cxx: Path,
    cc: Path | None = None,
    cmake: Path,
    ninja: Path,
    dependency_prefixes: list[Path],
    openmp: bool,
    release_flags: list[str],
    interprocedural_optimization: bool,
) -> list[str]:
    return contract.project_configure_command(
        source=source,
        build=build,
        install=install,
        cxx=cxx,
        cc=cc,
        cmake=cmake,
        ninja=ninja,
        dependency_prefixes=dependency_prefixes,
        openmp=openmp,
        release_flags=release_flags,
        interprocedural_optimization=interprocedural_optimization,
    )


def _describe(executable: Path, environment: dict[str, str]) -> dict[str, Any]:
    completed = _run([str(executable), "--describe-build"], environment=environment)
    try:
        value = json.loads(completed.stdout)
    except json.JSONDecodeError as error:
        raise MaterializationError(f"invalid adapter description: {error}") from error
    if not isinstance(value, dict):
        raise MaterializationError("adapter description is not an object")
    return value


def _publish_json(
    path: Path, value: dict[str, Any], *, overwrite: bool
) -> bool:
    """Atomically publish a canonical stamp with explicit replacement policy."""

    if not isinstance(overwrite, bool):
        raise MaterializationError("overwrite must be a boolean")
    encoded = (
        json.dumps(
            value,
            allow_nan=False,
            sort_keys=True,
            separators=(",", ":"),
        )
        + "\n"
    ).encode()
    if not path.parent.is_dir():
        raise MaterializationError(f"stamp parent is not a directory: {path.parent}")
    try:
        with path.open("rb") as source:
            if not stat.S_ISREG(os.fstat(source.fileno()).st_mode):
                raise MaterializationError(
                    f"existing stamp is not a regular file: {path}"
                )
            existing = source.read(len(encoded) + 1)
    except FileNotFoundError:
        existing = None
    except MaterializationError:
        raise
    except OSError as error:
        raise MaterializationError(
            f"cannot read existing stamp {path}: {error}"
        ) from error
    if existing is not None:
        if existing == encoded:
            return False
        if not overwrite:
            raise MaterializationError(
                f"stamp already exists with different content: {path}"
            )

    descriptor, temporary_name = tempfile.mkstemp(
        dir=path.parent, prefix=f".{path.name}.", suffix=".tmp"
    )
    temporary = Path(temporary_name)
    try:
        with os.fdopen(descriptor, "wb", closefd=True) as output:
            output.write(encoded)
            output.flush()
            os.fsync(output.fileno())
        if overwrite:
            os.replace(temporary, path)
        else:
            try:
                os.link(temporary, path)
            except FileExistsError as error:
                if path.read_bytes() == encoded:
                    return False
                raise MaterializationError(
                    f"stamp already exists with different content: {path}"
                ) from error
            except OSError as error:
                raise MaterializationError(
                    f"cannot publish stamp {path}: {error}"
                ) from error
        return True
    finally:
        temporary.unlink(missing_ok=True)


def _dry_run_smoke(
    *,
    executable: Path,
    stamp: Path,
    implementation_id: str,
    commit: str,
    build_id: str,
    corpus: Path,
    environment: dict[str, str],
    openmp: bool,
) -> None:
    corpus_value = json.loads(corpus.read_text())
    cases = corpus_value.get("cases")
    if not isinstance(cases, list) or not cases or not isinstance(cases[0], dict):
        raise MaterializationError("smoke corpus has no case")
    command = [
        str(executable),
        f"--corpus={corpus}",
        f"--input-root={stamp.parent / 'unused-inputs'}",
        f"--corpus-record-path={corpus.name}",
        f"--case-id={cases[0]['case_id']}",
        "--scope=forward_only",
        "--run-id=frozen-adapter-smoke",
        f"--implementation-id={implementation_id}",
        f"--build-id={build_id}",
        f"--implementation-commit={commit}",
        f"--binary-sha256={_sha256(executable)}",
        f"--provenance-sha256={'a' * 64}",
        f"--build-stamp-sha256={_sha256(stamp)}",
        f"--corpus-sha256={_sha256(corpus)}",
        f"--executor-kind={'openmp' if openmp else 'sequenced'}",
        "--effective-workers=1",
        "--warmup-count=0",
        "--sample-count=1",
        "--mode=canonical",
        "--measurement-kind=timing",
        "--output=/dev/null",
        "--dry-run",
    ]
    if openmp:
        command.extend(
            [
                "--requested-workers=1",
                "--scheduler=libomp",
                "--pool=default",
            ]
        )
    _run(command, environment=environment)


def materialize_one(
    *,
    workspace: Path,
    repository: Path,
    implementation_id: str,
    identity_sha256: str,
    dependency_prefixes: list[Path],
    cxx: Path,
    cc: Path | None = None,
    cmake: Path,
    ninja: Path,
    jobs: int,
    smoke_corpus: Path | None,
    release_flags: list[str],
    interprocedural_optimization: bool,
    toolchain_environment: dict[str, str] | None = None,
) -> dict[str, Any]:
    identity = contract.frozen_identity(implementation_id)
    root = workspace / implementation_id
    clone = root / "source"
    build = root / "project-build"
    install = root / "install"
    adapter_build = root / "adapter-build"
    root.mkdir()
    environment = _materialization_environment(
        cxx=cxx, cc=cc, cmake=cmake, ninja=ninja, temporary=root / "tmp"
    )
    environment.update(contract.validated_toolchain_environment(toolchain_environment))
    _run(
        _git_command(
            "clone",
            "--shared",
            "--no-checkout",
            str(repository),
            str(clone),
        ),
        environment=_git_environment(environment),
    )
    _git(
        clone,
        "checkout",
        "--detach",
        identity["commit"],
        environment=environment,
    )
    source_snapshot = _source_snapshot(clone, environment)
    if (
        source_snapshot["commit"] != identity["commit"]
        or source_snapshot["tree"] != identity["tree"]
    ):
        raise MaterializationError("frozen source checkout identity is invalid")
    for directory in (build, install, adapter_build):
        _prepare_fresh_directory(directory, clone)
    source_overlay = None
    build_source = clone
    if (clone / "cmake/CPM.cmake").is_file():
        patch = _NEUTRAL_SOURCE / provenance.BASELINE_OVERLAY
        source_overlay = {
            "base_commit": identity["commit"],
            "patch_path": provenance.BASELINE_OVERLAY.as_posix(),
            "patch_sha256": _sha256(patch),
            "allowed_modified_paths": ["cmake/CPM.cmake"],
        }
        build_source = provenance.materialize_baseline_source_overlay(
            pristine_source=clone, method_source=_NEUTRAL_SOURCE,
            destination=root / "materialized-source", overlay=source_overlay,
        )
    dependency_records = provenance.capture_dependencies(dependency_prefixes)
    toolchain_before = provenance.capture_toolchain(cc or cxx, cxx, environment)
    openmp = identity["api_generation"] == "0.4"
    def require_sources(stage: str) -> None:
        provenance.verify_toolchain_provenance({"toolchain_provenance": toolchain_before})
        if provenance.capture_dependencies(dependency_prefixes) != dependency_records:
            raise MaterializationError(f"installed dependency set changed during {stage}")
        _require_source_snapshot(clone, source_snapshot, stage, environment)
        if source_overlay is not None:
            provenance.verify_baseline_source_overlay(
                pristine_source=clone, materialized_source=build_source,
                overlay=source_overlay,
            )

    configure = _frozen_configure_command(
        source=build_source,
        build=build,
        install=install,
        cxx=cxx,
        cc=cc,
        cmake=cmake,
        ninja=ninja,
        dependency_prefixes=dependency_prefixes,
        openmp=openmp,
        release_flags=release_flags,
        interprocedural_optimization=interprocedural_optimization,
    )
    _run(configure, environment=environment)
    require_sources("project configure")
    _run(
        [str(cmake), "--build", str(build), "--parallel", str(jobs)],
        environment=environment,
    )
    require_sources("project build")
    _run([str(cmake), "--install", str(build)], environment=environment)
    require_sources("project install")

    toolchain = _toolchain_evidence(
        cxx=cxx,
        cc=cc,
        cmake=cmake,
        ninja=ninja,
        dependency_prefixes=dependency_prefixes,
        expected_dependency_records=dependency_records,
        environment=environment,
    )
    adapter_command = contract.adapter_configure_command(
        generation=identity["api_generation"],
        source=_ADAPTER_SOURCE,
        build=adapter_build,
        prefix=install,
        cmake=cmake,
        ninja=ninja,
        dependency_prefixes=dependency_prefixes,
        cxx=cxx,
        cc=cc,
        identity_sha256=identity_sha256,
        release_flags=release_flags,
        interprocedural_optimization=interprocedural_optimization,
    )
    _run(adapter_command, environment=environment)
    require_sources("adapter configure")
    _run(
        [str(cmake), "--build", str(adapter_build), "--parallel", str(jobs)],
        environment=environment,
    )
    require_sources("adapter build")
    if provenance.capture_dependencies(dependency_prefixes) != dependency_records:
        raise MaterializationError("installed dependency set changed during build")
    executable = adapter_build / "nlft_bench_frozen_adapter"
    runtime_environment = {
        **environment,
        "OMP_DYNAMIC": "FALSE",
        "OMP_NUM_THREADS": "1",
    }
    description = _describe(executable, runtime_environment)
    require_sources("adapter description")
    package_files = [path for path in install.rglob("*") if path.is_file()]
    stamp_value = contract.make_build_stamp(
        build_id=f"{implementation_id}-pocketfft",
        implementation_id=implementation_id,
        implementation_commit=identity["commit"],
        implementation_tree=identity["tree"],
        frozen_source_dir=clone,
        materialized_source_dir=build_source,
        source_overlay=source_overlay,
        source_clean_before=True,
        source_clean_after=True,
        install_prefix=install,
        package_version=identity["package_version"],
        package_files=package_files,
        adapter_sources=_source_files(),
        adapter_source_dir=_ADAPTER_SOURCE,
        adapter_build_dir=adapter_build,
        configure_command=adapter_command,
        project_build_dir=build,
        project_configure_command=configure,
        configure_release_flags=release_flags,
        interprocedural_optimization=interprocedural_optimization,
        toolchain=toolchain,
        executable=executable,
        description=description,
    )
    contract.validate_build_stamp(stamp_value)
    stamp_path = root / "build-stamp.json"
    _publish_json(stamp_path, stamp_value, overwrite=False)
    if smoke_corpus is not None:
        _dry_run_smoke(
            executable=executable,
            stamp=stamp_path,
            implementation_id=implementation_id,
            commit=identity["commit"],
            build_id=stamp_value["build_id"],
            corpus=smoke_corpus,
            environment=runtime_environment,
            openmp=openmp,
        )
        final_stage = "adapter smoke"
    else:
        final_stage = "stamp publication"
    require_sources(final_stage)
    if provenance.capture_dependencies(dependency_prefixes) != dependency_records:
        raise MaterializationError(
            f"installed dependency set changed during {final_stage}"
        )
    contract.validate_build_stamp(stamp_value)
    _publish_json(stamp_path, stamp_value, overwrite=False)
    return {
        "implementation_id": implementation_id,
        "commit": identity["commit"],
        "tree": identity["tree"],
        "install_prefix": str(install),
        "executable": str(executable),
        "binary_sha256": _sha256(executable),
        "build_stamp": str(stamp_path),
        "build_stamp_sha256": _sha256(stamp_path),
        "configure_release_flags": stamp_value["build_contract"][
            "configure_release_flags"
        ],
        "release_flags": stamp_value["build_contract"]["release_flags"],
        "interprocedural_optimization": stamp_value["build_contract"][
            "interprocedural_optimization"
        ],
        "shared_libraries": stamp_value["build_contract"]["shared_libraries"],
        "compiler_cache": stamp_value["build_contract"]["compiler_cache"],
        "dependency_set_sha256": stamp_value["build_contract"][
            "dependency_set_sha256"
        ],
    }


def _wrong_generation_negative(
    *,
    workspace: Path,
    prefix: Path,
    identity_sha256: str,
    dependency_prefixes: list[Path],
    cxx: Path,
    cc: Path | None = None,
    cmake: Path,
    ninja: Path,
    release_flags: list[str],
    interprocedural_optimization: bool,
    environment: dict[str, str],
) -> None:
    build = workspace / "wrong-generation-negative"
    _prepare_fresh_directory(build, _ADAPTER_SOURCE)
    command = contract.adapter_configure_command(
        generation="0.3",
        source=_ADAPTER_SOURCE,
        build=build,
        prefix=prefix,
        cmake=cmake,
        ninja=ninja,
        dependency_prefixes=dependency_prefixes,
        cxx=cxx,
        cc=cc,
        identity_sha256=identity_sha256,
        release_flags=release_flags,
        interprocedural_optimization=interprocedural_optimization,
    )
    _run(command, environment=environment, expect_success=False)


def _parse_identity(values: list[str]) -> dict[str, str]:
    result: dict[str, str] = {}
    for value in values:
        implementation, separator, digest = value.partition("=")
        if (
            not separator
            or implementation in result
            or re.fullmatch(r"[0-9a-f]{64}", digest) is None
        ):
            raise MaterializationError(
                "--build-identity must be unique IMPLEMENTATION=SHA256"
            )
        result[implementation] = digest
    return result


def parse_toolchain_environment(values: list[str]) -> dict[str, str]:
    result = {}
    for item in values:
        key, separator, value = item.partition("=")
        if not separator or not key.startswith("NIX_") or key in result:
            raise MaterializationError("--toolchain-env requires unique NIX_NAME=VALUE entries")
        result[key] = value
    return contract.validated_toolchain_environment(result)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repository", type=Path, required=True)
    parser.add_argument("--workspace", type=Path, required=True)
    parser.add_argument("--dependency-prefix", type=Path, action="append", required=True)
    parser.add_argument("--toolchain-env", action="append", default=[])
    parser.add_argument("--cc", type=Path, default=Path(shutil.which(os.environ.get("CC", "cc")) or ""))
    parser.add_argument("--cxx", type=Path, default=Path(shutil.which(os.environ.get("CXX", "c++")) or ""))
    parser.add_argument("--cmake", type=Path, default=Path(shutil.which("cmake") or ""))
    parser.add_argument("--ninja", type=Path, default=Path(shutil.which("ninja") or ""))
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--smoke-corpus", type=Path)
    parser.add_argument(
        "--release-flag",
        action="append",
        dest="release_flags",
        help="ordered closed release flag; use --release-flag=-O3",
    )
    parser.add_argument(
        "--interprocedural-optimization", choices=("ON", "OFF"), default="OFF"
    )
    parser.add_argument(
        "--implementation",
        action="append",
        choices=sorted(contract.implementation_capabilities()),
    )
    parser.add_argument("--build-identity", action="append", required=True)
    arguments = parser.parse_args(argv)
    try:
        repository = arguments.repository.resolve(strict=True)
        if not (repository / ".git").exists() or arguments.jobs < 1:
            raise MaterializationError("repository or job count is invalid")
        workspace = _validate_workspace(arguments.workspace, repository)
        selected = arguments.implementation or sorted(
            contract.implementation_capabilities()
        )
        identities = _parse_identity(arguments.build_identity)
        release_flags = contract.normalize_release_flags(
            arguments.release_flags or ["-O3", "-DNDEBUG"]
        )
        interprocedural_optimization = (
            arguments.interprocedural_optimization == "ON"
        )
        if set(identities) != set(selected):
            raise MaterializationError("build identities differ from selected adapters")
        results = [
            materialize_one(
                workspace=workspace,
                repository=repository,
                toolchain_environment=parse_toolchain_environment(arguments.toolchain_env),
                implementation_id=implementation,
                identity_sha256=identities[implementation],
                dependency_prefixes=[_validated_dependency_root(p) for p in arguments.dependency_prefix],
                cxx=arguments.cxx.resolve(strict=True),
                cc=arguments.cc.resolve(strict=True),
                cmake=arguments.cmake.resolve(strict=True),
                ninja=arguments.ninja.resolve(strict=True),
                jobs=arguments.jobs,
                smoke_corpus=(
                    arguments.smoke_corpus.resolve(strict=True)
                    if arguments.smoke_corpus
                    else None
                ),
                release_flags=release_flags,
                interprocedural_optimization=interprocedural_optimization,
            )
            for implementation in selected
        ]
        if "main-0.2" in selected and "serial-0.3" in selected:
            main = next(item for item in results if item["implementation_id"] == "main-0.2")
            _wrong_generation_negative(
                workspace=workspace,
                prefix=Path(main["install_prefix"]),
                identity_sha256=identities["serial-0.3"],
                dependency_prefixes=[_validated_dependency_root(p) for p in arguments.dependency_prefix],
                cxx=arguments.cxx.resolve(strict=True),
                cc=arguments.cc.resolve(strict=True),
                cmake=arguments.cmake.resolve(strict=True),
                ninja=arguments.ninja.resolve(strict=True),
                release_flags=release_flags,
                interprocedural_optimization=interprocedural_optimization,
                environment=_materialization_environment(
                    cxx=arguments.cxx.resolve(strict=True),
                    cc=arguments.cc.resolve(strict=True),
                    cmake=arguments.cmake.resolve(strict=True),
                    ninja=arguments.ninja.resolve(strict=True),
                    temporary=workspace / "wrong-generation-tmp",
                ),
            )
        print(json.dumps({"adapters": results}, sort_keys=True))
        return 0
    except (MaterializationError, contract.FrozenAdapterError, provenance.CampaignRunError) as error:
        print(str(error), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
