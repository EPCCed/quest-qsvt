#!/usr/bin/env python3
"""
Generate NPZ fixtures for the test suite.

This script produces a handful of small dense and sparse matrices in the
SciPy/NumPy `.npz` format.  Each sparse file contains the four arrays
expected by SciPy (`data`, `indices`, `indptr`, `shape`) and a `dtype`
hint to disambiguate real vs complex.  Dense files contain a single
entry called `dense`.

Usage:
    python gen_npz_fixtures.py <output_dir>
"""

from __future__ import annotations
import sys
from pathlib import Path
import numpy as np
import scipy.sparse as sp
from typing import List

def save_dense_npz(path: Path, array: np.ndarray) -> None:
    """Save a dense matrix to an .npz file with key 'dense'."""
    path.parent.mkdir(parents=True, exist_ok=True)
    np.savez(path, dense=array)

def save_sparse_npz(path: Path, matrix: sp.spmatrix, dtype_hint: str) -> None:
    """Save a sparse matrix to an .npz file using SciPy-like keys."""
    path.parent.mkdir(parents=True, exist_ok=True)
    data = np.asarray(matrix.data)
    indices = np.asarray(matrix.indices)
    indptr = np.asarray(matrix.indptr)
    shape_arr = np.array(matrix.shape, dtype=np.int64)
    dtype_array = np.array(dtype_hint, dtype=object)
    np.savez(
        path,
        data=data,
        indices=indices,
        indptr=indptr,
        shape=shape_arr,
        dtype=dtype_array,
    )

def main(argv: List[str]) -> int:
    if len(argv) != 2:
        print(f"Usage: {argv[0]} <output_dir>")
        return 2

    outdir = Path(argv[1])
    outdir.mkdir(parents=True, exist_ok=True)

    # Dense float64 2×3
    dense64 = np.array([[1.0, 2.0, 3.0], [4.0, 5.0, 6.0]], dtype=np.float64)
    save_dense_npz(outdir / "dense_f64.npz", dense64)

    # Dense complex128 2×2
    densec128 = np.array([[1 + 2j, 0 + 0j], [3 - 4j, 5 + 0j]], dtype=np.complex128)
    save_dense_npz(outdir / "dense_c128.npz", densec128)

    # Sparse CSR float64 (3×4)
    csr_data = np.array([10.0, 20.0, 30.0], dtype=np.float64)
    csr_indices = np.array([1, 0, 2], dtype=np.int64)
    csr_indptr = np.array([0, 1, 3, 3], dtype=np.int64)
    csr = sp.csr_matrix((csr_data, csr_indices, csr_indptr), shape=(3, 4))
    save_sparse_npz(outdir / "sparse_csr_f64.npz", csr, "float64")

    # Sparse CSC complex64 (3×4)
    csc_data = np.array([1 + 1j, 2 - 1j, -3j], dtype=np.complex64)
    csc_indices = np.array([1, 0, 2], dtype=np.int64)
    csc_indptr = np.array([0, 1, 1, 3, 3], dtype=np.int64)
    csc = sp.csc_matrix((csc_data, csc_indices, csc_indptr), shape=(3, 4))
    save_sparse_npz(outdir / "sparse_csc_c64.npz", csc, "complex64")

    return 0

if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
