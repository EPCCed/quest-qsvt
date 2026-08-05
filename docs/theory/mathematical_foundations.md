# Mathematical foundations

This page fixes the notation used throughout the theory manual and connects the
mathematics to the repository's projected-encoding model. The mathematical
statements follow the singular-value-transformation framework of Gilyén, Su,
Low, and Wiebe [1] and the cosine-sine account of Tang and Tian [2]. Statements
labelled **implementation contract** describe this repository rather than a
general theorem.

## Singular-value functional calculus

Let \f$A\in\mathbb C^{m\times n}\f$ have a singular-value decomposition

\f[
 A=W\Sigma V^\dagger
  =\sum_{j=1}^{r}\sigma_j\lvert u_j\rangle\langle v_j\rvert,
 \qquad \sigma_j>0.
\f]

The left singular vectors \f$u_j\f$ live in \f$\mathbb C^m\f$; the right singular
vectors \f$v_j\f$ live in \f$\mathbb C^n\f$. This distinction matters for
rectangular encodings. For a scalar polynomial \f$p\f$, the odd and even
singular-value transforms used by the library are

\f[
 p^{(\mathrm{SV})}_{\mathrm{odd}}(A)
   =\sum_{j=1}^{r}p(\sigma_j)\lvert u_j\rangle\langle v_j\rvert,
\f]

and

\f[
 p^{(\mathrm{SV})}_{\mathrm{even}}(A)
   =\sum_{j=1}^{r}p(\sigma_j)\lvert v_j\rangle\langle v_j\rvert
    +p(0)\Pi_{\ker A}.
\f]

Thus an odd transform maps the right singular space to the left singular
space, whereas an even transform acts on the right space. The explicit
\f$p(0)\f$ term is not cosmetic: it specifies the action on the right nullspace.
For a block encoding with normalization \f$\alpha\f$, QSVT evaluates the
polynomial at \f$\sigma_j/\alpha\f$, not at the unnormalised singular value.

For example, take \f$A=[0.6\;0]\f$. With \f$p_{\rm even}(x)=0.25+0.5x^2\f$, the
right-space transform is \f$\operatorname{diag}(0.43,0.25)\f$. With
\f$p_{\rm odd}(x)=0.5x\f$, the transform is \f$[0.3\;0]\f$. These are the exact
rectangular/nullspace cases checked by `error_analysis_tests.cpp`.

## Projected unitary encodings

Let \f$U\f$ be unitary on an implementation Hilbert space \f$\mathcal H\f$. Let

\f[
 L:\mathbb C^m\rightarrow\mathcal H,
 \qquad R:\mathbb C^n\rightarrow\mathcal H
\f]

be isometries, so \f$L^\dagger L=I_m\f$ and \f$R^\dagger R=I_n\f$. Their image
projectors are \f$\Pi_L=LL^\dagger\f$ and \f$\Pi_R=RR^\dagger\f$. An
\f$(\alpha,\varepsilon)\f$ projected unitary encoding of \f$A\f$ obeys

\f[
 \left\|A-\alpha L^\dagger U R\right\|\leq\varepsilon.
\f]

The repository records `block_error` as this **absolute** error
\f$\varepsilon\f$. It is not implicitly divided by \f$\alpha\f$. Exact encodings
have \f$L^\dagger U R=A/\alpha\f$.

![A unitary connects right and left projected subspaces.](../figures/block_encoding_projected_subspaces.svg)

An implementation `ProjectedSubspace` contains more than a mathematical
projector. Its layout also identifies query qubits, optional ancilla predicates,
and the isometry used to interpret the logical space. Equality of matrix
projectors is therefore weaker than equality of route layouts. Transform
builders use these layout identities to determine which theorem and extraction
contract they can implement.

## Canonical dense dilation

For dense \f$A\f$, the library first pads rows and columns independently to
powers of two and chooses \f$\alpha=\lVert A\rVert_2\f$, except that a zero or
effectively zero matrix uses \f$\alpha=1\f$. With \f$B=A/\alpha\f$, its canonical
unitary dilation is

\f[
 U_B=
 \begin{bmatrix}
 B & \sqrt{I-BB^\dagger}\\
 \sqrt{I-B^\dagger B} & -B^\dagger
 \end{bmatrix}.
\f]

