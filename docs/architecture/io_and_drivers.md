# IO and driver architecture

IO and drivers convert external data into the strong values used by the
backend-neutral libraries. They validate representation and workflow policy,
but they do not weaken encoding, phase, route, or QuEST admission. These
libraries are build-tree integration surfaces; the supported installed
application interface is the pair of executables described here.

This page maps the pipelines and major exclusivity rules. It intentionally
does not duplicate the command-by-command reference or full file schemas in
the user guides.

## IO components

`quest_qsvt::io_manager` is an in-tree umbrella over four focused libraries.
Its format registry reports HDF5 and JSON. None of these IO library targets is
exported from the installed CMake package.

### Matrix ingestion

`utils::reader::read_h5_matrix()` returns a `MatrixFormat` variant containing
dense or Eigen sparse matrices over real/complex 32/64-bit scalar types. The
reader:

1. opens the HDF5 file and requires the matrix group;
2. decides dense versus sparse from the format metadata and presence of the
   corresponding datasets, rejecting ambiguous or absent representations;
3. reads the two-dimensional shape and scalar-kind metadata;
4. dispatches the dense dataset directly, checking its exact shape; or
5. reads sparse data, indices, and pointer arrays, normalizes an admitted
   one-based index convention, detects/accepts CSR or CSC, validates pointer
   monotonicity and terminal count, checks every index bound, and constructs a
   compressed Eigen sparse matrix from triplets.

The driver boundary then explicitly converts any variant alternative to a
dense `Eigen::MatrixXcd`, because current block-encoding and solve construction
use that representation. Sparse ingestion therefore reduces external storage
and preserves a common error path; it does not promise sparse simulation all
the way through QSVT.

Matrix errors use the tagged `Error` variant. `IoError` distinguishes file/open
and generic read failures; `H5SparseError` distinguishes group, format, shape,
dtype, HDF5 read, pointer, length, and index failures. A legacy NPZ error enum
remains in the common taxonomy, but the public matrix entry point documented
here is HDF5. There is no MATLAB loader in the current tree.

### Tagged phase, control, and polynomial JSON

`read_json_input()` returns a four-alternative value:

- admitted `WxSymmetricPhases<double>`;
- admitted `WxLaurentPhases<double>`;
- paper-native generalized `phi`/`psi` arrays; or
- a polynomial definition with its basis, coefficients, parameters, and
  minimum order.

Classic input is recognized by its angle field and must carry a supported
convention tag. Parsing immediately calls the convention-specific phase
factory, so the returned alternative is already non-empty and finite rather
than a tagged but unchecked vector. Generalized input accepts `phi` and `psi`;
obsolete `theta` or `lambda` fields are rejected with an explicit migration
message. Polynomial bases remain strong enum alternatives and are converted by
the driver before synthesis.

Glaze supplies structural parsing, while semantic errors are returned as
diagnostic strings. The driver performs the later route-specific checks: equal
generalized-array lengths, polynomial finiteness/contractivity/parity,
multiplication compatibility, and classic-versus-generalized payload support.

### State vectors

The state-vector library reads and writes complex Eigen vectors. A read
requires the state dataset to be one-dimensional and checks its declared
stored length against the dataset extent and the returned payload size. It
accepts complex-128 amplitudes or promotes real-64 amplitudes to complex
values. The current implementation casts the HDF5 extent and length attribute
to `Eigen::Index` before comparing them; it does not separately check that the
source values are representable in that host index type. The driver then adds
workflow checks such as non-emptiness, finite norm, required normalization,
full-register length, or logical-data dimension.

Writes replace the destination with a complex-128 state dataset and matching
metadata. `StateIoError` keeps file/open, dataset, missing metadata, length,
dtype, read, and write failures distinct.

### Serialized block encodings

The block-encoding IO library stores/loads a canonical bundle containing
`U`, `PiL`, `PiR`, `alpha`, and original/padded geometry. IO validation checks
finite positive normalization, positive geometry, a square oracle, projector
row agreement, and logical/projector dimensions. Loading this representation
does not bypass transform admission: the driver supplies a source factory and
`create_projected_unitary_encoding()` still checks the oracle, isometries,
layouts, guarantees, and route contract.

