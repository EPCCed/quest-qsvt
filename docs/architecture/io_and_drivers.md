# IO and driver architecture

The IO and driver libraries convert external data into the typed values used by
the backend-neutral libraries. They check the representation of the data and
the rules of each workflow, but never relax the validation of encodings,
phases, routes or QuEST preparation. They are internal to the build tree; the
installed interface they support is the pair of programs described here.

This page describes the data flow of the workflows and their main rules. The
options of each command and the file formats are documented in the user
guides and references, and are not repeated here.

## IO components

`quest_qsvt::io_manager` groups four smaller libraries within the build tree,
and its format registry reports HDF5 and JSON. None of these IO targets is
exported by the installed CMake package.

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

The driver then converts whichever alternative was read into a dense
`Eigen::MatrixXcd`, the representation used to construct block encodings and
solves. Reading sparse matrices therefore saves space in the input files and
shares the error handling, but the simulation itself is not sparse.

Matrix errors use the tagged `Error` variant. `IoError` distinguishes file/open
and generic read failures; `H5SparseError` distinguishes group, format, shape,
dtype, HDF5 read, pointer, length, and index failures. A legacy NPZ error enum
remains in the common taxonomy, but the public matrix entry point documented
here is HDF5.

### Tagged phase, control, and polynomial JSON

`read_json_input()` returns a four-alternative value:

- admitted `WxSymmetricPhases<double>`;
- admitted `WxLaurentPhases<double>`;
- paper-native generalized `phi`/`psi` arrays; or
- a polynomial definition with its basis, coefficients, parameters, and
  minimum order.

Classic input is recognized by its angle field and must carry a supported
convention tag. The parser calls the phase factory for that convention at once,
so the value returned has already been checked to be non-empty and finite.
Generalized input uses `phi` and `psi`; the obsolete `theta` and `lambda` fields
are rejected with a message explaining the change. Polynomial bases remain
enumerated values and are converted by the driver before synthesis.

Glaze parses the structure, and semantic errors are returned as messages. The
driver then makes the checks that depend on the route: equal lengths of the
generalized arrays; finiteness, contractivity and parity of polynomials;
compatibility with the multiplication route; and whether the payload suits the
classic or the generalized method.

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

### Vendored inverse catalogue

`PennylaneInverseCatalog` provides immutable families of inverse polynomials. A
selection checks that the condition number of the matrix is positive and finite
and that the requested error bucket is supported, chooses the smallest
condition-number bucket covering the matrix, and returns candidates from the
requested accuracy towards progressively looser ones.

The shared driver code tries the candidates in that order: if NLFT synthesis
fails, it logs the relaxation and tries the next family, and reports an error
once all are exhausted. Each family carries its exact coefficients, its degree
and the reciprocal scale needed to reconstruct a physical solution. Explicit
QSP input takes precedence, and an inverse error option given at the same time
is reported as ignored.

## Shared driver infrastructure

`cli_driver` contains the code common to both programs: parsing of
postselection modes, construction and basis conversion of polynomials,
selection of and retries within the inverse catalogue, conversion to dense
matrices, and error labels. `QuestEnvGuard` initialises QuEST only if no
environment is active, and arranges for it to be finalised when the process
exits. It owns no prepared resources and does not let them outlive the
environment: each workflow destroys its registers and prepared objects before
returning.

The programs use CLI11 for syntax and mutually exclusive options, and then
build a typed `CliConfig`. The library entry points repeat the important
checks, so that a caller using the library directly cannot bypass the rules
enforced by the parser.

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

The parser requires exactly one of a right-hand-side state file and an initial
state preset. QSP input is optional; without it, a catalogue family is chosen
from the measured condition number. Explicit input must supply the scale
needed to undo its reciprocal polynomial, which a catalogue family provides
itself. Rectangular, singular and numerically rank-deficient systems are
currently rejected rather than given a least-squares interpretation.

The classic method prepares the immutable standard circuit with the general
executor, and the generalized method prepares the staged transform. In `solve`,
the postselected register is left unnormalized after a successful run; the
logical block is extracted and the physical solution reconstructed from the
norm of the right-hand side, the scale of the source singular values, the
reciprocal scale of the catalogue or explicit input, the logical layout and the
original number of columns. The absolute success probability is thus carried
through the extraction rather than lost by conditioning, which is available
only in the `embedded` workflow.

### `embedded`

The embedded workflow gives direct access to the raw register:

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

Exactly one of `--matrix` and `--embedded-operator-file` is required, as is
exactly one of the full `--state-file`, the logical `--data-state-file` and
`--init-state`, and explicit QSP input is mandatory. A full state must match the
physical register, a data state is padded and embedded according to the input
layout of the transform, and a preset initialises the raw register directly.

