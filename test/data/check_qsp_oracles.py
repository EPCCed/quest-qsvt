#!/usr/bin/env python3
"""Regenerate oracle fixtures in a temp directory and fail on drift."""

from __future__ import annotations

import argparse
import difflib
import json
import tempfile
from pathlib import Path

import gen_qsp_oracles as oracle_gen
import gen_pyqsp_convention_oracles as convention_gen

FIXTURE_FILES = (
    "classic_half_x_pows.json",
    "generalized_half_x_pows.json",
    "pyqsp_wx_conventions.json",
)


def load_json(path: Path) -> object:
    return json.loads(path.read_text())


def diff_text(expected: Path, actual: Path) -> str:
    return "".join(
        difflib.unified_diff(
            expected.read_text().splitlines(keepends=True),
            actual.read_text().splitlines(keepends=True),
            fromfile=str(expected),
            tofile=str(actual),
        )
    )


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "oracle_dir",
        nargs="?",
        default=Path(__file__).with_name("qsp_oracles"),
        type=Path,
        help="Directory containing the committed oracle fixtures.",
    )
    args = parser.parse_args()

    failed = False
    with tempfile.TemporaryDirectory(prefix="qsp_oracles_") as tmp_name:
        tmp_dir = Path(tmp_name)
        oracle_gen.write_fixtures(tmp_dir)
        (tmp_dir / "pyqsp_wx_conventions.json").write_text(
            json.dumps(convention_gen.fixture(), indent=2) + "\n"
        )

        for name in FIXTURE_FILES:
            expected = args.oracle_dir / name
            actual = tmp_dir / name
            if not expected.exists():
                print(f"Missing committed fixture: {expected}")
                failed = True
                continue
            if load_json(expected) == load_json(actual):
                continue
            print(diff_text(expected, actual))
            failed = True

    if failed:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
