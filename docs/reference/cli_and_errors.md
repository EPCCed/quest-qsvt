# CLI options and error boundaries

The CLI parsers enforce presence, enum domains, mutual exclusion, and required
subcommands. Driver entry points repeat consequential workflow checks, so a
programmatic `CliConfig` cannot bypass matrix, state, route, or MPI policy.

## `qsvt_bin`

<!-- documentation-executable: qsvt_bin -->

Root options are `--help`, `--version`, `-v`/`--verbose`, and
`-q`/`--quiet`. Verbose and quiet exclude each other. Exactly one subcommand is
required.

### `solve`

| Group | Option | Requirement and meaning |
|---|---|---|
| Input | `-m`, `--matrix FILE` | Required existing original-space HDF5 matrix. |
| Input | `--qsp FILE` | Optional tagged phases, generalized angles, or polynomial; omission selects the inverse catalog. |
| State | `--rhs-state-file FILE` | Exactly one RHS source; excludes `--init-state`. |
| State | `--init-state PRESET` | `zero`, `plus`, or `random`; excludes the RHS file. |
| Output | `--state-output FILE` | Normalized original-space solution state. |
| Output | `--solution-output FILE` | Reconstructed original-space physical solution. |
| Algorithm | `--method METHOD` | `generalized` (default) or `classic`. |
| Algorithm | `--generalized-strategy ROUTE` | `auto` (default), `direct-hermitian`, `hermitianized`, or `multiplication`. |
| Algorithm | `--transform-scale REAL` | Finite nonzero custom reciprocal scale; default one and ignored in favor of catalog scale when the catalog is used. |
| Algorithm | `--inverse-max-error EPS` | `0.001`, `0.01` (default), or `0.1`; ignored when explicit QSP input is supplied. |

Runtime policy requires a full-rank square matrix, compatible odd reciprocal
transformation, normalized or normalizable RHS, and an admitted standard or
generalized route.

### `embedded`

| Group | Option | Requirement and meaning |
|---|---|---|
| Input | `-m`, `--matrix FILE` | Exactly one operator source. |
| Input | `--embedded-operator-file FILE` | Canonical stored block encoding; excludes matrix. |
| Input | `--qsp FILE` | Required explicit transformation payload. |
| State | `--state-file FILE` | Full physical-register normalized state. |
| State | `--data-state-file FILE` | Logical normalized data vector to pad/embed. |
| State | `--init-state PRESET` | Raw register preset: `zero`, `plus`, or `random`. |
| Output | `--state-output FILE` | Complete final register amplitudes. |
| Algorithm | `--postselection MODE` | `auto` (default), `odd`, `even`, or `none`. |
| Algorithm | `--method METHOD` | `generalized` (default) or `classic`. |
| Algorithm | `--generalized-strategy ROUTE` | Same four generalized route values as solve. |

Exactly one of the three state options is required. Classic construction maps
`auto` postselection to `none` and rejects explicit odd/even projection.

## `hadamard_test_bin`

<!-- documentation-executable: hadamard_test_bin -->

Root inputs `--psi-state FILE` and `--phi-state FILE` are required for every
subcommand. `--output-json FILE` is optional. Verbose/quiet behavior matches
`qsvt_bin`.

| Subcommand | Additional options |
|---|---|
| `standard` | None. |
| `matvec` | Required `--matrix FILE`. |
| `qsvt-inverse` | Required `--matrix FILE` and `--scale-c REAL`; optional `--qsp FILE`, `--postselection MODE`, `--solution-norm REAL`, `--no-modulus-pass`, and `--inverse-max-error EPS`. |

Inverse postselection uses the same four mode strings and maps `auto` to odd.
The inverse error buckets and explicit-QSP precedence match `solve`. The
generalized inverse workflow accepts paper-native controls or polynomial
payloads, not classic phase JSON. `--solution-norm` enables normalized-overlap
output. `--no-modulus-pass` suppresses `w_norm` reporting; the single overlap
execution still computes the transformed-state norm and all other results.

