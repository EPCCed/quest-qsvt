#!/usr/bin/env python3
"""Generate deterministic CLI fixtures used by the driver CTest suite."""

from __future__ import annotations

import json
import sys
from pathlib import Path

import h5py
import numpy as np


def write_state_vector(path: Path, amplitudes: np.ndarray) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with h5py.File(path, "w") as handle:
        dataset = handle.create_dataset("/state/vector", data=amplitudes)
        dataset.attrs["length"] = int(amplitudes.size)
        dataset.attrs["dtype"] = "real64"


def write_dense_matrix(path: Path, matrix: np.ndarray) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with h5py.File(path, "w") as handle:
        group = handle.create_group("/matrix")
        group.create_dataset("dense", data=matrix)
        group.attrs["shape"] = tuple(int(value) for value in matrix.shape)
        group.attrs["format"] = "dense"
        group.attrs["dtype"] = "float64"
        group.attrs["index_base"] = 0


def write_half_x_json(path: Path) -> None:
    payload = {
        "coefficients": [0.0, 0.5],
        "basis": "Monomial",
        "parameters": [],
        "minimum_order": 0,
    }
    path.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(f"Usage: {argv[0]} <output_dir>", file=sys.stderr)
        return 2

    out_dir = Path(argv[1]).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    write_half_x_json(out_dir / "half_x.json")
    write_state_vector(out_dir / "basis_2_0.h5", np.asarray([1.0, 0.0], dtype=np.float64))
    write_dense_matrix(out_dir / "identity_2.h5", np.eye(2, dtype=np.float64))
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
