# Standard quantum singular value transformation

Standard QSVT lifts a parity-constrained scalar polynomial from the `Wx`
signal model to every singular subspace of a projected unitary encoding. This
page describes the route that the installed standard-QSVT API actually builds.
The general theorem is due to Gilyén, Su, Low, and Wiebe [1]; Tang and Tian [2]
give a useful cosine-sine derivation.

## Inputs and normalization

Let the source encoding satisfy

\f[
 L^\dagger U R\approx A/\alpha.
\f]

The public builder accepts either `WxSymmetricPhases<double>` or
`WxLaurentPhases<double>`. It does not accept an untagged vector or expose the
internal canonical-response phase type as a public overload. The convention is
first lowered as described in [QSP conventions](qsp_conventions.md), producing
projector phases \f$E_0,\ldots,E_d\f$.

The transform's `normalization()` is \f$\alpha\f$, and the scalar polynomial acts
on \f$A/\alpha\f$. The standard analytical report's `query_count` is the semantic
QSVT query degree \f$d\f$, including zero at degree zero. The immutable circuit
coherently contains both the positive and conjugate response branches, each with
\f$d\f$ source applications, so recording and execution see \f$2d\f$ physical
source applications. The theorem terms below use the semantic count; circuit and
prepared-execution statistics describe the physical work.

## Alternating route

The implementation walks backward from \f$E_d\f$ to \f$E_0\f$. Phase \f$E_k\f$ is
applied to the right projected subspace when \f$k\f$ has the same parity as
\f$d\f$, and to the left projected subspace otherwise. Between \f$E_k\f$ and
\f$E_{k-1}\f$, it uses

\f[
 \begin{cases}
 U,&k\equiv d\pmod2,\\
 U^\dagger,&k\not\equiv d\pmod2.
 \end{cases}
\f]

![The standard route alternates right and left projector phases with forward and adjoint source queries.](../figures/standard_qsvt_sequence.svg)

Expanded at the high-degree end, the rounds are

\f[
 E_d^{(R)}\;U\;E_{d-1}^{(L)}\;U^\dagger\;
 E_{d-2}^{(R)}\;U\;\cdots.
\f]

For even \f$d\f$, the tail is \f$E_0^{(R)}\f$. For odd \f$d\f$, it is
\f$E_1^{(R)}UE_0^{(L)}\f$. The expression above is a schedule description in the
repository's circuit recording order; it should not be read as an independent
choice of operator-composition typography.

The circuit multiplexes the positive and conjugate responses with a response
ancilla. The conjugate branch uses \f$-E_k\f$. Response-basis wrappers and a
degree-dependent readout \f$R_z\f$ correction combine the branches into the
installed standard transform. These operations are included in the immutable
circuit rather than represented as route-level postselection.

## Degree-zero and small-degree records

The focused recording tests make the boundary cases concrete:

- \f$d=0\f$: one right-subspace phase and no source oracle;
- \f$d=1\f$: right phase, forward \f$U\f$, left phase;
- \f$d=2\f$: right phase, forward \f$U\f$, left phase, adjoint \f$U^\dagger\f$,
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

For a valid degree-\f$d\f$ phase sequence whose response is a polynomial \f$p\f$,
the parity is fixed by \f$d\f$. On singular values of \f$A/\alpha\f$, the route
extracts

\f[
 \sum_j p(\sigma_j/\alpha)
   |u_j\rangle\langle v_j|
\f]

for odd \f$d\f$, and

\f[
 \sum_j p(\sigma_j/\alpha)
   |v_j\rangle\langle v_j|
   +p(0)\Pi_{\ker A}
\f]

for even \f$d\f$. Numerical execution tests compare the full extracted operator,
not only individual amplitudes, for square, rectangular, padded, zero, and
rank-deficient inputs and for all locked py-qsp phase fixtures.

## Guarantees are conditional

Construction records facts it can derive, including route/layout consistency,
degree/phase agreement, response linkage, and required parity. A standard
analytical report is certified only when all eleven theorem premises are
present; successful circuit construction alone is insufficient. If the source
has absolute block error \f$\varepsilon\f$, the implemented theorem term is

\f[
 4d\sqrt{\varepsilon/\alpha}.
\f]

If a separate full-oracle error \f$\delta\f$ is supplied, the report also adds
the telescoping term \f$d\delta\f$. The detailed premise and error semantics are
in [Guarantees and numerics](guarantees_and_numerics.md).

## Worked layout example

Suppose \f$A\f$ is \f$1\times2\f$, with distinct left and right isometries, and the
phase sequence contains four phases. Then \f$d=3\f$:

1. the semantic query count is three, with the orientation pattern
   \f$U,U^\dagger,U\f$ in each response branch; the positive and conjugate
   branches therefore record and execute six physical source applications in
   total;
2. the logical input is right;
3. the logical output is left;
4. the polynomial is evaluated on \f$\sigma/\alpha\f$;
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
