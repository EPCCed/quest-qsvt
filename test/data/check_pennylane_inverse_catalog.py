#!/usr/bin/env python3
"""Regenerate the Pennylane inverse catalog into a temp file and fail on drift."""

from __future__ import annotations

import argparse
import difflib
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_DATASET = REPO_ROOT / "data" / "pennylane" / "inverse" / "inverse.h5"
DEFAULT_COMMITTED = Path("src/io/json_reader/src/pennylane_inverse_catalog.cpp")
GENERATOR = Path(__file__).with_name("gen_pennylane_inverse_catalog.py")


def canonical_clang_format() -> str | None:
    """Prefer the formatter major used for the committed generated source."""
    return shutil.which("clang-format-22") or shutil.which("clang-format")


def shard_dir(path: Path) -> Path:
    return path.parent / path.stem


def generated_files(path: Path) -> list[Path]:
    files = [path]
    shards = shard_dir(path)
    if shards.exists():
        files.extend(sorted(shards.glob("*.hpp")))
        files.extend(sorted(shards.glob("*.cpp")))
    return files


def compare_files(expected_root: Path, actual_root: Path) -> tuple[bool, str]:
    expected_files = {
        file.relative_to(expected_root.parent): file for file in generated_files(expected_root)
    }
    actual_files = {
        file.relative_to(actual_root.parent): file for file in generated_files(actual_root)
    }
    if expected_files.keys() != actual_files.keys():
        expected = "\n".join(str(path) for path in sorted(expected_files))
        actual = "\n".join(str(path) for path in sorted(actual_files))
        return (
            False,
            "Generated catalog file set differs.\n"
            f"Committed files:\n{expected}\n\nRegenerated files:\n{actual}",
        )

    diffs: list[str] = []
    for relative in sorted(expected_files):
        expected = expected_files[relative].read_text(encoding="utf-8").splitlines()
        actual = actual_files[relative].read_text(encoding="utf-8").splitlines()
        if expected == actual:
            continue
        diffs.append(
            "\n".join(
                difflib.unified_diff(
                    expected,
                    actual,
                    fromfile=str(expected_files[relative]),
                    tofile=str(actual_files[relative]),
                    lineterm="",
                )
            )
        )
    return (not diffs, "\n".join(diffs))


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dataset", type=Path, default=DEFAULT_DATASET)
    parser.add_argument("--committed", type=Path, default=DEFAULT_COMMITTED)
    parser.add_argument(
        "--clang-format",
        type=Path,
        default=canonical_clang_format(),
        help=(
            "clang-format executable used to canonicalize regenerated C++ "
            "(version 22 required)"
        ),
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.clang_format is None:
        print("clang-format 22 is required to validate the generated C++ catalog")
        return 2
    try:
        version = subprocess.check_output(
            [str(args.clang_format), "--version"],
            stderr=subprocess.STDOUT,
            text=True,
        ).strip()
    except (OSError, subprocess.CalledProcessError) as error:
        print(f"Cannot query clang-format 22 executable {args.clang_format}: {error}")
        return 2
    major = re.search(r"\bclang-format version (\d+)(?:\.|\s|$)", version)
    if major is None or int(major.group(1)) != 22:
        print(
            "clang-format 22 is required to validate the generated C++ catalog; "
            f"{args.clang_format} reports {version!r}"
        )
        return 2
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
        subprocess.check_call(
            [
                str(args.clang_format),
                f"--style=file:{REPO_ROOT / '.clang-format'}",
                "-i",
                *(str(path) for path in generated_files(tmp_path)),
            ]
        )

        matches, diff = compare_files(args.committed, tmp_path)
        if matches:
            print("Pennylane inverse catalog matches committed source.")
            return 0

        print(diff)
        return 1


if __name__ == "__main__":
    sys.exit(main())
