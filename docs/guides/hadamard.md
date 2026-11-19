# Hadamard overlap workflows

`hadamard_test_bin` estimates overlaps by coherently loading two state vectors
on interferometer branches and measuring the ancilla. It supports an identity
operation, a matrix-vector transform, and an inverse-QSVT transform. All three
share the same state and reporting contract.

<!-- documentation-executable: hadamard_test_bin -->

## Shared inputs and output

Every run requires normalized HDF5 vectors for `--psi-state` and
`--phi-state`, plus exactly one subcommand:

```bash
hadamard_test_bin \
  --psi-state psi.h5 \
  --phi-state phi.h5 \
  standard
```

Each vector must have a nonempty power-of-two length and satisfy the exact
state schema. The low-level unitary route used by `standard` also requires
equal `psi` and `phi` lengths and dimension at least two. Transform-backed
routes instead validate `psi` against the transform input layout and `phi`
against its output layout; their lengths may differ for a rectangular
transform. This distinction is enforced in `src/qsvt_tools/src/hadamard.cpp`
and exercised by `Transform overlap admits unequal input and output logical
dimensions` in `test/qsvt_tools/hadamard/hadamard_tests.cpp`.

The program prints a human-readable report and JSON on the root rank. Use
`--output-json` to write the JSON report to a file. `--verbose` and `--quiet`
are mutually exclusive.

Every report contains:

- `mode`;
- `p_zero`, the ancilla-zero probability conditional on the retained branch;
- `e_success`, the absolute total retained success probability;
- `signal_2p_minus_1`; and
- `overlap_estimate`.

The inverse workflow may also report `w_norm`, and reports
`normalized_overlap` when `--solution-norm` is supplied. Probabilities are
kept absolute through staged projections; conditional and absolute mass are
not silently conflated.

## Standard overlap

```bash
hadamard_test_bin \
  --psi-state psi.h5 \
  --phi-state phi.h5 \
  standard
```

This route uses an immutable identity circuit. With normalized inputs and no
postselection, the real interferometric signal is \f$2p_0-1\f$. The overlap
estimate applies the workflow's scale and retained-mass semantics to that
signal.

## Matrix-vector overlap

```bash
hadamard_test_bin \
  --psi-state psi.h5 \
  --phi-state phi.h5 \
  matvec --matrix matrix.h5
```

`matvec` requires a matrix file. It constructs the monomial-\f$x\f$ standard
QSVT action from a validated block encoding and uses the encoding normalization
when converting the measured signal to the requested overlap. Matrix and state
dimensions must match the admitted workflow.

## Inverse-QSVT overlap

```bash
hadamard_test_bin \
  --psi-state psi.h5 \
  --phi-state phi.h5 \
  qsvt-inverse \
  --matrix matrix.h5 \
  --scale-c 1.0 \
  --inverse-max-error 0.01 \
  --postselection auto
```

This route requires `--matrix` and an explicit finite nonzero `--scale-c`.
The reported overlap follows

\f[
  \text{overlap estimate} = (2p_0-1)\,C\,E,
\f]

where \f$C\f$ is `--scale-c` and \f$E\f$ is the retained success factor used by
the workflow. Supplying `--solution-norm` enables the corresponding normalized
overlap field.

If `--qsp` is absent, inverse controls come from the vendored catalog using
`--inverse-max-error`. If `--qsp` is present, its generalized `phi`/`psi` or
polynomial payload takes precedence and the inverse error option is ignored
with a warning. Classic tagged phase arrays are not accepted by this
generalized inverse route.

Polynomial synthesis uses numerical defaults and requires clean execution
before its controls are consumed. Catalog error buckets describe approximation
accuracy. They do not certify synthesis or the executed overlap; optional
reflection analysis and certified acceptance are library selections described
in [QSP error and result policy](../reference/cli_and_errors.md#error-domains).

Postselection accepts `auto`, `odd`, `even`, and `none`; `auto` resolves to the
odd inverse route. An explicit mode still has to match the admitted transform.
Every inverse run performs one overlap execution, which also computes the
transformed-state norm. By default that norm is reported as `w_norm`;
`--no-modulus-pass` only suppresses the field in the human-readable and JSON
reports. It does not skip execution or change the computed overlap and
probabilities. The reporting branch is visible in
`src/driver/hadamard/src/hadamard_driver.cpp`, and `hadamard driver inverse
report matches an independent diagonal oracle` in
`test/driver/hadamard/unit_tests_hadamard_driver.cpp` checks that disabling the
flag omits `w_norm` while preserving the numerical result.

## Prepared coherent execution

The Hadamard library prepares state loaders, controlled circuit or generalized
transform stages, logical projections, real and imaginary readout programs,
and scratch registers as one move-only workflow. The controlled generalized
form relocates the transform beneath the interferometer branch and preserves
the inactive branch during non-unitary projection.

Preparation validates all circuit ranges and logical projectors before the
first state mutation. Registers and prepared owners are destroyed while the
QuEST environment is still active. Under MPI, every rank participates in the
numerical work and only the root rank reports.

The installed `quest_qsvt::hadamard` target exposes `prepare_overlap(...)` and
`run_overlap(...)` overloads for an immutable unitary circuit, `QSVTTransform`,
or `GQSVTTransform`. Preparation returns a move-only `PreparedOverlap`; repeated
`observe()` calls reset its internal states and reuse the compiled coherent,
quadrature, projector, and continuation resources. The object borrows an
already-active QuEST environment and must be moved, observed, and destroyed
under the same external synchronization contract as other prepared QuEST
owners.

### Absolute probability ledger

Let the complete transformed active branch, including requested logical
projection, be \f$|v\rangle=T_H|\psi\rangle\f$. The retained coherent state is

\f[
 |\Omega\rangle=\frac{1}{\sqrt2}
 \left(|\mathrm{inactive}\rangle|\phi\rangle+
       |\mathrm{active}\rangle|v\rangle\right).
\f]

The total retained mass and absolute active-branch mass are

\f[
 E=\lVert\Omega\rVert^2=\frac{1+\lVert v\rVert^2}{2},
 \qquad A=\frac{\lVert v\rVert^2}{2}.
\f]

Real and imaginary readout produce absolute zero probabilities
\f$R_0=(E+\operatorname{Re}\langle\phi|v\rangle)/2\f$ and
\f$I_0=(E+\operatorname{Im}\langle\phi|v\rangle)/2\f$. `OverlapResult`
retains those absolute values, their explicit divisions by \f$E\f$, the scaled
complex overlap, and the transformed-state norm. It never substitutes a
conditional probability for absolute retained mass. `overlap_modulus` is the
magnitude of the reference overlap; `transformed_state_norm` is the norm of
the complete transformed branch, so the two need not agree.

For parser details and errors, see
[CLI and errors](../reference/cli_and_errors.md). The ownership and staged
projection mechanics are developed in
[QuEST execution](../architecture/quest_execution.md).
