# Polynomial approximation and phase synthesis

The library separates three questions that are often blurred together:

1. **Approximation:** which polynomial represents the target function on a
   stated domain?
2. **Completion:** can that polynomial be embedded in the unitary algebra
   required by QSP or GQSP?
3. **Synthesis:** which phases or SU(2) controls realize the completed object?

A good approximation can fail completion because it is non-contractive. A
completed polynomial can fail numerical synthesis. Conversely, a syntactically
valid phase sequence is not evidence that it approximates the intended
function.

## Coefficient and support semantics

`Polynomial<Scalar, Basis>` stores coefficients in increasing basis order.
For non-Laurent bases,

\[
 p(x)=\sum_{k=0}^{N-1}c_k B_k(x),
\]

and the stored offset is forced to zero. The supported bases are:

| Basis | \(B_k\) and parameters | Evaluation route |
|---|---|---|
| Monomial | \(x^k\) | Horner evaluation. |
| Chebyshev | \(T_k(x)\) | Clenshaw recurrence. |
| Hermite | Physicists' form by default; `hermite_kind=0` selects probabilists' form. | Three-term recurrence. |
| Laguerre | Generalized Laguerre with `alpha`, default \(0\). | Three-term recurrence. |
| Jacobi | Jacobi with `alpha` and `beta`, both default \(0\). | Three-term recurrence. |
| Laurent | \(z^k\) for positive or negative integer \(k\). | Shifted Horner evaluation. |

For a Laurent polynomial with offset \(m\), coefficient `c[i]` multiplies
\(z^{m+i}\):

\[
 p(z)=\sum_{i=0}^{N-1}c_i z^{m+i}.
\]

The numerical support is the exponent set whose coefficients exceed a supplied
tolerance. Trimming leading Laurent zeros advances the offset so the function
does not change. At \(z=0\), negative support is a pole; the real evaluation
path reports positive infinity rather than pretending the value is finite.

The parameter comments give the mathematical domains for generalized
Laguerre/Jacobi families. Construction itself does not turn those comments
into a universal parameter certificate, so callers must not treat mere object
construction as proof that every orthogonality condition holds.

## Symmetry, parity, and conversion

Standard QSP synthesis first converts its target to Chebyshev form. Significant
coefficients must be real and occupy a single parity class: only even indices
or only odd indices. If the Chebyshev degree is \(d\), the conversion to the
Laurent variable \(z=e^{2i\theta}\) maps

\[
 c_kT_k(x)\longmapsto
 \frac{c_k}{2}
 \left(z^{(d+k)/2}+z^{(d-k)/2}\right).
\]

The common parity ensures both exponents are integers. Mixed significant
parity is rejected as an invalid classic-QSP target.

The general polynomial conversion layer provides direct
Chebyshev–monomial, monomial–orthogonal, and selected Laurent conversions.
Chebyshev to Laurent builds the symmetric coefficient pair implied by
\(T_k\). Laurent to Chebyshev is accepted only when positive and negative
coefficients have the required symmetry. Laurent to monomial rejects negative
allocated exponents.

Conversion through monomials can become ill-conditioned at high degree.
Chebyshev evaluation therefore stays in Clenshaw form when possible, and
orthogonal-basis fitting uses an SVD solve. These are stability strategies, not
a proof that every high-degree conversion is accurate.

## Contractivity and completion

Unitary signal processing requires a bounded response. The Weiss completion
implemented here begins with a Laurent target \(B\) and requires the strict
condition

\[
 \lVert B\rVert_\infty<1.
\]

It samples the unit circle, forms

\[
 r(e^{i\theta})=\tfrac12\log\left(1-|B(e^{i\theta})|^2\right),
\]

applies a discrete Schwarz transform, exponentiates, interpolates, and retains
the completion support required for \(A\). A successful pair should satisfy

\[
 |A(z)|^2+|B(z)|^2\approx1
 \qquad (|z|=1).
\]

The implementation measures the residual in an \(\ell_2\) coefficient norm,
increases the sample count on successive attempts, and rejects non-finite,
non-contractive, or non-convergent inputs. A value at the contractivity
boundary is not silently clipped into the open unit ball.

## Inverse nonlinear Fourier synthesis

After completion, the inverse nonlinear Fourier transform factors the paired
Laurent data into reflection coefficients. The classic path requires those
coefficients to be real within tolerance and returns scalar QSP angles. The
generalized path maps a reflection coefficient \(\gamma_j\) to

\[
 \psi_j=\arctan|\gamma_j|,
 \qquad \phi_j=\arg(\gamma_j),
\]

and constructs explicit \(2\times2\) controls

\[
 C(\psi,\phi)=
 \begin{bmatrix}
 \cos\psi&e^{i\phi}\sin\psi\\
 -e^{-i\phi}\sin\psi&\cos\psi
 \end{bmatrix}.
\]

The final returned control is right-multiplied by