Classic QSVT rejects odd and even postselection. For generalized input, `Auto`,
direct Hermitian, Hermitianized or multiplication is resolved from the
validated controls and the parity rules; the strategy named on the command line
cannot force an invalid route past the transform factory.

### MPI policy

Every rank runs the same code and prepares its own resources, and only the root
rank logs. Under MPI the QSVT driver currently rejects the `solve` workflow,
since reconstructing the solution needs the full state to be gathered, and in
any distributed workflow it rejects both output options and verbose reporting of
the full state, until gathering and writing can be done safely across ranks.
An embedded run without these features may use the executor's distributed
path, within the limits on dense operations local to each node.

## Hadamard driver

`hadamard_test_bin` always loads two normalized states, `psi` and `phi`, and
runs one of three workflows. The coherent overlap computation holds the
prepared state loaders, the controlled circuit or staged transform, the
resources for projecting a branch, the programs reading the real and imaginary
parts, and QuEST scratch registers, in a single prepared object that can be
moved but not copied. Absolute probabilities and probabilities conditional on
the retained branch are reported separately.

### `standard`

The standard workflow creates an immutable identity circuit of the dimension
of the states and passes it to `run_overlap()`. The Hadamard layer loads `phi`
and `psi` coherently on the two branches of the interferometer, applies the
controlled unitary and reads out the real and imaginary parts. No matrix or
phases are needed.

### `matvec`

The matrix–vector workflow reads a matrix, converts it to dense form,
constructs the standard QSVT of the monomial \f$x\f$ for it and passes its
normalization to the overlap computation. Construction of the transform,
preparation and all checks on states and layouts proceed as usual; the driver
does not compute a classical matrix–vector product and present it as the
result.

### `qsvt-inverse`

The inverse-overlap workflow reads a square matrix of full rank and either
parses explicit generalized controls or a polynomial, or chooses a family from
the inverse catalogue according to the measured condition number. It
synthesizes and validates direct controls, constructs a generalized transform
(with odd postselection by default), and prepares it in controlled and relocated
form, so that the projections act only on the active branch of the
interferometer.

The scale `C` enters the conversion of the observed signal into the overlap
estimate, and an optional solution norm gives an additional normalized result.
Probabilities are tracked as absolute values through the postselection rather
than replaced by conditional ones; the derivation is given in the
[Hadamard guide](../guides/hadamard.md).

### Output and MPI behaviour

The root rank prints the readable summary and the JSON report, and can write
the latter to a file; the other ranks perform the same computation without
logging. Unlike `qsvt_bin solve`, the Hadamard program neither extracts a
solution from the full state nor writes states, so its only output is the
report of overlaps and probabilities.

## Ownership and failure propagation

Every IO function returns `std::expected` or an equivalent typed result. The
drivers translate errors once, at the top level of the program, log the
context and return failure. Errors from encodings, controls, transforms,
preparation, execution, postselection and the Hadamard layer keep their own
structured causes and are never replaced by a default value.

Prepared objects and registers live within the run of the active environment.
Output is written only after a successful execution and, where requested, a
successful conditioning or extraction. A failure to write the output does not
undo the preparation or simulation, but the program still exits with failure,
so that scripts cannot mistake missing output for success.

## Sources in the code

IO behaviour was checked against `src/io/{matrix_reader,json_reader,state_vector,block_encoding}`
headers, implementations, and leaf CMake files, plus
`src/io/io_manager.{hpp,cpp}`. Catalogue ordering and retry behaviour were checked
against `src/io/json_reader/src/pennylane_inverse_catalog.cpp` and
`src/driver/common/{include/cli_driver.hpp,src/cli_driver.cpp}`.

QSVT parsing and orchestration were checked against
`src/driver/qsvt/bin/qsvt_bin.cpp`, `src/driver/qsvt/include/qsvt_driver.hpp`,
and `src/driver/qsvt/src/{setup,polynomial,controls,build_specs,run}.cpp`.
Hadamard behaviour was checked against
`src/driver/hadamard/{bin/hadamard_bin.cpp,include/hadamard_driver.hpp,src/hadamard_driver.cpp}`
and `src/qsvt_tools/{include/hadamard.hpp,src/hadamard.cpp}`.

The tests are in `test/io/`, `test/driver/{qsvt,hadamard}/` and
`test/qsvt_tools/hadamard/`. They cover mutually exclusive options, validation
of the configuration, the dimensions of states and layouts, the catalogue
fallback, route selection, the MPI rules, error formatting, prepared ownership,
probability accounting and the reports.
