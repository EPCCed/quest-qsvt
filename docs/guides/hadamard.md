# Hadamard overlap estimation

`hadamard_test_bin` estimates overlaps by loading two state vectors coherently
on the two branches of an interferometer and measuring the ancilla. The
operation between the branches may be the identity, a matrix–vector transform
or an inverse-QSVT transform; all three share the same inputs and report.

## Inputs and output

Every run requires normalized HDF5 vectors for `--psi-state` and `--phi-state`,
and exactly one subcommand:

```bash
hadamard_test_bin \
  --psi-state psi.h5 \
  --phi-state phi.h5 \
  standard
```

Each vector must have a non-empty power-of-two length and follow the state file
format exactly. The unitary route used by `standard` also requires `psi` and
`phi` to have equal lengths, of at least two. The transform routes instead check
`psi` against the input layout of the transform and `phi` against its output
layout, so for a rectangular transform their lengths may differ.

On the root rank the program prints a readable report followed by the same
report in JSON; `--output-json` also writes the JSON to a file. `--verbose` and
`--quiet` exclude each other. Every report contains:

- `mode`;
- `p_zero`, the probability of measuring the ancilla in zero, conditional on the
  retained branch;
- `e_success`, the absolute probability that the run is retained;
- `signal_2p_minus_1`; and
- `overlap_estimate`.

The inverse workflow may also report `w_norm`, and reports `normalized_overlap`
when `--solution-norm` is given. Probabilities remain absolute through the
staged projections, and conditional and absolute probabilities are never
confused.

## Standard overlap

```bash
hadamard_test_bin \
  --psi-state psi.h5 \
  --phi-state phi.h5 \
  standard
```

This route uses an identity circuit. With normalized inputs and no
postselection, the real interferometric signal is \f$2p_0-1\f$, from which the
overlap estimate is obtained using the scale and retained probability of the
workflow.

## Matrix–vector overlap

```bash
hadamard_test_bin \
  --psi-state psi.h5 \
  --phi-state phi.h5 \
  matvec --matrix matrix.h5
```

`matvec` requires a matrix file. It constructs the standard QSVT of the monomial
\f$x\f$ from a validated block encoding, and uses the normalization of the
encoding to convert the measured signal into the overlap. The dimensions of the
matrix and the states must be consistent with the workflow.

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

This route requires `--matrix` and an explicit finite non-zero `--scale-c`. The
reported overlap is

\f[
  \text{overlap estimate} = (2p_0-1)\,C\,E,
\f]

where \f$C\f$ is `--scale-c` and \f$E\f$ the retained success factor of the
workflow. Giving `--solution-norm` adds the corresponding normalized overlap.

Without `--qsp`, the inverse controls are taken from the built-in catalogue
according to `--inverse-max-error`. With `--qsp`, the given generalized `phi` and
`psi` arrays or polynomial are used instead, and `--inverse-max-error` is ignored
with a warning. Classic phases are not accepted by this generalized route.

Polynomial synthesis uses the numerical defaults, and its controls are used
only if synthesis completed cleanly. The catalogue error buckets describe the
accuracy of the approximation and certify neither synthesis nor the executed
overlap; optional reflection analysis and certified acceptance are available
through the library, as described in
[CLI options and errors](../reference/cli_and_errors.md).

Postselection accepts `auto`, `odd`, `even` and `none`, with `auto` resolving to
the odd inverse route; an explicit mode must match the transform. Each inverse
run performs one overlap execution, which also computes the norm of the
transformed state. This norm is reported as `w_norm` by default; the
`--no-modulus-pass` option only omits it from the reports and changes neither the
execution nor the computed overlap and probabilities.

## Prepared coherent execution

The Hadamard library prepares, as a single object that can be moved but not
copied, the state loaders, the controlled circuit or generalized transform
stages, the logical projections, the programs reading the real and imaginary
parts, and the scratch registers. In the controlled generalized form the
transform is placed under the active branch of the interferometer, and the
inactive branch is preserved during the non-unitary projection.

Preparation validates every circuit range and logical projector before the
state is first modified. Registers and prepared objects are destroyed while the
QuEST environment is still active. Under MPI every rank takes part in the
numerical work and only the root rank reports.

The installed `quest_qsvt::hadamard` target provides `prepare_overlap(...)` and
`run_overlap(...)` for an immutable unitary circuit, a `QSVTTransform` or a
`GQSVTTransform`. Preparation returns a `PreparedOverlap`; each call of
`observe()` resets its internal states and reuses the compiled resources for the
coherent, quadrature, projection and continuation steps. The object relies on an
active QuEST environment and, like other prepared QuEST objects, must be moved,
observed and destroyed under external synchronization.

### Probabilities

Let \f$|v\rangle=T_H|\psi\rangle\f$ be the transformed active branch, including
any requested logical projection. The retained coherent state is

\f[
 |\Omega\rangle=\frac{1}{\sqrt2}
 \left(|\mathrm{inactive}\rangle|\phi\rangle+
       |\mathrm{active}\rangle|v\rangle\right),
\f]

with total retained probability and absolute probability of the active branch

\f[
 E=\lVert\Omega\rVert^2=\frac{1+\lVert v\rVert^2}{2},
 \qquad A=\frac{\lVert v\rVert^2}{2}.
\f]

The real and imaginary readouts give the absolute probabilities of zero
\f$R_0=(E+\operatorname{Re}\langle\phi|v\rangle)/2\f$ and
\f$I_0=(E+\operatorname{Im}\langle\phi|v\rangle)/2\f$. `OverlapResult` records
these absolute values, their quotients by \f$E\f$, the scaled complex overlap
and the norm of the transformed state, and never substitutes a conditional
probability for an absolute one. `overlap_modulus` is the magnitude of the
reference overlap and `transformed_state_norm` the norm of the whole
transformed branch; the two need not agree.

The options and errors are listed in
[CLI options and errors](../reference/cli_and_errors.md), and the ownership and
staged projections are described in
[QuEST execution](../architecture/quest_execution.md).
