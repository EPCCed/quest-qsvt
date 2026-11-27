#!/usr/bin/env python3
"""Install the project to a staging prefix and validate installed data files."""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path


LEGACY_DEFAULT = (
    "share/quest_qsvt/polynomials/"
    "default_inverse_2507.15537_kappa2_degree15_monomial_scaled.json"
)
PENNYLANE_DATASET = "share/quest_qsvt/pennylane/inverse/inverse.h5"
CONSUMER_EXECUTABLES = {
    "qsp_graph_consumer": (
        "qsp_graph_consumer",
        "hamiltonian_approximation_consumer",
        "constrained_approximation_consumer",
        "documentation_example_qsp_tolerance_search",
        "documentation_example_qsp_analytic_filters",
        "documentation_example_qsp_reciprocals",
    ),
    "qsp_fft_consumer": ("qsp_fft_consumer",),
    "circuit_core_consumer": (
        "core_consumer",
        "core_aggregate_consumer",
        "documentation_example_circuit_core",
        "documentation_example_qsp_synthesis",
    ),
    "quest_executor_consumer": (
        "quest_executor_consumer",
        "documentation_example_quest_executor",
        "documentation_example_bell_state_quest",
    ),
}


def find_executable(build_dir: Path, config: str, name: str) -> Path:
    candidate_directories = [build_dir]
    if config:
        candidate_directories.append(build_dir / config)
    matches = [
        directory / executable_name
        for directory in candidate_directories
        for executable_name in (name, f"{name}.exe")
        if (directory / executable_name).is_file()
    ]
    if len(matches) != 1:
        raise RuntimeError(
            f"expected one built {name} executable below {build_dir}, found {matches}"
        )
    return matches[0]


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--prefix", type=Path, required=True)
    parser.add_argument("--cmake-command", type=Path, required=True)
    parser.add_argument("--generator", required=True)
    parser.add_argument("--make-program", type=Path, required=True)
    parser.add_argument("--config", default="")
    parser.add_argument("--c-compiler", type=Path, required=True)
    parser.add_argument("--cxx-compiler", type=Path, required=True)
    parser.add_argument("--dependency-prefix-path", default="")
    parser.add_argument("--consumer-source", type=Path, action="append", required=True)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    build_dir = args.build_dir.resolve()
    prefix = args.prefix.resolve()

    if prefix.exists():
        shutil.rmtree(prefix)

    install_command = [
        str(args.cmake_command), "--install", str(build_dir), "--prefix", str(prefix)
    ]
    if args.config:
        install_command.extend(["--config", args.config])
    subprocess.check_call(install_command)

    dataset_path = prefix / PENNYLANE_DATASET
    if not dataset_path.is_file() or dataset_path.stat().st_size <= 0:
        print(f"missing installed dataset: {dataset_path}", file=sys.stderr)
        return 1
    with dataset_path.open("rb") as dataset:
        header = dataset.readline(128).rstrip(b"\r\n")
        if header == b"version https://git-lfs.github.com/spec/v1":
            print(f"installed dataset is an unhydrated Git LFS pointer: {dataset_path}; "
                  "hydrate the source dataset before installing", file=sys.stderr)
            return 1

    legacy_path = prefix / LEGACY_DEFAULT
    if legacy_path.exists():
        print(f"legacy default inverse JSON should not be installed: {legacy_path}",
              file=sys.stderr)
        return 1

    prefix_path = str(prefix)
    if args.dependency_prefix_path:
        prefix_path = f"{prefix_path};{args.dependency_prefix_path}"

    for consumer_source_argument in args.consumer_source:
        consumer_source = consumer_source_argument.resolve()
        consumer_build = prefix / f"{consumer_source.name}-build"
        configure_command = [
            str(args.cmake_command),
            "-S", str(consumer_source),
            "-B", str(consumer_build),
            "-G", args.generator,
            f"-DCMAKE_MAKE_PROGRAM={args.make_program}",
            f"-DCMAKE_PREFIX_PATH={prefix_path}",
            f"-DCMAKE_C_COMPILER={args.c_compiler}",
            f"-DCMAKE_CXX_COMPILER={args.cxx_compiler}",
            "-DCMAKE_CXX_SCAN_FOR_MODULES=OFF",
        ]
        subprocess.check_call(configure_command)
        build_command = [str(args.cmake_command), "--build", str(consumer_build)]
        if args.config:
            build_command.extend(["--config", args.config])
        subprocess.check_call(build_command)
        executable_names = CONSUMER_EXECUTABLES.get(consumer_source.name)
        if executable_names is None:
            raise RuntimeError(f"unknown installed consumer fixture: {consumer_source}")
        for executable_name in executable_names:
            executable = find_executable(consumer_build, args.config, executable_name)
            subprocess.check_call([str(executable)])
        print(f"validated installed consumer: {consumer_source}")

    print(f"validated installed dataset: {dataset_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
