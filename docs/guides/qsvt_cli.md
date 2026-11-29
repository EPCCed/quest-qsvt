# QSVT command-line workflows

`qsvt_bin` offers two workflows that serve different purposes. `solve` takes a
matrix and right-hand side in their original space, applies a reciprocal
singular-value transformation and reconstructs the physical solution.
`embedded` exposes the raw block-encoded register and leaves its
interpretation to the user.

Exactly one subcommand is required. The global options `--verbose` and
`--quiet` exclude each other and may appear before or after the subcommand.
The program's own help text is the definitive description of its options:

```bash
./out/build/debug/src/driver/qsvt/qsvt_bin --help
./out/build/debug/src/driver/qsvt/qsvt_bin solve --help
./out/build/debug/src/driver/qsvt/qsvt_bin embedded --help
```

## QSP execution and profiling

`--qsp-workers auto|N` sets the number of workers for QSP synthesis in either
workflow; `auto` uses the processing units available to the process. With a
single worker the sequenced executor is used and HPX is not started; with more,
a local HPX runtime is started and its `default` pool used with the
`local-priority-fifo` scheduler. With distributed QuEST execution only one QSP
worker is allowed.

Polynomial synthesis uses the numerical defaults, with mandatory contractivity
admission and the usual stopping criterion for completion, and the program uses
the resulting phases or controls only if synthesis completed cleanly. Response
analysis and certified acceptance are available through the library but have
no command-line options; see
[CLI options and errors](../reference/cli_and_errors.md).

A build configured with `quest_qsvt_ENABLE_CALIPER_PROFILING=ON` also accepts
the global options `--caliper-config` and `--profile-output`, which must be
given together. For example:

```bash
qsvt_bin \
  --qsp-workers 4 \
  --caliper-config event-trace \
  --profile-output qsp-synthesis.cali \
  solve \
  --matrix matrix.h5 \
  --init-state plus \
  --method classic
```

The profile covers the whole QSP synthesis graph, including any retries with
other inverse-catalogue families, and ends before QuEST preparation. Its
metadata records the run and case, the worker policy, the MPI rank, the
executor, scheduler and pool, the HPX and Caliper versions, and any available
changes in HPX's cumulative counters. After a successful flush the size and
SHA-256 digest of the file are logged. The program chooses between the plain and
the Caliper-instrumented graph once, when the command line is parsed, so
profiling introduces no dynamic dispatch into the numerical stages. The build,
schema and life cycle of profiles are described in
[Profiling QSP and QSVT](../development/profiling.md).

## Solving a square system

A minimal run using the built-in inverse catalogue looks like this:

```bash
qsvt_bin solve \
  --matrix matrix.h5 \
  --rhs-state-file rhs.h5 \
  --method generalized \
  --inverse-max-error 0.01 \
  --state-output solution-state.h5 \
  --solution-output solution.h5
```

`--matrix` is required, together with exactly one of `--rhs-state-file` and
`--init-state` (whose presets are `zero`, `plus` and `random`). The matrix must
be square and of full rank: rectangular, singular and numerically
rank-deficient matrices are rejected rather than given a least-squares
interpretation.

The program computes the singular values, transforms the adjoint
\f$A^\dagger\f$ with a reciprocal polynomial, embeds the normalized right-hand
side, keeps the absolute postselection probability of the generalized route,
extracts the logical output and reconstructs \f$x\f$. The reconstruction uses
the norm of the original right-hand side, the normalization of the singular
values, the scale of the reciprocal polynomial, the output layout and the
width of the original matrix.

`--state-output` writes the normalized solution state in the original space,
and `--solution-output` the reconstructed physical vector. The two differ
whenever the norm of the solution matters.

### The inverse catalogue and explicit phases

Without `--qsp`, the program chooses the smallest condition-number bucket of the
built-in inverse families that covers the measured condition number. It starts
with the bucket for the requested `--inverse-max-error` and, if NLFT synthesis
fails, tries progressively less accurate families with the same condition
number. The available error buckets are `0.001`, `0.01` and `0.1`. They describe
the accuracy of the catalogue approximations, not a certificate for synthesis
or for the executed transform.

With `--qsp`, the given phases or polynomial are used instead, and
`--inverse-max-error` is ignored with a warning. The scale of the reciprocal
transform, given by `--transform-scale` or defaulting to one, must be finite
with magnitude greater than `1e-15`, and is used to reconstruct the physical
solution. The polynomial must support the odd reciprocal route. The JSON formats
are given in [File formats](../reference/file_formats.md).

### Method and route

`--method` defaults to `generalized` and also accepts `classic`.
`--generalized-strategy` accepts `auto`, `direct-hermitian`, `hermitianized` or
`multiplication`; `auto` chooses a compatible route from the shape of the source
and the parity of the controls. Naming a strategy cannot force an incompatible
transform past the checks in its factory.

## Running an embedded simulation

An embedded run requires explicit phases, generalized controls or a
polynomial:

```bash
qsvt_bin embedded \
  --matrix matrix.h5 \
  --qsp phases.json \
  --data-state-file data-state.h5 \
  --method generalized \
  --generalized-strategy auto \
  --postselection auto \
  --state-output final-register.h5
```

Exactly one operator source must be given:

- `--matrix` constructs a projected block encoding; or
- `--embedded-operator-file` loads the canonical `U`, `PiL` and `PiR` data.

Exactly one state source must be given:

- `--state-file` supplies a normalized state of the whole physical register;
- `--data-state-file` supplies a normalized logical vector, which is padded and
  embedded according to the input layout of the transform; or
- `--init-state` initialises the raw register to `zero`, `plus` or `random`.

`--state-output` writes the whole final register, without cropping it or
reconstructing a solution in the original space.

The generalized postselection modes are `auto`, `odd`, `even` and `none`. Any
mode other than `none` applies the corresponding logical projection and
conditions the output after a successful staged execution. Classic QSVT has no
projection of its own: `odd` and `even` are rejected, and `auto` resolves to
`none`.

## States and probabilities

Input state files must follow the HDF5 state format exactly and pass the
dimension and normalization checks of the workflow. `solve` keeps the
generalized output unnormalized until the physical solution is reconstructed,
so that the success probability is not lost, whereas `embedded` may condition
the output after reporting the staged result. The distinction matters when
comparing raw state vectors, success probabilities and reconstructed
solutions.

The QuEST environment, the prepared circuits and every `Qureg` have nested
lifetimes, and prepared resources and registers are destroyed before the
environment is finalised. Under MPI each rank prepares its own circuits and
runs the same workflow.

## MPI restrictions

Distributed execution does not currently support:

- the `solve` workflow;
- state or solution output; or
- verbose reporting of the full state.

Each of these would need the full state to be gathered safely across ranks and
written by a single rank. An embedded run without them may proceed, within the
executor's limits on local dense targets. Ranks other than the root do not log.

## Diagnosing failures

Missing, repeated, mutually exclusive and invalid options are rejected before
anything is executed. Later failures are reported at the stage where they
arise: the file readers report format errors, the phase and transform factories
report validation errors, preparation reports resource or environment errors,
and execution reports failed checks or failed instructions. The program exits
with a non-zero status after any parsing or workflow failure. The options and
error categories are listed in [CLI options and errors](../reference/cli_and_errors.md).
