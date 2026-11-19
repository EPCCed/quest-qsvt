# QSVT command-line workflows

`qsvt_bin` exposes two intentionally different workflows. `solve` accepts an
original-space matrix and right-hand side, applies reciprocal singular-value
transformation, and reconstructs a physical solution. `embedded` exposes the
raw block-encoded register and leaves interpretation to the caller.

<!-- documentation-executable: qsvt_bin -->

The program requires exactly one subcommand. Root `--verbose` and `--quiet`
options are mutually exclusive and may appear before or after a subcommand.
Use the program's own help text as the final parser authority:

```bash
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin --help
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin solve --help
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin embedded --help
```

## QSP execution and profiling

`--qsp-workers auto|N` controls the caller-owned QSP executor used by either
workflow. `auto` resolves to the local processing units available to the
process. One effective worker uses the sequenced executor without starting
HPX; a larger local count starts one stock local HPX runtime and uses its
`default` pool with the `local-priority-fifo` scheduler. Distributed QuEST
execution is restricted to one QSP worker.

Polynomial synthesis uses numerical defaults with mandatory contractivity
admission and completion stopping. The driver requires clean execution before
consuming phases or controls. Response analysis and certified acceptance are
library selections, with no corresponding CLI switches; see
[QSP error and result policy](../reference/cli_and_errors.md#error-domains).

A build configured with `quest_qsvt_ENABLE_CALIPER_PROFILING=ON` also accepts
the paired root options `--caliper-config` and `--profile-output`. For example:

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

The artifact covers the complete ordered QSP synthesis graph, including any
inverse-catalog retries, and stops before QuEST preparation. Its metadata
identifies the run/case, worker policy, MPI rank, executor, scheduler/pool, HPX
and Caliper versions, and available HPX cumulative-counter deltas. Successful
flush logs the artifact size and SHA-256. The driver selects either the
concrete no-op or concrete Caliper graph specialization once at this CLI edge;
profiling does not introduce dynamic dispatch into Remez, norm, Weiss, NLFT, or
certificate nodes. The developer-facing build, schema, lifecycle, and artifact
contract is documented in
[Profiling QSP and QSVT](../development/profiling.md).

## Solve a square system

A minimal catalog-driven run has this shape:

```bash
qsvt_bin solve \
  --matrix matrix.h5 \
  --rhs-state-file rhs.h5 \
  --method generalized \
  --inverse-max-error 0.01 \
  --state-output solution-state.h5 \
  --solution-output solution.h5
```

`--matrix` is required. Exactly one of `--rhs-state-file` and `--init-state`
is required; presets are `zero`, `plus`, and `random`. The current solve
contract requires a full-rank square matrix. Rectangular, singular, and
numerically rank-deficient inputs are rejected instead of being assigned a
least-squares meaning.

The implementation measures the singular values, transforms the adjoint
\f$A^\dagger\f$ with a reciprocal polynomial, embeds the normalized right-hand
side, preserves the generalized route's absolute postselection mass, extracts
the logical output, and reconstructs \f$x\f$. Reconstruction uses the original
right-hand-side norm, source singular-value normalization, reciprocal
polynomial scale, output layout, and original matrix width.

`--state-output` writes the normalized original-space solution state.
`--solution-output` writes the reconstructed physical vector. These are not
interchangeable when the solution norm matters.

### Catalog versus explicit synthesis

If `--qsp` is absent, the driver chooses the smallest vendored inverse-family
`kappa` bucket that covers the measured condition number. It starts at the
requested `--inverse-max-error` bucket and retries progressively looser
families within that same `kappa` after NLFT synthesis failures. Supported
error buckets are `0.001`, `0.01`, and `0.1`.
These describe catalog approximation accuracy, not a certificate for synthesis
or the executed transform.

If `--qsp` is present, that payload takes precedence. The effective reciprocal
transform scale—an explicit `--transform-scale` value or the default of one—must
be finite with magnitude greater than `1e-15`; the default passes, and physical
solution reconstruction uses that value. The inverse error option is then
ignored with a warning. An explicit solve polynomial must support the odd
reciprocal route. JSON shapes are listed in
[file formats](../reference/file_formats.md).

### Method and route

`--method` is `generalized` by default and also accepts `classic`.
`--generalized-strategy` accepts `auto`, `direct-hermitian`, `hermitianized`,
or `multiplication`. `auto` selects a compatible admitted route from source
geometry and control parity. A strategy string cannot force an incompatible
transform through factory admission.

## Run an embedded simulation

An embedded run requires an explicit phase, generalized-control, or polynomial
payload:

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

Choose exactly one operator source:

- `--matrix` constructs a projected block encoding; or
- `--embedded-operator-file` loads canonical `U`, `PiL`, and `PiR` data.

Choose exactly one state source:

- `--state-file` supplies a normalized state of the complete physical
  register;
- `--data-state-file` supplies a normalized logical vector, which is padded
  and embedded through the transform input layout; or
- `--init-state` initializes the raw register with `zero`, `plus`, or
  `random`.

`--state-output` writes the complete final register. It does not crop or
reconstruct an original-space solution.

Generalized postselection modes are `auto`, `odd`, `even`, and `none`. A mode
other than `none` applies the selected logical projection and conditions the
embedded output after a successful staged execution. Classic QSVT has no
route-level projection: explicit `odd` or `even` is rejected and `auto`
resolves to `none`.

## State and probability semantics

Input state files must use the exact HDF5 state schema and satisfy the
workflow's dimension and normalization checks. `solve` deliberately retains a
subnormalised generalized output until physical reconstruction so success
probability is not erased. `embedded` may condition after reporting the staged
result. The distinction is essential when comparing raw state vectors,
success probabilities, and reconstructed answers.

The QuEST environment, prepared owner, and `Qureg` all have nested lifetimes.
Prepared resources and registers are destroyed before finalization. MPI ranks
prepare rank-local owners and execute the same workflow.

## MPI restrictions

Distributed execution currently rejects:

- the complete `solve` workflow;
- either state or solution output; and
- verbose full-state reporting.

Those features require a rank-safe full-state gather and single-writer policy.
An embedded run without them may proceed, subject to the executor's local
dense-target limits. Non-root logging is disabled.

## Diagnosing failures

CLI11 rejects missing, duplicate, mutually exclusive, and invalid enum options
before execution. Later failures preserve the relevant boundary: file readers
return schema categories, phase and transform factories return typed admission
errors, preparation returns resource or environment errors, and execution
returns preflight or application errors. The process exits nonzero on either a
parse or workflow failure. See [CLI and errors](../reference/cli_and_errors.md)
for the option matrix and error taxonomy.
