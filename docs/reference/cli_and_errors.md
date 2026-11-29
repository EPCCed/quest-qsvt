# CLI options and errors

The command-line parsers check that required options are present, that
enumerated values are valid, that mutually exclusive options are not combined
and that a subcommand is given. The driver functions repeat the checks that
matter for each workflow, so that a `CliConfig` constructed in code cannot
bypass the rules for matrices, states, routes or MPI.

## `qsvt_bin`

The global options are `--help`, `--version`, `-v`/`--verbose`, `-q`/`--quiet`,
`--qsp-workers auto|N`, `--caliper-config CONFIGURATION`, and
`--profile-output FILE`. `--verbose` and `--quiet` exclude each other, and
exactly one subcommand is required.

`--qsp-workers` defaults to `auto`, the number of processing units available to
the process, and an explicit positive count may not exceed it. With one worker
synthesis uses the sequenced executor and HPX is not started; with more, a local
HPX runtime is started for QSP synthesis. With distributed QuEST execution only
one QSP worker is accepted.

The two profiling options must be given together, and only a program built with
`quest_qsvt_ENABLE_CALIPER_PROFILING=ON` accepts them; otherwise the workflow
fails before synthesis. `--caliper-config` is passed to Caliper and must write
its profile to a file, and `--profile-output` gives the default path of that
file, which is replaced by each run. A path given in the configuration is
resolved before the file is replaced, and under MPI each rank's path receives the
suffix `.rank-R-of-N`.

The profile covers QSP synthesis and any retries with other catalogue families,
but not QuEST preparation or execution. After a successful flush the path, size
and SHA-256 digest of the file are logged. The metadata records the build, run
and case, the requested and effective numbers of workers, the MPI rank and size,
the scheduler policy and pool, and the HPX and Caliper versions. Where HPX
provides cumulative counters of threads and work stealing, their values before
and after the graph and the difference are recorded; otherwise each counter is
marked as unavailable.

### `solve`

| Group | Option | Meaning |
|---|---|---|
| Input | `-m`, `--matrix FILE` | Required; an existing HDF5 matrix in the original space. |
| Input | `--qsp FILE` | Optional tagged phases, generalized angles or a polynomial; without it the inverse catalogue is used. |
| State | `--rhs-state-file FILE` | The right-hand side; excludes `--init-state`. |
| State | `--init-state PRESET` | `zero`, `plus` or `random`; excludes the right-hand-side file. |
| Output | `--state-output FILE` | The normalized solution state in the original space. |
| Output | `--solution-output FILE` | The reconstructed physical solution in the original space. |
| Algorithm | `--method METHOD` | `generalized` (default) or `classic`. |
| Algorithm | `--generalized-strategy ROUTE` | `auto` (default), `direct-hermitian`, `hermitianized` or `multiplication`. |
| Algorithm | `--transform-scale REAL` | Finite non-zero reciprocal scale for explicit input; defaults to one, and is ignored when the catalogue supplies the scale. |
| Algorithm | `--inverse-max-error EPS` | `0.001`, `0.01` (default) or `0.1`; ignored with explicit QSP input. |

At run time the matrix must be square and of full rank, the transformation must
be a compatible odd reciprocal, the right-hand side must be normalized or
normalizable, and the standard or generalized route must be valid.

### `embedded`

| Group | Option | Meaning |
|---|---|---|
| Input | `-m`, `--matrix FILE` | The operator; excludes `--embedded-operator-file`. |
| Input | `--embedded-operator-file FILE` | A stored canonical block encoding; excludes `--matrix`. |
| Input | `--qsp FILE` | Required; the phases, controls or polynomial to apply. |
| State | `--state-file FILE` | A normalized state of the whole physical register. |
| State | `--data-state-file FILE` | A normalized logical vector, to be padded and embedded. |
| State | `--init-state PRESET` | Initial raw register: `zero`, `plus` or `random`. |
| Output | `--state-output FILE` | All amplitudes of the final register. |
| Algorithm | `--postselection MODE` | `auto` (default), `odd`, `even` or `none`. |
| Algorithm | `--method METHOD` | `generalized` (default) or `classic`. |
| Algorithm | `--generalized-strategy ROUTE` | The same four routes as for `solve`. |

Exactly one of the three state options is required. With the classic method,
`auto` postselection becomes `none`, and `odd` and `even` are rejected.

## `hadamard_test_bin`

The options `--psi-state FILE` and `--phi-state FILE` are required for every
subcommand, and `--output-json FILE` is optional; `--verbose` and `--quiet`
behave as for `qsvt_bin`.

| Subcommand | Additional options |
|---|---|
| `standard` | None. |
| `matvec` | Required `--matrix FILE`. |
| `qsvt-inverse` | Required `--matrix FILE` and `--scale-c REAL`; optional `--qsp FILE`, `--postselection MODE`, `--solution-norm REAL`, `--no-modulus-pass` and `--inverse-max-error EPS`. |

