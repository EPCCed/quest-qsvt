#!/usr/bin/env python3
"""Regenerate oracle fixtures in a temp directory and fail on drift."""

from __future__ import annotations

import argparse
import difflib
import json
import math
import sys
import tempfile
from pathlib import Path

FIXTURE_FILES = (
    "classic_half_x_pows.json",
    "generalized_half_x_pows.json",
    "pyqsp_wx_conventions.json",
)

# Pinned source versions still differ at roundoff across native math libraries
# and compiler builds. Keep inputs/metadata exact and allow only computed
# results to vary by 64 binary64 epsilons (about 1.4e-14 at unit scale).
RESULT_TOLERANCE = 64 * sys.float_info.epsilon
ANGLE_FIELDS = {"angles", "pyqsp_angles", "nlft_qsp_angles"}
SAMPLE_FIELDS = {"samples", "pyqsp_samples", "nlft_qsp_samples"}


def fixtures_match(expected: object, actual: object, path: tuple = ()) -> bool:
    if type(expected) is not type(actual):
        return False
    if isinstance(expected, dict):
        return expected.keys() == actual.keys() and all(
            fixtures_match(value, actual[key], (*path, key))
            for key, value in expected.items()
        )
    if isinstance(expected, list):
        return len(expected) == len(actual) and all(
            fixtures_match(left, right, (*path, index))
            for index, (left, right) in enumerate(zip(expected, actual))
        )
    if isinstance(expected, float):
        if not (math.isfinite(expected) and math.isfinite(actual)):
            return False
        computed_result = (
            path[-1:] == ("max_target_error",)
            or (len(path) >= 2 and path[-2] in ANGLE_FIELDS)
            or (len(path) >= 3 and path[-3] in SAMPLE_FIELDS and path[-1] == "value")
        )
        if computed_result:
            return math.isclose(expected, actual, rel_tol=RESULT_TOLERANCE,
                                abs_tol=RESULT_TOLERANCE)
    return expected == actual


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
    import gen_qsp_oracles as oracle_gen
    import gen_pyqsp_convention_oracles as convention_gen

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
            if fixtures_match(load_json(expected), load_json(actual)):
                continue
            print(diff_text(expected, actual))
            failed = True

    if failed:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
