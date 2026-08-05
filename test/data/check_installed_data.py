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


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--prefix", type=Path, required=True)
    parser.add_argument("--libdir", required=True)
    parser.add_argument("--autodiff-consumer-source", type=Path, required=True)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    build_dir = args.build_dir.resolve()
    prefix = args.prefix.resolve()

    if prefix.exists():
        shutil.rmtree(prefix)

    subprocess.check_call(["cmake", "--install", str(build_dir), "--prefix", str(prefix)])

    dataset_path = prefix / PENNYLANE_DATASET
    if not dataset_path.is_file() or dataset_path.stat().st_size <= 0:
        print(f"missing installed dataset: {dataset_path}", file=sys.stderr)
        return 1

    legacy_path = prefix / LEGACY_DEFAULT
    if legacy_path.exists():
        print(f"legacy default inverse JSON should not be installed: {legacy_path}",
              file=sys.stderr)
        return 1

    consumer_source = args.autodiff_consumer_source.resolve()
    consumer_build = prefix / "autodiff-consumer-build"
    autodiff_dir = prefix / args.libdir / "cmake" / "autodiff"
    subprocess.check_call([
        "cmake",
        "-S", str(consumer_source),
        "-B", str(consumer_build),
        f"-Dautodiff_DIR={autodiff_dir}",
    ])
    subprocess.check_call(["cmake", "--build", str(consumer_build)])

    print(f"validated installed dataset: {dataset_path}")
    print(f"validated installed autodiff package: {autodiff_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
