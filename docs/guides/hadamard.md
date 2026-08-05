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

The vectors must have equal power-of-two length and satisfy the exact state
schema. The standard route additionally requires dimension at least two. The
program prints a human-readable report and JSON on the root rank. Use
`--output-json` to write the JSON report to a file. `--verbose` and `--quiet`
are mutually exclusive.

Every report contains:

- `mode`;
- `p_zero`, the ancilla-zero probability;
- `e_success`, the retained success mass;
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

Postselection accepts `auto`, `odd`, `even`, and `none`; `auto` resolves to the
odd inverse route. An explicit mode still has to match the admitted transform.
The default extra modulus pass estimates the norm of the transformed branch
for inexact QSVT. `--no-modulus-pass` disables it and therefore omits the
independently estimated `w_norm` contribution.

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

For the mathematical derivation and probability distinctions, see
[Hadamard overlap](../hadamard_overlap.md). For parser details and errors, see
[CLI and errors](../reference/cli_and_errors.md).
