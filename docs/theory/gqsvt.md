# Generalized quantum singular value transformation

GQSVT replaces scalar phase rotations with admitted SU(2) control factors and
supports complex polynomial responses. The repository implements three routes
from Sünderhauf's construction [1]: direct projected-Hermitian, Hermitianized,
and multiplication. They share a public result type, but their hypotheses,
layouts, extraction, and source-query costs are different.

## Controls and degree

The synthesis layer returns a `GQSPControlSequence` of \f$d+1\f$ unitary
\f$2\times2\f$ gates. `GQSVTControls` is a strong admitted type with three forms:

- **direct**, for the full GQSP response;
- **reduced odd**, for the multiplication construction of an odd target;
- **reduced even**, for the multiplication construction of an even target.

Admission rejects empty, non-finite, non-unitary, or structurally incompatible
control sequences. It checks the Ni control convention and removes the known
final

\f[
 K=\begin{bmatrix}0&-1\\1&0\end{bmatrix}
\f]

factor. The transform degree is the number of remaining signal steps,
`controls.size() - 1`. Raw matrices are not accepted in place of this admitted
type, and callers cannot select a looser control-unitarity tolerance.

## Route resolution

![GQSVT route resolution depends on the control kind, requested extraction, and strict direct admission.](../figures/gqsvt_route_selection.svg)

The current route resolver is summarized below.

| Controls and request | Explicit compatible route | `Auto` result |
|---|---|---|
| Direct controls, `None`, strict projected-Hermitian source | `DirectHermitian` or `Hermitianized` | Attempts `DirectHermitian`. |
| Direct controls, `None`, source not strictly direct-admissible | `Hermitianized` | Falls back to `Hermitianized`. |
| Direct controls, `Odd` or `Even` | `Hermitianized` | `Hermitianized`. |
| Reduced odd controls, `Odd` | `Multiplication` | `Multiplication`. |
| Reduced even controls, `Even` | `Multiplication` | `Multiplication`. |

Direct controls cannot select multiplication. Reduced controls cannot select
direct or Hermitianized routes, and their postselection parity must match their
admitted kind. Unknown strategy or postselection enum values are rejected.

## Direct projected-Hermitian route

The direct route is the least expensive route, but its theorem admission is
strict. It requires:

1. direct controls and `GQSVTPostselection::None`;
2. unconditional source projected subspaces;
3. the same left and right layout and the same projector handle;
4. projected-Hermitian classification; and
5. an observed full-oracle Hermiticity defect no greater than the route's fixed
   \f$10^{-12}\f$ threshold.

The projected encoding's `projected_hermitian()` flag is classified using an
admission tolerance supplied at encoding construction. It is therefore only
one input to the route check. A source admitted with a loose tolerance still
fails direct admission when the measured oracle defect exceeds the fixed route
threshold. Likewise, equal-looking projected matrices with distinct layout
identities do not satisfy the shared-layout requirement. `Auto` falls back to
Hermitianization in these cases.

The direct circuit adds one response qubit. For degree \f$d\f$, it makes

\f[
 N_U=d,\qquad N_{U^\dagger}=0.
\f]

It uses the same shared source subspace for input and qubitized reflection and
publishes no odd/even output projection. Its parity is `None`; extraction is
the full GQSP theorem response, not a runtime request to select an odd or even
part.

## Hermitianized route

The Hermitianized route accepts direct controls for a general unconditional
projected encoding. It adds two qubits:

- a response qubit selecting the GQSP response;
- a sector qubit implementing
  \f$\overline U=\left[\begin{smallmatrix}0&U\\U^\dagger&0\end{smallmatrix}\right]\f$.

One barred-oracle use contains one forward and one adjoint use of the original
source, controlled on opposite sector values. Therefore degree \f$d\f$ records

\f[
 N_U=d,\qquad N_{U^\dagger}=d.
\f]

The query register shifts the source qubits by two. For parity-selecting
requests, the input is the right source isometry in the sector-one branch:

\f[
 |0\rangle_{\rm response}|1\rangle_{\rm sector}R.
\f]

Odd extraction publishes the left isometry in sector zero; even extraction
returns to the right isometry in sector one. With request `None`, the layout
instead retains the doubled theorem isometry

\f[
 \overline J=\operatorname{diag}(L,R)
\f]

and has no runtime output projection. Thus `None` is not shorthand for applying
both odd and even postselections.

## Multiplication route

