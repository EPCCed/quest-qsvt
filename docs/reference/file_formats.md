# File formats

The drivers accept HDF5 for matrices, states, and serialized block encodings,
and JSON for phases, generalized controls, and polynomial definitions. Reader
validation establishes structural integrity. Transform and workflow factories
then add normalization, geometry, parity, numerical, and route checks.

## Matrix HDF5

All matrix files use a root `/matrix` group with these attributes:

| Attribute | Type | Meaning |
|---|---|---|
| `shape` | two signed 64-bit integers | Logical rows and columns. |
| `dtype` | string | Scalar representation. Missing metadata currently defaults to `float64`. |
| `format` | string, optional | `dense`, `csr`, or `csc`. |

The reader returns a variant of dense or Eigen sparse matrices over `float`,
`double`, `complex<float>`, and `complex<double>`. Drivers explicitly densify
that result before current block-encoding construction.

### Dense representation

Store values in `/matrix/dense`. Its two-dimensional extent must equal the
declared shape. The reader selects dense form when `format` is `dense` or the
dense dataset is present. A file that simultaneously looks dense and sparse is
rejected as ambiguous.

### Sparse representation

CSR and CSC use one-dimensional datasets:

```text
/matrix/data
/matrix/indices
/matrix/indptr
```

`data.size()` must equal `indices.size()`. `indptr` must be non-empty,
nondecreasing, and end at the number of stored values. Every index must be in
the appropriate inner-dimension range. `index_base`, when present, may state a
one-based convention; the value `1` is normalized by subtracting one from
indices and pointers. Other values receive no such normalization.

Format may be forced with `format=csr` or `format=csc`. Without it, pointer
length is tested for CSR first (`rows + 1`) and then CSC (`columns + 1`). An
untagged square CSC payload therefore also matches the first test and is read
as CSR; it is not diagnosed as ambiguous. Producers of square CSC data should
always write `format=csc`. A shape whose pointer length matches neither
dimension is rejected.

`indices` and `indptr` are currently requested and retained as signed 32-bit
integer vectors. HDF5 may convert a compatible stored integer type during that
read, but the reader implements no second signed-64-bit read or fallback and
does not preserve a 64-bit index width.

### Matrix dtype behavior

Canonical names are `float32`, `float64`, `complex64`, and `complex128`. The
current parser also recognizes short aliases by substring (`f4`, `f8`, `c8`,
and `c16`) and the real names `real32`/`real64`. Any value not recognized as
complex-128, complex-64, or real-32 follows the reader's real-64 fallback.
Producers should write a canonical name; the fallback is compatibility
behavior, not a recommendation to invent dtype strings.

Matrix failures use the `Error` variant. `IoError` covers file/open and generic
read failures. `H5SparseError` covers missing group, representation detection,
shape, dtype, HDF5 reads, pointer, length, bound, and shape-consistency errors.

## State-vector HDF5

A state file contains one one-dimensional dataset:

```text
/state/vector
```

The dataset must carry both attributes:

| Attribute | Type | Contract |
|---|---|---|
| `length` | signed 64-bit integer | Nonnegative and exactly equal to the dataset extent. |
| `dtype` | string | `complex128`/`c16` or `real64`/`float64`/`f8`, case-insensitive. |

Real values are promoted to complex amplitudes. Other dtypes are rejected.
The reader verifies rank, metadata length, extent, and returned payload size.
It currently casts HDF5 extent and the declared length to `Eigen::Index`
without a separate host-representability check.

The writer replaces the destination with canonical complex-128 data and a
matching length. Workflow-level checks then require finite nonzero norm,
normalization, and the exact logical or physical dimension appropriate to the
selected option.

`StateIoError` distinguishes missing file, open failure, missing dataset,
missing attributes, length mismatch, unsupported dtype, read failure, and
write failure.

## Serialized block encoding

The embedded QSVT workflow can load a canonical block encoding from this
group:

```text
/block_encoding/U
/block_encoding/PiL
/block_encoding/PiR
```

All three datasets are complex matrices. `/block_encoding` carries:

- `alpha`, a finite positive floating-point normalization;
- `original_rows` and `original_cols`, positive signed 64-bit geometry; and
- `padded_rows` and `padded_cols`, positive signed 64-bit geometry no smaller
  than the original dimensions.

`U` must be square, have power-of-two dimension, and be large enough for the
padded row-plus-column construction. `PiL` and `PiR` have the same row count as
`U`; their column counts equal `padded_rows` and `padded_cols`, respectively.

The IO reader checks metadata and shapes, not numerical unitarity or isometry.
The projected-encoding factory performs those proofs and validates layouts and
guarantees before a transform can be built. `BlockEncodingIoError` preserves
file, group, dataset, metadata, shape, read, and write categories.

## QSP and polynomial JSON

`read_json_input()` returns one of four strong alternatives. The shapes are
disjoint by content.

### Tagged classic phases

```json
{
  "convention": "pyqsp-wx-symmetric",
  "angles": [0.1, -0.2, 0.1]
}
```

Supported convention values are `pyqsp-wx-symmetric` and
`pyqsp-wx-laurent`. `convention` is required whenever `angles` is present.
Both require a non-empty finite array. Symmetric phases are also checked for
symmetry modulo \f$2\pi\f$ within the factory tolerance.

### Generalized paper-native angles

```json
{
  "phi": [0.2, -0.1],
  "psi": [0.4, 0.3]
}
```

The reader parses `phi` and `psi`; the driver later requires non-empty arrays
of equal length and builds explicit generalized controls. Inputs containing
`theta` or `lambda` are rejected with a migration diagnostic so incompatible
angle semantics are not silently accepted.

### Polynomial definition

```json
{
  "coefficients": [1.0, 0.0, -0.5],
  "basis": "Chebyshev",
  "parameters": [],
  "minimum_order": 0
}
```

Supported case-sensitive basis names are `Monomial`, `Chebyshev`, `Hermite`,
`Laguerre`, `Jacobi`, and `Laurent`. Defaults are Chebyshev basis, no
parameters, and minimum order zero. The driver requires coefficients, applies
the basis parameter rules described in the
[QSP synthesis guide](../guides/qsp_synthesis.md#polynomial-admission), and
runs NLFT synthesis. JSON numbers are real; complex targets are available
through the C++ polynomial API or paper-native generalized controls.

Reader failures are diagnostic strings because Glaze structural errors and
phase-factory semantic errors share one result. Applications should treat the
text as human diagnostics rather than a stable machine-readable enum.

## Vendored inverse catalog

The catalog contains 21 families formed from \f$\kappa\f$ values
`5`, `50`, `100`, `250`, `500`, `1000`, and `1500`, each with error buckets
`0.001`, `0.01`, and `0.1`. Selection requires a positive finite measured
condition number and one supported error value (matched within the catalog's
numeric tolerance). It chooses the smallest covering \f$\kappa\f$ and exposes
candidates from the requested error toward looser buckets.

Each family records coefficients, degree, error, \f$\kappa\f$, and reciprocal
scale. Drivers retry only after synthesis failure and never change the selected
\f$\kappa\f$ while relaxing error. If no bucket covers the matrix, or all
candidates fail synthesis, the workflow fails explicitly.

The canonical source dataset is installed under
`share/quest_qsvt/pennylane/inverse/inverse.h5`. Generated compiled tables are
the runtime selection source; the catalog verification target regenerates them
in a temporary directory from the dataset and compares exact output.
