# General polynomial approximation literature, 2026-11-11

Scope: primary-literature comparison for a separately designed approximation
layer in QuEST-QSVT. This is an **approval-to-investigate shortlist**, not a
decision to implement any algorithm, add a dependency, or change synthesis.
Q22 should remain open to these alternatives rather than being deferred before
comparison. No implementation or performance measurements were performed.

## Architectural conditions for the investigation

The requested separation is target function → polynomial approximation →
synthesis. Approximation should return a polynomial with its basis, physical
variable/domain mapping, parity where applicable, fitting set, scaling, and
honestly classified error information. It should not silently produce phases.
Standard real parity-restricted QSP and generalized complex/Laurent routes have
different admissibility conditions; the former's parity rule is not universal.

Keep the **fitting set** distinct from the **global admissibility domain**.
For example, accurate inverse fitting on
`[-1,-delta] union [delta,1]` says nothing by itself about the polynomial's
size inside the gap. Every candidate still passes mandatory global
contractivity admission before synthesis. Sampled residuals, coefficient-tail
tests, numerical extrema, solver feasibility tolerances, and probabilistic
least-squares guarantees are not interchangeable with rigorous admission.
Extra approximation-error or optimality analysis may remain optional.

An interval-aware target or a proven smoothness/analyticity bound can support
rigorous target-error analysis. A bare point callable cannot establish a
uniform error guarantee from finitely many samples without additional
assumptions: a function can agree at all sampled points and differ between
them. This is an elementary information limitation, not a limitation specific
to one implementation. A piecewise surrogate can aid analysis, but is not
automatically one polynomial usable by standard QSVT.

## Prioritized candidates

### 1. Chebyshev construction: analytic families and adaptive interpolation

Include **Hamiltonian simulation, inverses, sign, and spectral filters** in
the comparison; these priorities are complementary. For Hamiltonian simulation,
investigate direct Jacobi–Anger/Bessel coefficients for `cos(tau*x)` and
`sin(tau*x)`, with exact even/odd structure and a truncation degree selected
from a proven tail bound. The complex expansion is
`exp(-i*tau*x) = J0(tau) + 2 sum(k>=1) (-i)^k Jk(tau) Tk(x)`.
It avoids target resampling; stable Bessel evaluation and rounding of the
stored coefficients remain implementation questions. The polynomial truncation
still needs global admission, and combining its parity components is a
separate transform choice. [Low–Chuang, 2017, equations 16–17][hamiltonian];
[Gilyén et al., 2018 v1, Lemma 57][qsvt]

For sign and spectral filters, compare analytic smooth-window constructors
against the numerical methods below. Low–Chuang construct error-function
surrogates for sign and rectangular windows and then approximate them by
Chebyshev polynomials; transition width and target tolerance are explicit
parameters. Their surrogate error and polynomial truncation error are
separate contributions. [Low–Chuang, 2017, Appendix A][windows]
Analytic reciprocal constructors belong in the same comparison, with their
fitting-gap, normalization, and global-growth conditions tracked explicitly.

This is the strongest first baseline for smooth functions available through
point evaluation. Battles–Trefethen's Theorem 2.1 bounds interpolation error by
`(2 + 2 log(n)/pi)` times the best degree-`n` uniform error. It gives algebraic
convergence when derivatives have bounded variation and geometric convergence
for functions analytic in an enclosing ellipse. Thus logarithmic degree growth
with inverse tolerance requires an analyticity region with fixed bounds;
there is no universal degree/tolerance law for arbitrary continuous targets.
Their construction uses FFT transforms between samples and Chebyshev data.
[Battles–Trefethen, 2004, §§2, 5][bt]

Aurentz–Trefethen's `standardChop` detects a plateau in the normalized monotone
coefficient envelope and chooses a cutoff near its start. This is a practical,
noise-aware resolution heuristic, with deliberately flexible tolerance
semantics, rather than a theorem certifying the unsampled target error.
Investigate it alongside a stricter requested-tolerance policy and independent
validation. Retain coefficients in the Chebyshev basis; use Clenshaw evaluation.
[Aurentz–Trefethen, 2017, §§4–7 and appendix][chop]

**Project experiment:** compare nested extrema grids with a fast DCT-I against
root-node grids using the existing FFT-based DCT-II. The current repository
DCT-I is a direct matrix implementation, so reusing it does not yield
`O(n log n)` construction. Check transform normalization and exact structural
parity; count all target calls and retained samples.

### 2. Barycentric polynomial Remez, retaining independent certification

Pachón–Trefethen update Remez using barycentric interpolation and recursive
Chebyshev rootfinding. For continuous real targets on one interval, classical
alternation characterizes the best uniform polynomial; that mathematical
result does not certify every finite-precision algorithmic output. Their
closed formula for the leveled error avoids a generic dense alternation solve.
Scaled/logarithmic barycentric weights address overflow, while extrema
location remains essential. Reported high-degree examples are empirical,
including reduced accuracy when reference nodes become poorly conditioned.
[Pachón–Trefethen, 2009, §§2–4][remez]