The top row and column coordinate inclusions supply \f$L\f$ and \f$R\f$. If the
dimension of \f$U_B\f$ is not itself a power of two, the construction extends it
by an identity block to the next power of two. The projected block remains
\f$B\f$. This is a concrete factory construction, not the definition of all
supported projected encodings.

## Hermitian dilation

Any projected encoding can be lifted to a Hermitian oracle

\f[
 \overline U=
 \begin{bmatrix}0&U\\U^\dagger&0\end{bmatrix},
 \qquad
 \overline L=\begin{bmatrix}L&0\\0&R\end{bmatrix}.
\f]

Then \f$\overline U=\overline U^\dagger\f$ and the projected object contains the
two off-diagonal directions. The GQSVT Hermitianized route implements this
structure with a sector qubit and controlled uses of \f$U\f$ and \f$U^\dagger\f$;
it does not materialise the displayed dense matrix. Normalization \f$\alpha\f$
and source error fields are preserved by Hermitianization, while provenance is
wrapped to record the construction. See [Generalized QSVT](gqsvt.md).

## Reflections, qubitization, and invariant signal spaces

For a projected subspace \f$\Pi\f$, define its reflection

\f[
 R_\Pi=2\Pi-I.
\f]

Products of an oracle with projected-subspace reflections preserve small
invariant spaces associated with each singular value. In a suitable basis, the
action on each such space is an \f$\mathrm{SU}(2)\f$-type signal matrix. One
convenient signal model used by the repository's standard-QSP oracle tests is

\f[
 W_x=
 \begin{bmatrix}
 x&i\sqrt{1-x^2}\\
 i\sqrt{1-x^2}&x
 \end{bmatrix},\qquad x\in[-1,1].
\f]

Interleaving this signal with one-qubit phase rotations produces a matrix-valued
polynomial. QSP chooses the rotations so one specified observable of that
matrix approximates a desired scalar polynomial. QSVT replaces the scalar
signal action by the corresponding oracle/reflection action on every singular
subspace simultaneously. This is the bridge between phase synthesis and a
matrix transform; it does not mean that a phase list alone certifies every
QSVT premise.

The direct GQSVT construction uses the related qubitized projected-Hermitian
walk. The more general routes use Hermitianization or multiplication to create
a signal object meeting their respective hypotheses. Sünderhauf [3] gives the
primary mathematical account of those routes.

## Three different kinds of statement

The manual keeps the following categories separate:

| Category | Meaning |
|---|---|
| Theorem statement | A mathematical result under named hypotheses, supported by a primary source. |
| Implementation contract | A public type, route, layout, query count, or failure behavior guaranteed by current code and tests. |
| Validation evidence | A finite check performed during admission, such as an observed unitarity or Hermiticity defect. |
| Empirical observation | A reproducible numerical estimate; it is not a certified upper bound unless proved separately. |

In particular, the boolean `projected_hermitian()` is a caller-tolerance
classification made during projected-encoding admission. It is useful evidence,
but it is not by itself the strict theorem admission used by direct GQSVT.

## Primary sources

1. András Gilyén, Yuan Su, Guang Hao Low, and Nathan Wiebe,
   [*Quantum singular value transformation and beyond: exponential improvements for quantum matrix arithmetics*](https://arxiv.org/abs/1806.01838).
2. Ewin Tang and Kevin Tian,
   [*A CS guide to the quantum singular value transformation*](https://arxiv.org/abs/2302.14324).
3. Christoph Sünderhauf,
   [*Generalized Quantum Singular Value Transformation*](https://arxiv.org/abs/2312.00723).

## Implementation evidence

The projected-encoding equations and dense construction were checked against
`src/qsvt_tools/include/encoding/projected_unitary_encoding.hpp`,
`src/qsvt_tools/include/encoding/block_encoding.hpp`, and
`src/qsvt_tools/include/encoding/hermitianization.hpp`. Singular-transform and
nullspace semantics were checked against
`src/qsvt_tools/include/error_analysis.hpp`,
`src/qsvt_tools/src/error_analysis.cpp`, and
`test/qsvt_tools/transforms/error_analysis_tests.cpp`. Route-specific claims
were checked against the transform sources named in the corresponding QSVT
pages.
