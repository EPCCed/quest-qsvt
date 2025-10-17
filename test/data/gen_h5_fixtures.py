#!/usr/bin/env python3
"""
Generate HDF5 fixtures for the test suite.

Each dense file stores a matrix under `/matrix/dense` with attributes
`shape`, `format` ("dense"), `dtype` and `index_base`.  Each sparse file
stores `/matrix/{data,indices,indptr}` and similar attributes.

Usage:
    python gen_h5_fixtures.py <output_dir>
"""

from __future__ import annotations
import sys
from pathlib import Path
from typing import Tuple
import numpy as np
import h5py

def create_dense_file(path: Path, data: np.ndarray) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with h5py.File(path, "w") as f:
        grp = f.create_group("matrix")
        grp.attrs["shape"] = np.array(data.shape, dtype=np.int64)
        grp.attrs["format"] = "dense"
        grp.attrs["dtype"] = str(data.dtype)
        grp.attrs["index_base"] = np.int64(0)
        grp.create_dataset("dense", data=data, dtype=data.dtype)

def create_sparse_file(
        path: Path,
        shape: Tuple[int, int],
        fmt: str,
        data: np.ndarray,
        indices: np.ndarray,
        indptr: np.ndarray,
) -> None:
    if fmt not in {"csr", "csc"}:
        raise ValueError(f"fmt must be 'csr' or 'csc', got {fmt!r}")
    path.parent.mkdir(parents=True, exist_ok=True)
    with h5py.File(path, "w") as f:
        grp = f.create_group("matrix")
        grp.attrs["shape"] = np.array(shape, dtype=np.int64)
        grp.attrs["format"] = fmt
        grp.attrs["dtype"] = str(data.dtype)
        grp.attrs["index_base"] = np.int64(0)
        grp.create_dataset("data", data=data, dtype=data.dtype)
        grp.create_dataset("indices", data=indices, dtype=indices.dtype)
        grp.create_dataset("indptr", data=indptr, dtype=indptr.dtype)

def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(f"Usage: {argv[0]} <output_dir>")
        return 2
    outdir = Path(argv[1])
    outdir.mkdir(parents=True, exist_ok=True)

    # Dense float64 2×3
    dense_f64 = np.array([[1.0, 2.0, 3.0], [4.0, 5.0, 6.0]], dtype=np.float64)
    create_dense_file(outdir / "dense_f64.h5", dense_f64)

    # Dense complex128 2×2
    dense_c128 = np.array([[1 + 2j, 0 + 0j], [3 - 4j, 5 + 0j]], dtype=np.complex128)
    create_dense_file(outdir / "dense_c128.h5", dense_c128)

    # Sparse CSR float64 (3×4)
    csr_data = np.array([10.0, 20.0, 30.0], dtype=np.float64)
    csr_indices = np.array([1, 0, 2], dtype=np.int64)
    csr_indptr = np.array([0, 1, 3, 3], dtype=np.int64)
    create_sparse_file(outdir / "sparse_csr_f64.h5", (3, 4), "csr",
                       csr_data, csr_indices, csr_indptr)

    # Sparse CSC complex64 (3×4)
    csc_data = np.array([1 + 1j, 2 - 1j, -3j], dtype=np.complex64)
    csc_indices = np.array([1, 0, 2], dtype=np.int64)
    csc_indptr = np.array([0, 1, 1, 3, 3], dtype=np.int64)
    create_sparse_file(outdir / "sparse_csc_c64.h5", (3, 4), "csc",
                       csc_data, csc_indices, csc_indptr)

    return 0

if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