**Project experiment:** compare this construction against the current
Chebyshev/dense-QR exchange, initially on the same single-interval problems.
Convert the final barycentric polynomial to Chebyshev coefficients by stable
sampling/transformation, and certify that final stored polynomial. Keep
representation-conversion error distinct from optimization error. Parity,
positive weighting, and disconnected fitting sets merit explicit extensions;
do not presume the unmodified alternation count applies after changing the
approximation space. For odd parity a reduction `p(x)=x q(x^2)` changes the
error weighting and requires careful treatment at zero.

### 3. Globally bounded, parity-constrained minimax: exchange/LP versus SOS

Dong–Larsen–Lin–Sarkar explicitly distinguish fitting subsets from global bound
constraints in real parity-restricted QSP. Their August 2026 preprint presents
a discretized linear program and Remez/active-set construction. Finite-grid
feasibility can miss violations between nodes. Numerical examples show both
useful results and instability/suboptimality, including singular-value
amplification. Their nonlinear Fourier retraction is a heuristic that repairs
near-feasibility using completion and phase synthesis; it is not a proof that
arbitrary infeasible polynomial inputs are safe for existing synthesis.
[Dong et al., 2026, §§2.2–4][constrained]

**Project experiment:** investigate parity-restricted Chebyshev LP with
constraint generation from global violation searches, versus active-set
exchange. Measure approximation error **after** any amplitude rescaling.
Keep retraction as a separate research question because it crosses the desired
approximation/synthesis boundary. The paper's floating-point extrema checks
would need stronger enclosure evidence for this repository's admission
contract. No unconditional convergence or speedup claim is justified here.

An alternative deserves consideration before choosing an LP backend:
Papp's sum-of-squares interpolants express univariate polynomial
nonnegativity on intervals through well-scaled semidefinite formulations.
The paper separates approximation of nonpolynomial constraints from the
polynomial optimization problem and studies interpolation-based scaling.
[Papp, 2017, §§3–5][sos]
For real `p`, apply this idea to `1-p` and `1+p`, with restricted parity in the
coefficient space. This proposed application is an inference. It offers a
continuum formulation, but a numerical SDP result still needs verified
feasibility; it also introduces substantial solver and workspace complexity.
For nonpolynomial target-error constraints, include surrogate error explicitly.

### 4. Weighted least squares for sampled or costly targets

Cohen–Migliorati prove stability and near-optimal accuracy in `L2` under
specified random sampling and weighting conditions. With an orthonormal
basis of dimension `m`, sampling proportional to its squared-basis sum and
reciprocal weighting gives a sufficient sample count of order `m log m`, with
specified probability/expectation guarantees. This is not a uniform-error or
contractivity theorem. Noise and the chosen target measure matter.
[Cohen–Migliorati, 2017, Theorem 2 and Corollary 1][wls]

**Project experiment:** use a parity-restricted orthogonal basis and QR/SVD
for noisy/tabulated targets or expensive evaluations. Compare deterministic
oversampling separately from the paper's random design; do not transfer the
random theorem to an arbitrary grid. Weighted `L2` and weighted uniform
minimax are different objectives. An interval-union measure can emphasize
relevant spectral bands, while admission still covers the entire required
domain. This is a useful optional route or initializer, without a claim that
it minimizes QSVT degree for a uniform-error requirement.

### 5. Rational AAA/minimax as a separate-route comparator

AAA constructs rational functions on real or complex sample sets using greedy
support-point selection and barycentric weights obtained by SVD. The original
algorithm states `O(M m^3)` work for `M` samples and `m` support points. Its
sampled stopping criterion is not a continuum error certificate; pole handling
and near-cancelling pole/zero pairs need attention.
[Nakatsukasa–Sète–Trefethen, 2018, §§2–3][aaa]

Filip et al. combine AAA-Lawson initialization with barycentric rational
Remez, reporting robust minimax calculations for difficult singular targets.
Their numerical successes do not imply universal convergence or transferable
QuEST-QSVT timings. [Filip et al., 2018, §§4–6][rational]

**Project experiment:** use rational approximations as an offline comparison
to expose targets for which polynomial degree is intrinsically expensive.
Any executable rational route requires its own quantum construction,
denominator/pole conditions, conditioning, error budget, and cost model.
A degree-`m` rational approximant is not a degree-`m` polynomial QSVT input.
This investigation therefore cannot silently replace polynomial approximation.

## Cost and parallelism to measure