The multiplication route first constructs a projected encoding of the positive
operator \f$A^\dagger A/\alpha^2\f$. Its signal variable is

\f[
 t=(\sigma/\alpha)^2.
\f]

For an even target \f$p_{\rm e}(x)\f$, synthesis supplies the reduced polynomial

\f[
 q_{\rm e}(t)=p_{\rm e}(\sqrt t).
\f]

For an odd target \f$p_{\rm o}(x)\f$, it supplies

\f[
 q_{\rm o}(t)=\frac{p_{\rm o}(\sqrt t)}{\sqrt t},
\f]

with the value at zero defined by the removable limit implied by odd parity.
The product core alternates forward \f$U\f$, a left-subspace reflection,
adjoint \f$U^\dagger\f$, and a right-subspace reflection. It requires matching
query layouts and unconditional source subspaces.

If the reduced-control degree is \f$d\f$, even extraction ends in the right
space and uses

\f[
 N_U=d,\qquad N_{U^\dagger}=d.
\f]

Odd extraction first projects the product result onto the right bridge space,
then executes a separately frozen final forward \f$U\f$ continuation to reach
the left space:

\f[
 N_U=d+1,
 \qquad N_{U^\dagger}=d.
\f]

The separately retained continuation is part of the public postselection
contract, not merely an optimization detail. At degree zero, even multiplication
uses no source query, while odd multiplication still uses the one forward
continuation.

## Postselection and conditioning

The QuEST transform executor stages GQSVT as follows when the corresponding
layouts exist:

1. project the input layout;
2. execute the main immutable circuit;
3. project the bridge layout for odd multiplication;
4. execute the retained continuation;
5. project the output layout.

`PostselectionResult::input_probability` and `output_probability` are absolute
norms of the possibly already subnormalised register. `success_probability()`
returns the absolute output probability; it is not automatically divided by
the input probability. For example, the execution tests record input
probability \f$0.25\f$ and output probability \f$0.03125\f$, and success is
\f$0.03125\f$, not \f$0.125\f$.

`condition()` is a separate mutation. It rescales by the recorded output
probability only after checking that the current register norm still matches
the recorded state. A second call using stale evidence, a zero-probability
result, or a density-matrix register is rejected without applying the stale
normalization.

## Worked route examples

For direct controls of degree three:

- a strictly projected-Hermitian shared-layout source with request `None`
  selects direct under `Auto` and records `(forward=3, adjoint=0)`;
- a non-Hermitian square or rectangular source selects Hermitianized and
  records `(3,3)`;
- an `Odd` request necessarily selects Hermitianized and publishes a left
  output layout.

For reduced degree-three controls:

- even controls plus `Even` select multiplication, publish a right output, and
  record `(3,3)`;
- odd controls plus `Odd` select multiplication, publish a left output through
  the bridge/continuation stages, and record `(4,3)`.

These counts are source-oracle calls. Response rotations and projector
reflections are not included in them.

## Primary sources

1. Christoph Sünderhauf,
   [*Generalized Quantum Singular Value Transformation*](https://arxiv.org/abs/2312.00723).
2. Danial Motlagh and Nathan Wiebe,
   [*Generalized Quantum Signal Processing*](https://arxiv.org/abs/2308.01501).
3. Hongkang Ni, Rahul Sarkar, Lexing Ying, and Lin Lin,
   [*Inverse nonlinear fast Fourier transform on SU(2) with applications to quantum signal processing*](https://arxiv.org/abs/2505.12615).

## Implementation evidence

Control admission and public route metadata were checked against
`src/qsvt_tools/include/gqsvt_controls.hpp` and
`src/qsvt_tools/include/gqsvt.hpp`. Route resolution and construction were
checked against `src/qsvt_tools/src/transforms/gqsvt_direct.cpp`,
`gqsvt_hermitianized.cpp`, and
`gqsvt_multiplication.cpp` in that directory. Exact layouts, strict direct
admission, source-query counts, and continuation staging were checked against
`test/qsvt_tools/transforms/gqsvt_direct_tests.cpp`,
`gqsvt_hermitianized_tests.cpp`, `gqsvt_multiplication_tests.cpp`, and their
execution counterparts. Absolute probability and stale-safe conditioning were
checked against `test/qsvt_tools/transforms/transform_execution_tests.cpp` and
the public contract in `src/qsvt_tools/include/backend/quest_transforms.hpp`.