`BlockEncodingIoError` distinguishes file/open, missing group/dataset/metadata,
invalid metadata, inconsistent shapes, and read/write failures.

### Vendored inverse catalog

`PennylaneInverseCatalog` exposes immutable inverse-polynomial families. A
selection validates the positive finite matrix condition number and one of the
supported requested error buckets, chooses the smallest catalog `kappa` bucket
that covers the condition number, and returns candidates from the requested
accuracy toward progressively looser supported errors.

The shared driver helper tries candidates in that explicit order. If NLFT
synthesis fails, it logs the relaxation path and retries the next family; an
exhausted selection remains an error. Each family carries exact coefficients,
degree, and the reciprocal scale needed to reconstruct a physical solution.
An explicit QSP input takes precedence, and a simultaneously supplied inverse
error option is reported as ignored.

## Shared driver infrastructure

`cli_driver` owns common postselection parsing, polynomial construction and
basis conversion, inverse selection/retry, dense matrix conversion, and error
labels. `QuestEnvGuard` initializes QuEST only when no environment is active
and registers process-exit finalization. It neither owns prepared resources nor
allows them to outlive the active environment: each workflow's local Qureg and
prepared owners are destroyed before the run returns.

The executable parsers use CLI11 for syntactic checks and mutual exclusions,
then build a typed `CliConfig`. The library entry points repeat important
workflow validation so a programmatic caller cannot bypass parser policy.

## QSVT driver

`qsvt_bin` requires exactly one workflow subcommand: `solve` or `embedded`.
Both select classic or generalized construction, but their data and output
semantics are different.

### `solve`

The solve workflow starts in original vector spaces rather than asking the
user to prepare an embedded register:

```text
parse config
  -> require matrix and exactly one RHS source
  -> load/densify A and validate full-rank square geometry by SVD
  -> use A^dagger as the reciprocal-SVT source and retain sigma bounds
  -> parse explicit QSP/polynomial input, or select/retry inverse catalog
  -> require the inverse/explicit polynomial to support the odd solve route
  -> construct projected encoding and classic or generalized transform
  -> prepare one resident circuit/transform
  -> normalize, pad, and embed b in the transform input layout
  -> execute; generalized solve records absolute postselection mass
  -> extract the subnormalised output layout, reconstruct scale, crop
  -> optionally write normalized state and/or reconstructed solution
```

The parser requires exactly one of a right-hand-side state file or an initial
state preset. The QSP input is optional: omission selects the catalog from the
measured condition number. Custom solve input must carry the scale needed to
undo its reciprocal polynomial unless a catalog family supplies that scale.
The workflow currently rejects rectangular, singular, and numerically
rank-deficient systems rather than presenting a least-squares interpretation.

Classic construction prepares the immutable standard circuit with the generic
executor. Generalized construction prepares the staged transform, and the
solve path deliberately leaves its successful postselected register
subnormalised. It extracts that logical block and reconstructs the physical
solution from the retained right-hand-side norm, source singular-value scale,
catalog/custom reciprocal scale, logical layout, and original column
dimension. The absolute success mass is therefore preserved through
extraction instead of being erased by conditioning. Conditioning is an
`embedded`-workflow option, not a solve step.

### `embedded`

The embedded workflow exposes the raw register boundary:

```text
parse config
  -> choose matrix or stored block encoding
  -> require explicit tagged QSP/GQSP/polynomial JSON
  -> choose full-register state, logical data state, or raw preset
  -> admit encoding, resolve classic/generalized route and postselection
  -> prepare circuit/transform and create exact-width Qureg
  -> load full amplitudes, embed logical data, or initialize preset
  -> execute and optionally condition generalized postselection
  -> optionally write final raw register amplitudes
```

Exactly one of `--matrix` and `--embedded-operator-file` is required. Exactly
one of full `--state-file`, logical `--data-state-file`, and `--init-state` is
required. The explicit QSP input is mandatory. A full state must match the
physical register; a data state is padded and embedded through the transform's
input layout. A preset initializes the raw register directly.

Classic QSVT rejects odd/even postselection. Generalized input resolves
`Auto`, direct Hermitian, Hermitianized, or multiplication through the admitted
controls and parity rules; the parser's strategy string does not force an
invalid route past the transform factory.

### MPI policy

