#!/usr/bin/env python3
"""Generate py-qsp 0.2.0 Wx convention fixtures without project dependencies."""

from __future__ import annotations

import argparse
import contextlib
import importlib.metadata
import io
import json
from pathlib import Path

import numpy as np
from pyqsp.angle_sequence import QuantumSignalProcessingPhases
from pyqsp.response import ComputeQSPResponse

REGEN_CMD = (
    "uv run --no-project --with pyqsp==0.2.0 "
    "python test/data/gen_pyqsp_convention_oracles.py"
)
SAMPLE_GRID = np.linspace(-1.0, 1.0, 9)

CASES = (
    ("constant", [0.25]),
    ("monomial_x", [0.0, 0.5]),
    ("monomial_x2", [0.25, 0.0, 0.25]),
    ("monomial_x3", [0.0, 0.3, 0.0, 0.1]),
    ("multiterm_even", [0.2, 0.0, 0.3, 0.0, 0.1]),
    ("multiterm_odd", [0.0, 0.25, 0.0, 0.15]),
)


def solve(coefficients: list[float], method: str) -> list[float]:
    # py-qsp 0.2.0's symmetric solver reduces an empty odd coefficient slice
    # for degree zero. The one-phase Wx solution follows its documented
    # imag(U00) response directly.
    if method == "sym_qsp" and len(coefficients) == 1:
        return [float(np.arcsin(coefficients[0]))]
    if method == "laurent" and len(coefficients) == 1:
        return [float(np.arccos(coefficients[0]))]
    capture = io.StringIO()
    kwargs = {
        "signal_operator": "Wx",
        "method": method,
    }
    if method == "sym_qsp":
        kwargs["chebyshev_basis"] = True
    with contextlib.redirect_stdout(capture):
        result = QuantumSignalProcessingPhases(
            np.asarray(coefficients, dtype=float), **kwargs
        )
    phases = result[0] if method == "sym_qsp" else result
    return [float(value) for value in np.asarray(phases).tolist()]


def make_case(
    name: str, coefficients: list[float], convention: str
) -> dict[str, object]:
    symmetric = convention == "pyqsp-wx-symmetric"
    phases = solve(coefficients, "sym_qsp" if symmetric else "laurent")
    response = ComputeQSPResponse(
        SAMPLE_GRID,
        np.asarray(phases),
        signal_operator="Wx",
        sym_qsp=symmetric,
    )["pdat"]
    values = response.imag if symmetric else response.real
    target = np.polynomial.chebyshev.chebval(SAMPLE_GRID, coefficients)
    return {
        "name": name,
        "convention": convention,
        "response": "imag-u00" if symmetric else "x-basis-expectation",
        "degree": len(coefficients) - 1,
        "chebyshev_coefficients": coefficients,
        "angles": phases,
        "samples": [
            {"x": float(x), "value": float(value)}
            for x, value in zip(SAMPLE_GRID.tolist(), values.tolist(), strict=True)
        ],
        "max_target_error": float(np.max(np.abs(values - target))),
    }


def fixture() -> dict[str, object]:
    version = importlib.metadata.version("pyqsp")
    if version != "0.2.0":
        raise RuntimeError(f"expected pyqsp 0.2.0, found {version}")
    return {
        "generator": REGEN_CMD,
        "pyqsp_version": version,
        "grid_size": int(SAMPLE_GRID.size),
        "cases": [
            make_case(name, coefficients, convention)
            for convention in ("pyqsp-wx-symmetric", "pyqsp-wx-laurent")
            for name, coefficients in CASES
        ],
    }


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "output",
        nargs="?",
        type=Path,
        default=Path(__file__).with_name("qsp_oracles")
        / "pyqsp_wx_conventions.json",
    )
    args = parser.parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(fixture(), indent=2) + "\n")


if __name__ == "__main__":
    main()
