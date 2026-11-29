# QSP conventions and phase lowering

Quantum signal processing conventions differ by signal matrix, phase order,
readout observable, and harmless-looking gauge changes. A bare
`std::vector<double>` cannot communicate those choices. The installed public
API therefore admits tagged phase types and lowers them to one internal
canonical response before standard QSVT construction.

## The `Wx` phase order

For phases \f$\Phi=(\phi_0,\ldots,\phi_d)\f$, the repository's QSP oracle uses

\f[
 U_\Phi(x)=R_z(\phi_0)
   \prod_{j=1}^{d}\left(W_x(x)R_z(\phi_j)\right),
\f]

where the product is ordered from lower to higher \f$j\f$,

\f[
 R_z(\phi)=\begin{bmatrix}e^{i\phi}&0\\0&e^{-i\phi}\end{bmatrix},
 \qquad
 W_x(x)=\begin{bmatrix}
 x&i\sqrt{1-x^2}\\i\sqrt{1-x^2}&x
 \end{bmatrix}.
\f]

A sequence of \f$d+1\f$ phases has degree \f$d\f$. A single phase is therefore a
valid degree-zero sequence; it contains no signal query.

## Installed public phase types

Standard QSVT has public overloads for exactly two strong types:

| Public type | Convention tag | Public response | Admission |
|---|---|---|---|
| `WxSymmetricPhases` | `pyqsp-wx-symmetric` | \f$\operatorname{Im}(U_{00})\f$ | Nonempty, finite, and symmetric modulo \f$2\pi\f$ within a finite non-negative tolerance. |
| `WxLaurentPhases` | `pyqsp-wx-laurent` | \f$\operatorname{Re}\langle +|U|+\rangle\f$ | Nonempty and finite; no symmetry requirement. |

The internal `CanonicalWxImagU00Phases` also uses
\f$\operatorname{Im}(U_{00})\f$, but it has private construction and is not a
convention accepted in JSON or by the installed standard QSVT. This prevents
an internal form used in lowering from being mistaken for a supported exchange
format.

Symmetric admission compares mirrored phases modulo \f$2\pi\f$, so phases that
differ by whole turns represent the same symmetry class. It rejects an empty
sequence, any non-finite phase, an invalid tolerance, and a sequence whose
mirrored entries are not equivalent. Laurent admission rejects empty and
non-finite input but intentionally does not impose mirror symmetry.

## Laurent gauge lowering

The Laurent response is converted to the canonical `imag(U00)` response by
adding \f$\pi/2\f$ to the first phase only:

\f[
 (\phi_0,\phi_1,\ldots,\phi_d)
 \longmapsto
 (\phi_0+\tfrac{\pi}{2},\phi_1,\ldots,\phi_d).
\f]

Symmetric phases pass through unchanged. This is a response-convention gauge,
not a reversal or a change in polynomial degree. The py-qsp 0.2.0 oracle
fixtures evaluate the public Laurent response before lowering and the canonical
response after lowering; both reproduce the stored target samples.

![Public QSP tags lower to one internal response and then to projector phases.](../figures/qsp_convention_lowering.svg)

## Projector-phase conversion

The standard-QSVT circuit uses projected-subspace phase operations rather than
the raw `Wx` rotations. After canonical response lowering, a phase sequence is
converted componentwise to \f$E=(E_0,\ldots,E_d)\f$:

\f[
 E_j=\begin{cases}
 \phi_j-\pi/4,&j=0\text{ or }j=d,\\
 \phi_j-\pi/2,&0<j<d.
 \end{cases}
\f]

For degree zero the only phase is both endpoints, so both endpoint corrections
apply and

\f[
 E_0=\phi_0-\pi/2.
\f]

That special case is explicitly tested. A generic “subtract \f$\pi/4\f$ from
each end” implementation that touches the sole element only once would be
wrong.

The negative-response branch used by standard QSVT applies the negated
projector phases. The canonical conjugate-response phase map is also defined
explicitly:

\f[
 \phi'_0=\pi-\phi_0 \quad (d=0),
\f]

and, for \f$d>0\f$,

\f[
 \phi'_j=\begin{cases}
 \pi/2-\phi_j,&j\in\{0,d\},\\
 \pi-\phi_j,&0<j<d.
 \end{cases}
\f]

These transformations are code-level convention identities. They should not
be replaced by an algebraically plausible gauge unless the response oracle and
transform tests are changed together.

## A small fixture-anchored example

Consider public Laurent phases \f$(0.1,-0.2)\f$. Admission gives degree one.
Canonical lowering gives

\f[
 (0.1+\pi/2,-0.2),
\f]

and projector conversion then gives

\f[
 (0.1+\pi/4,-0.2-\pi/4).
\f]

The corresponding standard-QSVT transform has one oracle query. Its
phase/layout schedule is described in [Standard QSVT](qsvt.md). This example
illustrates the lowering arithmetic only; it does not assert that the chosen
numbers synthesize a particular target polynomial.

## Response verification

The locked oracle data under `test/data/qsp_oracles/` cover degree zero, odd and
even degrees, gauge cases, and phase ordering. For each sample \f$x\f$, the tests
form the complete \f$2\times2\f$ signal matrix and read the observable associated
with the tagged convention:

- symmetric `Wx`: \f$\operatorname{Im}(U_{00})\f$;
- Laurent `Wx`: \f$\operatorname{Re}\langle+|U|+\rangle\f$;
- either public form after lowering: \f$\operatorname{Im}(U_{00})\f$.

This is stronger than comparing phase arrays: it tests the phase order, signal
matrix, response observable, and lowering as one contract.

## Where each property is checked

Phase admission establishes representation-level facts only. It does not prove
that the represented polynomial is contractive, that a block encoding is
valid, or that all standard-QSVT theorem premises hold. Those facts enter at
polynomial synthesis, projected-encoding admission, and transform guarantee
construction respectively. Because the stages are kept separate, each failure
has a definite meaning:

1. malformed or ambiguous phase data fail tagged-convention admission;
2. polynomial completion or synthesis failures occur before a phase type is
   produced;
3. transform admission failures report encoding, route, or layout problems;
4. certification may remain unavailable even when circuit construction
   succeeds.

## Primary sources

The general QSP mechanism originates in Guang Hao Low and Isaac L. Chuang,
[*Optimal Hamiltonian Simulation by Quantum Signal Processing*](https://arxiv.org/abs/1606.02685).
The response and gauge choices above are repository-specific contracts rather
than universal notation. General SU(2) controls are developed by Danial
Motlagh and Nathan Wiebe in
[*Generalized Quantum Signal Processing*](https://arxiv.org/abs/2308.01501).

## Sources in the code

Public tags, admission, response enums, Laurent gauge lowering, projector-phase
conversion, conjugate-response conversion, and constructor visibility were
checked against `src/qsp_tools/conventions/include/qsp_phase_convention.hpp`.
The installed standard-QSVT overload boundary was checked against
`src/qsvt_tools/include/standard_qsvt.hpp`. Phase order and response behaviour
were checked against the classic and convention oracle tests under
`test/qsp_tools/solvers/` and the fixture contract in
`test/data/qsp_oracles/README.md`.
