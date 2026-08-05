# Standard quantum singular value transformation

Standard QSVT lifts a parity-constrained scalar polynomial from the `Wx`
signal model to every singular subspace of a projected unitary encoding. This
page describes the route that the installed standard-QSVT API actually builds.
The general theorem is due to Gilyén, Su, Low, and Wiebe [1]; Tang and Tian [2]
give a useful cosine-sine derivation.

## Inputs and normalization

Let the source encoding satisfy

\[
 L^\dagger U R\approx A/\alpha.
\]

The public builder accepts either `WxSymmetricPhases<double>` or
`WxLaurentPhases<double>`. It does not accept an untagged vector or expose the
internal canonical-response phase type as a public overload. The convention is
first lowered as described in [QSP conventions](qsp_conventions.md), producing
projector phases \(E_0,\ldots,E_d\).

The transform's `normalization()` is \(\alpha\), and the scalar polynomial acts
on \(A/\alpha\). The number of source-oracle calls is exactly the degree
\(d\), including zero calls at degree zero.

## Alternating route

The implementation walks backward from \(E_d\) to \(E_0\). Phase \(E_k\) is
applied to the right projected subspace when \(k\) has the same parity as
\(d\), and to the left projected subspace otherwise. Between \(E_k\) and
\(E_{k-1}\), it uses

\[
 \begin{cases}
 U,&k\equiv d\pmod2,\\
 U^\dagger,&k\not\equiv d\pmod2.
 \end{cases}
\]

![The standard route alternates right and left projector phases with forward and adjoint source queries.](../figures/standard_qsvt_sequence.svg)

Expanded at the high-degree end, the rounds are

\[
 E_d^{(R)}\;U\;E_{d-1}^{(L)}\;U^\dagger\;
 E_{d-2}^{(R)}\;U\;\cdots.
\]

For even \(d\), the tail is \(E_0^{(R)}\). For odd \(d\), it is
\(E_1^{(R)}UE_0^{(L)}\). The expression above is a schedule description in the
repository's circuit recording order; it should not be read as an independent
choice of operator-composition typography.

The circuit multiplexes the positive and conjugate responses with a response
ancilla. The conjugate branch uses \(-E_k\). Response-basis wrappers and a
degree-dependent readout \(R_z\) correction combine the branches into the
installed standard transform. These operations are included in the immutable
circuit rather than represented as route-level postselection.

## Degree-zero and small-degree records

The focused recording tests make the boundary cases concrete:

- \(d=0\): one right-subspace phase and no source oracle;
- \(d=1\): right phase, forward \(U\), left phase;
- \(d=2\): right phase, forward \(U\), left phase, adjoint \(U^\dagger\),
  right phase.

The tests check the exact phase values after convention conversion, the
projector handles, and the forward/adjoint orientations. This guards against a
phase-order change that could otherwise look algebraically equivalent.

## Input and output layouts

The logical input is the right projected subspace. Output follows singular
transform parity:

| Degree parity | Mathematical output | Published layout |
|---|---|---|
| Even | Right-space even singular transform | Right subspace. |
| Odd | Left-space odd singular transform | Left subspace when left and right layouts differ; the shared layout when they are identical. |

For an asymmetric rectangular source, degree one therefore publishes a left
output and degree two a right output. For a genuinely shared projected
subspace, the same layout object can serve both roles.

This layout is transform metadata that identifies how the circuit's result is
interpreted. The public high-level QuEST `PreparedTransform` postselection API
is currently a GQSVT facility; standard QSVT has no corresponding public
high-level overload. Standard callers prepare and execute the transform's
immutable circuit and use its layout contract explicitly.

## What polynomial is extracted?

For a valid degree-\(d\) phase sequence whose response is a polynomial \(p\),
the parity is fixed by \(d\). On singular values of \(A/\alpha\), the route
extracts

\[
 \sum_j p(\sigma_j/\alpha)
   |u_j\rangle\langle v_j|
\]

for odd \(d\), and

\[
 \sum_j p(\sigma_j/\alpha)
   |v_j\rangle\langle v_j|
   +p(0)\Pi_{\ker A}
\]

for even \(d\). Numerical execution tests compare the full extracted operator,
not only individual amplitudes, for square, rectangular, padded, zero, and
rank-deficient inputs and for all locked py-qsp phase fixtures.

## Guarantees are conditional

Construction records facts it can derive, including route/layout consistency,
degree/phase agreement, response linkage, and required parity. A standard
analytical report is certified only when all eleven theorem premises are
present; successful circuit construction alone is insufficient. If the source
has absolute block error \(\varepsilon\), the implemented theorem term is

\[
 4d\sqrt{\varepsilon/\alpha}.
\]

If a separate full-oracle error \(\delta\) is supplied, the report also adds
the telescoping term \(d\delta\). The detailed premise and error semantics are
in [Guarantees and numerics](guarantees_and_numerics.md).

## Worked layout example

Suppose \(A\) is \(1\times2\), with distinct left and right isometries, and the
phase sequence contains four phases. Then \(d=3\):

1. the circuit makes three source calls in the orientation pattern
   \(U,U^\dagger,U\);
2. the logical input is right;
3. the logical output is left;
4. the polynomial is evaluated on \(\sigma/\alpha\);
5. no standard `PostselectionResult` is produced by a high-level transform
   execution overload.

The orientation schedule follows the recorded standard-QSVT tests; the output
rule follows the rectangular layout tests.

## Primary sources

1. András Gilyén, Yuan Su, Guang Hao Low, and Nathan Wiebe,
   [*Quantum singular value transformation and beyond: exponential improvements for quantum matrix arithmetics*](https://arxiv.org/abs/1806.01838).
2. Ewin Tang and Kevin Tian,
   [*A CS guide to the quantum singular value transformation*](https://arxiv.org/abs/2302.14324).

## Implementation evidence

The public overload and metadata contracts were checked against
`src/qsvt_tools/include/standard_qsvt.hpp`; construction order and branch
corrections against `src/qsvt_tools/src/transforms/standard_qsvt.cpp`.
Exact schedules, phase values, degree-zero behavior, and parity-dependent
layouts were checked against
`test/qsvt_tools/transforms/standard_qsvt_tests.cpp`. Full singular-transform
semantics were checked against
`test/qsvt_tools/transforms/standard_qsvt_execution_tests.cpp` and reference
construction in `test/qsvt_tools/transforms/error_analysis_tests.cpp`.