These are operation/storage counts inferred from the specified elementary
implementations, not measurements or blanket complexity guarantees. Let `n`
be polynomial degree, `m` the number of retained basis functions/support
points, `M` sample points, and `q` LP constraint rows. Root isolation,
certification, callable cost, and iteration counts must be accounted separately.

| Route | Construction and resident data | Natural independent work; sequential dependency |
| --- | --- | --- |
| Chebyshev | FFT-based transform: `O(n log n)` arithmetic and `O(n)` arrays, excluding backend scratch; explicit matrix DCT-I: `O(n^2)` matrix data/work | Target evaluations and independent problems; adaptive refinement decisions are sequential. |
| Barycentric Remez | Direct weight products/sums: `O(n^2)` work, `O(n)` weight data; evaluating at `M` points: `O(Mn)`; avoids current dense `O(n^2)` alternation matrix and cubic QR arithmetic | Point evaluations and extrema subproblems; exchange iterations depend on prior references. |
| Constrained LP/active set | Dense LP coefficients: `O(qm)` storage; active-set dense solve: quadratic matrix storage; complete cost depends on solver and iterations | Constraint evaluations and independent fitting problems; active-set/constraint-generation updates are sequential. |
| SOS interpolation | Degree-dependent PSD blocks and solver workspaces; inspect actual formulation before assigning a total bound | Basis assembly and independent intervals/problems; solver factorization dominates many formulations. |
| Weighted LS | Dense QR: `O(Mm^2)` arithmetic and `O(Mm)` matrix data; streaming alternatives are separate algorithms | Sample/basis rows and independent problems; factorization and adaptive degree choices require coordination. |
| Original AAA | `O(Mm^3)` published SVD work; explicit Loewner/Cauchy arrays require `O(Mm)` entries | Sample evaluation/matrix entries; greedy support selection and repeated SVDs are sequential. |

HPX parallelism is a proposed implementation mapping, not a finding from these
papers. Favor coarse batches, explicit callable thread-safety, bounded
workspaces, and deterministic reductions where required. Directed rounding
must remain valid inside each certifying task. Avoid multiplying HPX workers
by internally threaded linear-algebra/FFT workers without measurement.

## Existing primitives and investigation gates

The inspected [Chebyshev utilities](../../../src/qsp_tools/utils/include/chebyshev.hpp)
provide Clenshaw evaluation; the
[DCT implementation](../../../src/utils/include/dct.hpp) supplies transform
building blocks with the DCT-I caveat above.
The [current Remez API](../../../src/qsp_tools/utils/include/remez.hpp)
already owns certifying callables, maps intervals, bounds resources, and
distinguishes termination/evidence states. Its
[focused tests](../../../test/qsp_tools/remez/) are useful reference cases,
not evidence that the proposed methods already exist.
Reuse the [interval foundation](../../../src/intervals/include/intervals.hpp),
[root-isolation machinery](../../../src/qsp_tools/utils/include/critical_points/root_isolation.hpp),
and [certified disc-norm API](../../../src/qsp_tools/utils/include/polynomial/disc_norm.hpp)
where their mathematical domains match. Legacy scalar norm searches are not
substitutes for certified evidence. Internal graph machinery remains an
implementation detail, not a proposed installed API.

Before selecting an implementation, run matched-degree and matched-error
experiments on oscillatory exponential/sine/cosine targets across time scales,
other analytic targets, limited-smoothness targets, narrow transition
bands, inverse/sign targets on disconnected sets, near-saturation targets,
and noisy sampled data. Record target calls, construction time, peak memory,
degree, global bound margin, error before/after scaling, failure mode, and
admission cost separately. Identify estimates, interval enclosures, and
mathematical guarantees distinctly. Compare static-dispatch sequenced and
HPX execution with the same numerical policy. These experiments can justify
which methods to implement; the literature alone does not choose one winner.

## Primary sources inspected

Full text was inspected for the central algorithms and limitations cited
above; links below point to author copies or arXiv. The 2026 constrained
minimax source is a preprint. Source examples are dated results from their
authors, not reproduced benchmarks in this repository.

[bt]: https://people.maths.ox.ac.uk/trefethen/publication/PDF/2004_107.pdf
[chop]: https://people.maths.ox.ac.uk/trefethen/aurentz_trefethen_toms_final.pdf
[remez]: https://people.maths.ox.ac.uk/trefethen/publication/PDF/2009_132.pdf
[constrained]: https://arxiv.org/html/2608.30937v1
[sos]: https://arxiv.org/pdf/1512.06796
[wls]: https://arxiv.org/pdf/1608.00512
[aaa]: https://arxiv.org/html/1612.00337v2
[rational]: https://people.maths.ox.ac.uk/trefethen/remezR2_arxiv.pdf
[hamiltonian]: https://arxiv.org/pdf/1606.02685v2
[qsvt]: https://arxiv.org/pdf/1806.01838v1
[windows]: https://arxiv.org/pdf/1707.05391v1
