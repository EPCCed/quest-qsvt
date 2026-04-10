#!/usr/bin/env python3
"""Generate committed external-oracle fixtures for offline QSP tests."""

from __future__ import annotations

import argparse
import contextlib
import io
import json
from pathlib import Path

import numpy as np
from nlft_qsp import qsp as nlft_qsp
from nlft_qsp.poly import Polynomial
from pyqsp.angle_sequence import QuantumSignalProcessingPhases
from pyqsp.response import ComputeQSPResponse

REGEN_CMD = (
    'env UV_CACHE_DIR="$PWD/.cache/uv" uv run --with pyqsp '
    '--with git+https://github.com/LorenzoLaneve/nlft-qsp '
    'python test/data/gen_qsp_oracles.py'
)
CLASSIC_GRID = np.linspace(-1.0, 1.0, 81)
INVERSE_GRID = np.concatenate(
    (np.linspace(-1.0, -0.5, 21), np.linspace(0.5, 1.0, 21))
)
INVERSE_SCALE = 0.21
DEFAULT_INV_PATH = (
    Path(__file__).resolve().parents[1]
    / ".."
    / "src"
    / "polynomials"
    / "default_inverse_2507.15537_kappa2_degree15_monomial_scaled.json"
).resolve()


def half_pow(degree: int) -> list[float]:
    coeffs = [0.0] * (degree + 1)
    coeffs[degree] = 0.5
    return coeffs


def to_chebyshev(coeffs: list[float]) -> list[float]:
    cheb = np.polynomial.chebyshev.poly2cheb(np.asarray(coeffs, dtype=float))
    return [float(value) for value in cheb.tolist()]


def sample_points(xs: np.ndarray, values: list[float]) -> list[dict[str, float]]:
    return [
        {"x": float(x), "value": float(value)}
        for x, value in zip(xs.tolist(), values, strict=True)
    ]


def solve_pyqsp(cheb: list[float]) -> list[float]:
    capture = io.StringIO()
    with contextlib.redirect_stdout(capture):
        full, _, _ = QuantumSignalProcessingPhases(
            np.asarray(cheb, dtype=float),
            signal_operator="Wx",
            method="sym_qsp",
            chebyshev_basis=True,
        )
    return [float(value) for value in np.asarray(full).tolist()]


def sample_wx_u00(phases: list[float], xs: np.ndarray) -> np.ndarray:
    return ComputeQSPResponse(
        np.asarray(xs, dtype=float),
        np.asarray(phases, dtype=float),
        signal_operator="Wx",
        sym_qsp=True,
    )["pdat"]


def classic_case(degree: int) -> dict[str, object]:
    monomial = half_pow(degree)
    cheb = to_chebyshev(monomial)

    py_angles = solve_pyqsp(cheb)
    py_action = [float(value.imag) for value in sample_wx_u00(py_angles, CLASSIC_GRID)]

    nlft_angles = [float(value) for value in nlft_qsp.chebqsp_solve(cheb).phi]
    nlft_action = [float(value.real) for value in sample_wx_u00(nlft_angles, CLASSIC_GRID)]

    return {
        "name": f"half_x_pow_{degree}",
        "degree": degree,
        "monomial_coefficients": monomial,
        "chebyshev_coefficients": cheb,
        "pyqsp_angles": py_angles,
        "nlft_qsp_angles": nlft_angles,
        "pyqsp_samples": sample_points(CLASSIC_GRID, py_action),
        "nlft_qsp_samples": sample_points(CLASSIC_GRID, nlft_action),
    }


def generalized_case(degree: int) -> dict[str, object]:
    monomial = half_pow(degree)
    cheb = to_chebyshev(monomial)

    gqsp_fit = nlft_qsp.gqsp_solve(Polynomial(monomial, 0))
    oracle_poly, _ = gqsp_fit.polynomials()
    action = [float(complex(oracle_poly(float(x))).real) for x in CLASSIC_GRID]

    return {
        "name": f"half_x_pow_{degree}",
        "solver": "gqsp_solve",
        "degree": degree,
        "monomial_coefficients": monomial,
        "chebyshev_coefficients": cheb,
        "phi": [float(value) for value in gqsp_fit.phi],
        "theta": [float(value) for value in gqsp_fit.theta],
        "lambda": float(gqsp_fit.lbd),
        "safety_scale": 0.0,
        "min_abs_x": 0.0,
        "samples": sample_points(CLASSIC_GRID, action),
    }


def default_inverse_case() -> dict[str, object]:
    monomial = json.loads(DEFAULT_INV_PATH.read_text())["coefficients"]
    cheb = to_chebyshev(monomial)

    # The package's gqsp_solve rejects this near-boundary reciprocal fit, but
    # qsvt_solve still provides a consistent external action oracle.
    qsvt = nlft_qsp.qsvt_solve(cheb)
    cheb_qsp = qsvt.to_chebqsp()
    action = [float(value.real) for value in sample_wx_u00(
        [float(angle) for angle in cheb_qsp.phi], INVERSE_GRID
    )]

    return {
        "name": "default_inverse_kappa2_degree15",
        "solver": "qsvt_solve",
        "degree": len(monomial) - 1,
        "monomial_coefficients": [float(value) for value in monomial],
        "chebyshev_coefficients": cheb,
        "phi": [],
        "theta": [],
        "lambda": 0.0,
        "safety_scale": INVERSE_SCALE,
        "min_abs_x": 0.5,
        "samples": sample_points(INVERSE_GRID, action),
    }


def classic_fixture() -> dict[str, object]:
    return {
        "generator": REGEN_CMD,
        "grid_size": int(CLASSIC_GRID.size),
        "cases": [classic_case(degree) for degree in range(1, 6)],
    }


def generalized_fixture() -> dict[str, object]:
    return {
        "generator": REGEN_CMD,
        "cases": [
            *[generalized_case(degree) for degree in range(1, 6)],
            default_inverse_case(),
        ],
    }


def write_json(path: Path, payload: dict[str, object]) -> None:
    path.write_text(json.dumps(payload, indent=2) + "\n")


def write_fixtures(out_dir: Path) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    write_json(out_dir / "classic_half_x_pows.json", classic_fixture())
    write_json(out_dir / "generalized_half_x_pows.json", generalized_fixture())


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "out_dir",
        nargs="?",
        default=Path(__file__).with_name("qsp_oracles"),
        type=Path,
        help="Destination directory for committed oracle fixtures.",
    )
    args = parser.parse_args()
    write_fixtures(args.out_dir)


if __name__ == "__main__":
    main()