All ranks execute the same application path and prepare rank-local resources;
non-root logs are disabled. The QSVT driver currently rejects the complete
`solve` workflow under distributed MPI because solution reconstruction needs a
full-state gather. It also rejects either output-state option and verbose
full-state reporting in any distributed workflow until rank-safe gather/write
support exists. An embedded run without those features may use the executor's
distributed path, subject to node-local dense-application limits.

## Hadamard driver

`hadamard_test_bin` always loads two normalized state inputs, `psi` and `phi`,
and selects one of three workflows. The coherent overlap implementation owns
prepared state loaders, the controlled circuit or staged transform, branch
projection resources, real/imaginary readout programs, and QuEST scratch
registers in one move-only prepared workflow. It reports absolute and retained-
mass-conditional probabilities separately.

### `standard`

The standard overlap path creates an immutable identity circuit of the state
dimension and passes it to `run_overlap()`. The Hadamard layer coherently loads
`phi` and `psi` on opposite interferometer branches, applies the controlled
unitary, and performs real and imaginary readout. The executable never needs a
matrix or phase payload for this mode.

### `matvec`

The matrix-vector path loads and densifies a matrix, constructs a monomial
standard-QSVT transform for that operator, and supplies its normalization to
the overlap workflow. Transform construction, generic preparation, and all
state/layout checks retain their ordinary admission boundaries; the driver
does not apply a classical matrix-vector product and then label it quantum.

### `qsvt-inverse`

The inverse-overlap path loads a full-rank square matrix and either parses an
explicit generalized/polynomial payload or chooses an inverse catalog family
from the measured condition number. It synthesizes and admits direct controls,
constructs a generalized transform (odd postselection by default), and uses
the controlled/relocated prepared-transform path so projections affect only
the active interferometer branch.

The explicit scale `C` participates in converting the observed signal to the
overlap estimate; an optional solution norm supplies an additional normalized
result. The prepared workflow preserves the probability ledger across
postselection rather than replacing absolute success mass with a conditional
probability. The conceptual derivation is in
[Hadamard overlap](../hadamard_overlap.md).

### Output and MPI behavior

The root rank prints the human summary and JSON report and may write the same
report to a requested file. Other ranks execute the same numerical workflow
with logging disabled. Unlike the QSVT solve driver, the Hadamard driver does
not perform full-state solution extraction or distributed state output; its
observable boundary is the overlap/probability report.

## Ownership and failure propagation

Every IO function returns `std::expected` or an equivalent typed result. The
drivers translate errors once at the application boundary, log context, and
return failure. Encoding, control, transform, preparation, execution,
postselection, and Hadamard errors retain their own structured causes rather
than being converted into a successful default value.

Prepared objects and Quregs are scoped inside the active-environment run.
Output is attempted only after successful execution and, where requested,
successful conditioning/extraction. A failed output write does not retroactively
make preparation or simulation partial, but the executable still returns
failure so automation cannot mistake missing output for success.

## Implementation evidence

IO behavior was checked against `src/io/{matrix_reader,json_reader,state_vector,block_encoding}`
headers, implementations, and leaf CMake files, plus
`src/io/io_manager.{hpp,cpp}`. Catalog ordering and retry behavior were checked
against `src/io/json_reader/src/pennylane_inverse_catalog.cpp` and
`src/driver/common/{include/cli_driver.hpp,src/cli_driver.cpp}`.

QSVT parsing and orchestration were checked against
`src/driver/qsvt/bin/qsvt_bin.cpp`, `src/driver/qsvt/include/qsvt_driver.hpp`,
and `src/driver/qsvt/src/{setup,polynomial,controls,build_specs,run}.cpp`.
Hadamard behavior was checked against
`src/driver/hadamard/{bin/hadamard_bin.cpp,include/hadamard_driver.hpp,src/hadamard_driver.cpp}`
and `src/qsvt_tools/{include/hadamard.hpp,src/hadamard.cpp}`.

Focused evidence is in `test/io/`, `test/driver/{qsvt,hadamard}/`, and
`test/qsvt_tools/hadamard/`. Those tests cover parser exclusivity, internal
config validation, state/layout dimensions, catalog fallback, route selection,
MPI policy, error formatting, prepared ownership, probability accounting, and
JSON/report behavior.