## Process behavior

Parser errors, help, and version output are handled by CLI11. A parse error
exits nonzero before QuEST initialization. A workflow failure logs its boundary
diagnostic and returns `EXIT_FAILURE`. Successful numerical reports are printed
only by the root MPI rank; all ranks still participate in execution.

Under distributed QuEST, `qsvt_bin` rejects solve, output files, and verbose
full-state reporting. These are policy errors detected before unsupported
gather or write behavior. The Hadamard workflow performs distributed numerical
work and confines reporting to the root.

## Error domains

The implementation keeps errors close to the component that has evidence:

| Boundary | Representation | Examples |
|---|---|---|
| Matrix HDF5 | `std::variant<IoError, NpzSparseError, H5SparseError>` | Open, representation detection, dtype, pointers, indices, shape. |
| State HDF5 | `StateIoError` | Dataset/metadata missing, length, dtype, read/write. |
| Stored block encoding | `BlockEncodingIoError` | Group/dataset/metadata, shape, read/write. |
| JSON | `std::string` diagnostic | Glaze structure, unsupported convention, phase admission, obsolete generalized keys. |
| QSP solver | `SynthesisError` | Invalid parameters/polynomial, non-contractivity, conversion, convergence, numerical instability, resource limit. |
| Circuit freeze | typed build result | Register, operand, payload, allocation, and expression admission. |
| Transform factory | `TransformBuildErrorCode` plus detail | Encoding, phases/controls, parity, layout, route, normalization, guarantee. |
| QuEST preparation | `PrepareErrorCode` plus detail | Environment, lowering, validation, capacity, proof, native resource publication. |
| QuEST execution | `ExecutionErrorCode` plus detail | Environment/register preflight, instruction/application, distributed feasibility. |
| Hadamard workflow | `HadamardErrorCode` plus detail | State loaders, controlled preparation, projection, readout, probability. |

The matrix `NpzSparseError` alternative remains in the common taxonomy, but
the current documented matrix entry point reads HDF5. Error-category enums are
suitable for branching. Human detail strings provide context and may evolve;
do not parse them as a durable wire format.

At the QSP boundary, `ResourceLimit` combines exhausted Weiss grid, explicit
workspace, or logical-work caps with arithmetic resource overflow, allocation
failure, classic coefficient-preprocessing admission, and generalized
gate-storage preflight failure. The corresponding CLI text is `solver resource
limit`. The explicit workspace model is not a process RSS limit and excludes
allocator metadata and Eigen/FFT-backend-private scratch. Classic preprocessing
accounts for its explicit coefficient, recurrence-vector, and conversion-matrix
buffers plus modeled conversion work before conversion begins. Laurent offsets
are preserved by the CLI; generalized synthesis rejects negative support
instead of silently shifting the requested polynomial.

Polynomial-driven workflows use the evidence-bearing `synthesize_phases()` and
`synthesize_controls()` entry points internally, then consume their phases or
controls. The classic report bounds projection and phase response only against
the converted Chebyshev target. The generalized report retains its
`ReflectionReport`; that report's response bound ends before control lowering
and does not certify the returned matrices. If the CLI prints an estimated sup
norm after a non-contractivity error, that estimate is explanatory diagnostics
rather than the directed enclosure used by solver admission.

## Debugging sequence

When a run fails, diagnose in boundary order:

1. repeat the command with `--help` and verify mutual exclusions;
2. validate the exact HDF5 or JSON schema;
3. check dimensions, normalization, finiteness, condition number, and
   polynomial contractivity/parity;
4. check method, generalized route, and postselection compatibility;
5. verify the active QuEST environment and required register width; and
6. only then inspect native preparation or execution diagnostics.

This order avoids treating an early schema or admission error as a simulator
failure. The [file format reference](file_formats.md) and
[correctness evidence guide](../development/correctness_and_evidence.md) give
the corresponding checks.
