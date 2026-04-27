#!/usr/bin/env python3
"""Regenerate the Pennylane inverse catalog into a temp file and fail on drift."""

from __future__ import annotations

import argparse
import difflib
import subprocess
import sys
import tempfile
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_DATASET = REPO_ROOT / "data" / "pennylane" / "inverse" / "inverse.h5"
DEFAULT_COMMITTED = Path("src/io/json_reader/src/pennylane_inverse_catalog.cpp")
GENERATOR = Path(__file__).with_name("gen_pennylane_inverse_catalog.py")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dataset", type=Path, default=DEFAULT_DATASET)
    parser.add_argument("--committed", type=Path, default=DEFAULT_COMMITTED)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    with tempfile.TemporaryDirectory(prefix="pennylane_inverse_catalog_") as tmp_name:
        tmp_path = Path(tmp_name) / "pennylane_inverse_catalog.cpp"
        subprocess.check_call(
            [
                sys.executable,
                str(GENERATOR),
                "--dataset",
                str(args.dataset),
                "--output",
                str(tmp_path),
            ]
        )

        expected = args.committed.read_text(encoding="utf-8").splitlines()
        actual = tmp_path.read_text(encoding="utf-8").splitlines()
        if expected == actual:
            print("Pennylane inverse catalog matches committed source.")
            return 0

        diff = "\n".join(
            difflib.unified_diff(
                expected,
                actual,
                fromfile=str(args.committed),
                tofile=str(tmp_path),
                lineterm="",
            )
        )
        print(diff)
        return 1


if __name__ == "__main__":
    sys.exit(main())
