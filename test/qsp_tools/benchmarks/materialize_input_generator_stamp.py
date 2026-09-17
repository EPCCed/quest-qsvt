#!/usr/bin/env python3
"""Build and externally attest the native NLFT common-input generator."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
from typing import Any, Callable, Iterable

import input_generator_contract as contract
from materialize_frozen_adapters import parse_toolchain_environment


def generator_configure_command(
    *,
    source: Path,
    build: Path,
    cmake: Path,
    ninja: Path,
    cxx: Path,
    cc: Path | None = None,
    dependency_prefixes: Iterable[Path],
    hpx_dir: Path,
    expected_commit: str,
    expected_tree: str,
    source_inventory_sha256: str,
    build_identity_sha256: str,
    dependency_identity_sha256: str,
) -> list[str]:
    """Return the exact Release configure command for a pinned generator build."""

    return contract.generator_configure_command(
        source=source,
        build=build,
        cmake=cmake,
        ninja=ninja,
        cxx=cxx,
        cc=cc,
        dependency_prefixes=dependency_prefixes,
        hpx_dir=hpx_dir,
        expected_commit=expected_commit,
        expected_tree=expected_tree,
        source_inventory_sha256=source_inventory_sha256,
        build_identity_sha256=build_identity_sha256,
        dependency_identity_sha256=dependency_identity_sha256,
    )


def generator_build_command(
    *, cmake: Path, build: Path, jobs: int = 2
) -> list[str]:
    """Return the exact single-target build command captured by the stamp."""

    return contract.generator_build_command(cmake=cmake, build=build, jobs=jobs)


def _run(command: list[str], environment: dict[str, str]) -> None:
    try:
        subprocess.run(command, check=True, env=environment)
    except (OSError, subprocess.CalledProcessError) as error:
        raise contract.GeneratorStampError(
            "generator materialization command failed: " + " ".join(command)
        ) from error


def materialize(
    *,
    source: Path,
    build: Path,
    stamp_path: Path,
    cxx: Path,
    cc: Path | None = None,
    cmake: Path,
    ninja: Path,
    dependency_prefixes: Iterable[Path],
    toolchain_environment: dict[str, str] | None = None,
    hpx_dir: Path,
    dependency_manifests: Iterable[Path],
    overwrite: bool,
    jobs: int = 2,
    command_runner: Callable[[list[str], dict[str, str]], None] = _run,
) -> tuple[dict[str, Any], str]:
    """Configure, build, re-attest, and atomically publish one generator stamp."""

    contract.validate_fresh_build_directory(source, build)
    source_before = contract.inspect_clean_source(source)
    manifest_paths = tuple(dependency_manifests)

    def inspect_inputs() -> dict[str, Any]:
        return contract.inspect_build_inputs(
            cxx=cxx,
            cc=cc,
            cmake=cmake,
            ninja=ninja,
            dependency_prefixes=dependency_prefixes,
            toolchain_environment=toolchain_environment,
            dependency_manifests=manifest_paths,
            hpx_dir=hpx_dir,
        )

    build_inputs_before = inspect_inputs()
    environment = contract.generator_environment(build_inputs_before)
    build_identity = contract.generator_build_identity(
        source_before, build_inputs_before
    )
    configure = generator_configure_command(
        source=source,
        build=build,
        cmake=cmake,
        ninja=ninja,
        cxx=cxx,
        cc=cc,
        dependency_prefixes=dependency_prefixes,
        hpx_dir=hpx_dir,
        expected_commit=source_before["commit"],
        expected_tree=source_before["tree"],
        source_inventory_sha256=source_before["inventory_sha256"],
        build_identity_sha256=build_identity,
        dependency_identity_sha256=build_inputs_before[
            "dependency_identity_sha256"
        ],
    )
    build_command = generator_build_command(cmake=cmake, build=build, jobs=jobs)
    command_runner(configure, environment)
    if contract.inspect_clean_source(source) != source_before:
        raise contract.GeneratorStampError("source changed during configuration")
    if inspect_inputs() != build_inputs_before:
        raise contract.GeneratorStampError(
            "build inputs changed during configuration"
        )
    command_runner(build_command, environment)
    source_after = contract.inspect_clean_source(source)
    build_inputs_after = inspect_inputs()
    if build_inputs_after != build_inputs_before:
        raise contract.GeneratorStampError("build inputs changed during build")
    executable = build.resolve() / "test/qsp_tools/nlft_bench_input_generator"
    if not executable.is_file():
        raise contract.GeneratorStampError(
            "generator exact target output is absent after build"
        )
    description = contract.run_generator_description(
        executable, environment=environment
    )
    stamp = contract.make_build_stamp(
        source_before=source_before,
        source_after=source_after,
        build_inputs=build_inputs_after,
        source_dir=source,
        build_dir=build,
        configure_command=configure,
        build_command=build_command,
        build_identity_sha256=build_identity,
        executable=executable,
        description=description,
        build_environment=environment,
        build_jobs=jobs,
    )
    digest = contract.write_build_stamp(
        stamp_path, stamp, overwrite=overwrite
    )
    contract.load_and_validate_build_stamp(
        stamp_path,
        expected_sha256=digest,
        expected_commit=source_before["commit"],
        expected_tree=source_before["tree"],
        expected_build_identity_sha256=build_identity,
        description_runner=lambda path: contract.run_generator_description(
            path, environment=environment
        ),
    )
    return stamp, digest


def _required_tool(name: str) -> Path:
    executable = shutil.which(name)
    if executable is None:
        raise contract.GeneratorStampError(f"required tool is unavailable: {name}")
    return Path(executable)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--stamp", type=Path, required=True)
    parser.add_argument("--dependency-prefix", type=Path, action="append", required=True)
    parser.add_argument("--toolchain-env", action="append", default=[])
    parser.add_argument("--hpx-dir", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--overwrite", action="store_true")
    parser.add_argument(
        "--dependency-manifest", type=Path, action="append", required=True
    )
    parser.add_argument("--cc", type=Path, default=None)
    parser.add_argument("--cxx", type=Path, default=None)
    parser.add_argument("--cmake", type=Path, default=None)
    parser.add_argument("--ninja", type=Path, default=None)
    arguments = parser.parse_args()
    stamp, digest = materialize(
        source=arguments.source,
        build=arguments.build,
        stamp_path=arguments.stamp,
        cxx=arguments.cxx or _required_tool(os.environ.get("CXX", "c++")),
        cc=arguments.cc or _required_tool(os.environ.get("CC", "cc")),
        cmake=arguments.cmake or _required_tool("cmake"),
        ninja=arguments.ninja or _required_tool("ninja"),
        dependency_prefixes=arguments.dependency_prefix,
        toolchain_environment=parse_toolchain_environment(arguments.toolchain_env),
        hpx_dir=arguments.hpx_dir,
        overwrite=arguments.overwrite,
        jobs=arguments.jobs,
        dependency_manifests=arguments.dependency_manifest,
    )
    print(
        json.dumps(
            {
                "stamp": str(arguments.stamp.resolve()),
                "stamp_sha256": digest,
                "generator": contract.generator_identity(
                    stamp, stamp_sha256=digest
                ),
            },
            sort_keys=True,
            separators=(",", ":"),
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
