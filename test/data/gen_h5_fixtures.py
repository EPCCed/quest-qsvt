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
from typing import Dict, Literal, Optional
import numpy as np
import scipy as sp
import h5py
from scipy.sparse import spmatrix, csc_matrix

def create_dense_file(path: Path, data: np.matrix,
                      *,
                      overwrite: bool = False,
                      compression: Literal["gzip", "lzf", None] = "gzip",
                      compression_opts: Optional[int] = 4,
                      ) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    m, n = data.shape
    ds_kwargs: Dict[str, object] = {}
    if compression is not None:
        ds_kwargs["compression"] = compression
        if compression == "gzip" and compression_opts is not None:
            ds_kwargs["compression_opts"] = int(compression_opts)
        ds_kwargs["chunks"] = True  # let h5py choose

    with h5py.File(path, "w") as f:
        g_matrix = f.create_group("matrix")
        g_matrix.create_dataset("dense", data=data, **ds_kwargs)
        g_matrix.attrs["shape"] = (int(m), int(n))
        g_matrix.attrs["format"] = "dense"
        g_matrix.attrs["dtype"] = str(data.dtype)
        g_matrix.attrs["index_base"] = 0


def create_sparse_file(
        path: Path,
        matrix: sp.sparse.csr_matrix | sp.sparse.csc_matrix,
        *,
        overwrite: bool = False,
        compression: Literal["gzip", "lzf", None] = "gzip",
        compression_opts: Optional[int] = 4,
) -> None:
    if matrix.getformat() not in {"csr", "csc"}:
        raise ValueError(f"fmt must be 'csr' or 'csc', got {matrix.getformat()!r}")
    path.parent.mkdir(parents=True, exist_ok=True)

    m, n = matrix.shape
    data = np.ascontiguousarray(matrix.data)
    indices = np.ascontiguousarray(matrix.indices)
    indptr = np.ascontiguousarray(matrix.indptr)

    ds_kwargs: Dict[str, object] = {}
    if compression is not None:
        ds_kwargs["compression"] = compression
        if compression == "gzip" and compression_opts is not None:
            ds_kwargs["compression_opts"] = int(compression_opts)
        ds_kwargs["chunks"] = True  # let h5py choose

    with h5py.File(path, "w") as f:
        g_matrix = f.create_group("matrix")
        g_matrix.create_dataset("data", data=data, **ds_kwargs)
        g_matrix.create_dataset("indices", data=indices, **ds_kwargs)
        g_matrix.create_dataset("indptr", data=indptr, **ds_kwargs)
        g_matrix.attrs["shape"] = (int(m), int(n))
        g_matrix.attrs["format"] = str(matrix.getformat())
        g_matrix.attrs["nnz"] = int(data.size)
        g_matrix.attrs["dtype"] = str(data.dtype)
        g_matrix.attrs["index_dtype"] = str(indices.dtype)
        g_matrix.attrs["indptr_dtype"] = str(indptr.dtype)
        g_matrix.attrs["index_base"] = 0

def main(argv: list[str]) -> int:
    h5_conf = h5py.get_config()
    h5_conf.complex_names = ('real', 'imag')
    if len(argv) != 2:
        print(f"Usage: {argv[0]} <output_dir>")
        return 2
    outdir = Path(argv[1])
    outdir.mkdir(parents=True, exist_ok=True)

    # Dense float64 2×3
    dense_f64 = np.matrix([[1.0, 2.0, 3.0], [4.0, 5.0, 6.0]], dtype=np.float64)
    create_dense_file(outdir / "dense_f64.h5", dense_f64)
    print(f"dense f64:\n{dense_f64}")

    # Dense complex128 2×2
    dense_c128 = np.matrix([[1.0 + 2.0j, 0.0 + 0.0j], [3.0 - 4.0j, 5.0 + 0.0j]], dtype=np.complex128)
    create_dense_file(outdir / "dense_c128.h5", dense_c128)
    print(f"dense c128:\n{dense_c128}")


    # Sparse CSR float64 (3×4)
    csr_data = np.array([10.0, 20.0, 30.0], dtype=np.float64)
    csr_indices = np.array([1, 0, 2], dtype=np.int32)
    csr_indptr = np.array([0, 1, 3, 3], dtype=np.int32)
    csr_mat = sp.sparse.csr_matrix((csr_data, csr_indices, csr_indptr), shape=(3, 4))
    create_sparse_file(outdir / "sparse_csr_f64.h5", csr_mat)

    print(f"sparse csr f64:\n{csr_mat}")


    # Sparse CSC complex64 (3×4)
    csc_data = np.array([1 + 1j, 2 - 1j, -3j], dtype=np.complex64)
    csc_indices = np.array([1, 0, 2], dtype=np.int64)
    csc_indptr = np.array([0, 1, 1, 3, 3], dtype=np.int64)
    csc_matrix = sp.sparse.csc_matrix((csc_data, csc_indices, csc_indptr), shape=(3, 4))
    create_sparse_file(outdir / "sparse_csc_c64.h5", csc_matrix)
    print(f"sparse CSC c64:\n{csc_matrix}")

    return 0

if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