\[
 K=\begin{bmatrix}0&-1\\1&0\end{bmatrix},
\]

which moves the synthesized response from the upper-right to the upper-left
entry. GQSVT control admission later removes this known final factor and checks
the structural convention.

For the low-level `solve_reflection` operation, a Laurent support beginning at
\(m\) is normalized by multiplication with \(z^{-m}\). The higher-level GQSP
entry point has a different contract: it rejects negative support and preserves
positive support by zero-padding down to exponent zero. This distinction is
covered by focused tests and is important when interpreting delays.

A zero generalized target produces one final \(K\) control. The classic and
generalized entry points reject empty or non-finite data and propagate typed
completion and NLFT failures.

The implementation follows the SU(2) inverse-NLFT approach analysed by Ni,
Sarkar, Ying, and Lin [1]. Its use here does not imply a blanket stability
guarantee outside the validated input and parameter regime of this code.

## Remez approximation

The Remez routine constructs a practical minimax Chebyshev approximation on a
finite interval. For degree \(d\), it starts from \(d+2\) Chebyshev-distributed
exchange points and solves the alternating linear system for the coefficients
and error amplitude. It then searches for extrema of the error function,
includes interval endpoints, and exchanges the weakest point. Convergence is
based on relative and absolute equioscillation tolerances.

Critical-point discovery uses roots of the first derivative. Interval Newton
steps contract an interval \(X\) using

\[
 N(X)=m-\frac{f(m)}{f'(X)},\qquad m=\operatorname{mid}(X),
\]

then intersect \(N(X)\) with \(X\). If \(f'(X)\) contains zero or the step
does not contract sufficiently, the solver bisects. The second derivative's
interval sign classifies a local minimum or maximum. If its interval contains
zero, the implementation's `InflectionPoint` label is conservative naming for
an inconclusive sign test, not proof of a mathematical inflection point.

The default Remez critical-point failure policy uses a dense scan plus interval
endpoints and records the underlying critical-point error. The alternative
`Abort` policy returns failure. The default name `UseEndpointCandidates`
therefore understates the dense-scan part of current behavior.

## Solver controls and typed failures

`QSPParams` defaults to tolerance \(10^{-12}\), `max_iterations=1000`, and
non-verbose operation. The tolerance must be finite and positive and the
iteration limit must be nonzero. Failures distinguish convergence, invalid
parameters, invalid polynomial data, unsupported basis conversion,
non-contractivity, and numerical instability. The Weiss and critical-point
layers have their own more specific enums, including sup-norm failure,
non-convergence, invalid domain, derivative/interval failures, exhausted work,
and absence of roots.

These categories describe where the computation stopped; they are not
interchangeable estimates of approximation error.

## Worked parity example

Let

\[
 p(x)=0.2T_0(x)+0.3T_2(x).
\]

The significant Chebyshev indices are even and \(d=2\), so classic conversion
is admissible. It contributes Laurent terms at exponents \(0,1,2\): the
\(T_0\) contribution duplicates at exponent one and the implementation's
accumulation restores its full constant contribution. Adding a nonzero
\(T_1\) coefficient would mix parity and the classic path would reject the
target before Weiss completion.

For generalized synthesis, the public polynomial payload route removes the
classic real/single-parity requirement, but it still must pass its conversion,
contractivity, completion, and inverse-NLFT checks.

There is a repository-specific coefficient convention at that entry point.
A Laurent input is used as an analytic Laurent target, subject to its
nonnegative-support rule. A non-Laurent input is first converted to Chebyshev
form and the resulting Chebyshev coefficient vector is then interpreted as the
coefficients of an analytic monomial in the GQSP variable. That is the current
implementation contract; it is not the same operation as evaluating the
Chebyshev series and relabelling its basis afterward.

## Primary sources

1. Hongkang Ni, Rahul Sarkar, Lexing Ying, and Lin Lin,
   [*Inverse nonlinear fast Fourier transform on SU(2) with applications to quantum signal processing*](https://arxiv.org/abs/2505.12615).
2. Danial Motlagh and Nathan Wiebe,
   [*Generalized Quantum Signal Processing*](https://arxiv.org/abs/2308.01501).

## Implementation evidence

Representation, evaluation, support, conversion, and norm semantics were
checked against `src/qsp_tools/utils/include/polynomial/`. Remez and interval
claims were checked against `src/qsp_tools/utils/include/remez.hpp` and
`src/qsp_tools/utils/include/critical_points/`. Completion and factorization
were checked against `src/qsp_tools/utils/include/weiss.hpp`,
`src/qsp_tools/utils/include/nlft.hpp`, and
`src/qsp_tools/solvers/include/qsp_solver.hpp`. Boundary examples and failure
behavior were checked against `test/qsp_tools/unit_tests_qsp_solvers.cpp`,
`test/qsp_tools/unit_tests_poly.cpp`, and the critical-point, Remez, and
polynomial-norm tests under `test/qsp_tools/`.