The inverse workflow accepts the same four postselection modes, with `auto`
meaning odd, and treats the error buckets and explicit QSP input as `solve` does.
It accepts generalized controls in the convention of the original paper, or a
polynomial, but not classic phases. `--solution-norm` adds the normalized
overlap to the report, and `--no-modulus-pass` omits `w_norm` from it; the single
overlap execution still computes the norm of the transformed state and every
other result.

## Exit status and output

CLI11 handles parse errors and the output of `--help` and `--version`; a parse
error exits with a non-zero status before QuEST is initialised. A workflow that
fails logs a diagnostic from the stage concerned and returns `EXIT_FAILURE`.
Reports are printed only by the root MPI rank, although every rank takes part in
the computation.

Under distributed QuEST, `qsvt_bin` rejects `solve`, output files and verbose
reporting of the full state, before any unsupported gathering or writing would
be attempted. The Hadamard workflow runs distributed and reports from the root
rank only.

## Error types

Each error is reported by the component that detects it:

| Component | Representation | Examples |
|---|---|---|
| Matrix HDF5 | `std::variant<IoError, NpzSparseError, H5SparseError>` | Open, representation detection, dtype, pointers, indices, shape. |
| State HDF5 | `StateIoError` | Dataset/metadata missing, length, dtype, read/write. |
| Stored block encoding | `BlockEncodingIoError` | Group/dataset/metadata, shape, read/write. |
| JSON | `std::string` diagnostic | Glaze structure, unsupported convention, phase admission, obsolete generalized keys. |
| QSP pipeline | `PipelineFailure<Real>` before a numerical endpoint; separate analysis and execution outcomes afterwards | Located request, approximation, polynomial/norm, Weiss, NLFT, tolerance, lowering, and infrastructure causes; optional analysis retains its own typed failure. |
| Circuit freeze | typed build result | Register, operand, payload, allocation, and expression admission. |
| Transform factory | `TransformBuildErrorCode` plus detail | Encoding, phases/controls, parity, layout, route, normalization, guarantee. |
| QuEST preparation | `PrepareErrorCode` plus detail | Environment, lowering, validation, capacity, proof, native resource publication. |
| QuEST execution | `ExecutionErrorCode` plus detail | Environment/register preflight, instruction/application, distributed feasibility. |
| Hadamard workflow | `HadamardErrorCode` plus detail | State loaders, controlled preparation, projection, readout, probability. |

The `NpzSparseError` alternative of matrix errors remains in the type, but the
documented reader is for HDF5. The error enumerations are suitable for
branching; the accompanying messages give context for people, may change, and
should not be parsed.

In QSP synthesis, the broad code `PipelineFailureCode::resource_limit` covers
exhausted workspace or work limits of a stage, overflow in size calculations,
allocation failures, and the checks made before phase preprocessing and on the
storage of controls; the specific cause and the stage and index identify the
reason more precisely. The command-line programs report it as `solver resource
limit`. Logical work counts modelled arithmetic operations and workspace counts
modelled bytes; neither measures process memory, and workspace excludes
allocator metadata and the private storage of Eigen and the FFT backend. Phase
preprocessing accounts for its coefficient, recurrence and conversion-matrix
buffers and the modelled conversion work before converting. The programs keep
Laurent offsets as given, and generalized synthesis rejects negative support
rather than silently shifting the polynomial.

Workflows driven by a polynomial construct a phase or control request and run
the synthesis graph with the numerical defaults. The programs use the resulting
phases or controls only after a clean execution, rejecting a result with an
`execution_failure` even though its numerical output is present; a failure of
optional analysis alone does not discard usable output. There are no options
for requesting response certificates or certified acceptance.

Through the library, callers can request phase-response analysis against the
converted Chebyshev target and call `require_certified` themselves. The analysis
for generalized controls provides a `ReflectionResponseCertificate` whose scope
ends before the controls are lowered, so it does not certify the returned
matrices; the [synthesis guide](../guides/qsp_synthesis.md) explains total
bounds, retention and acceptance. The error buckets of the catalogue are not
certificates for synthesis or for the executed transform. When a program prints
an estimated sup norm after rejecting a non-contractive target, the estimate is
for explanation only and is not the directed enclosure used for admission.

## Diagnosing a failure

When a run fails, check the following in order:

1. the options, against the output of `--help`, including exclusive options;
2. the HDF5 or JSON format of each input;
3. dimensions, normalization, finiteness, the condition number, and the
   contractivity and parity of the polynomial;
4. the compatibility of the method, the generalized route and the
   postselection;
5. the QuEST environment and the register width required; and
6. only then, the diagnostics of native preparation or execution.

This order avoids mistaking an early format or validation error for a failure
of the simulator. [File formats](file_formats.md) and
[Correctness and evidence](../development/correctness_and_evidence.md) describe
the corresponding checks.
