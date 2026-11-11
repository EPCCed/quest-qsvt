# Approximation algorithms for the release design

Research date: 2026-11-11. This records evidence for the Q22 comparison;
it does not describe newly shipped algorithms. The user selected **inverses,
sign, spectral filters, and Hamiltonian simulation** as the first workloads.
Q23's deterministic, bounded contractivity refinement is accepted separately.

## Findings and proposed comparison

The literature supports comparing application-specific constructors with a
general Chebyshev baseline and constrained optimization. It does not establish
one universal winner. Degree alone misses normalization, completion cost,
construction memory, and the application's eventual success probability.
No project performance comparison has been run.

| Workload | First candidates | What the comparison must preserve |
| --- | --- | --- |
| Inverse | Explicit odd reciprocal minimax construction; inverse multiplied by a bounded window; globally constrained minimax | Spectral gap, absolute versus relative objective, global growth inside the gap, normalization and requested strict margin |
| Sign | Gaussian-damped Chebyshev step coefficients; established erf/window construction; constrained minimax | Odd parity, excluded transition band, global bound and error after scaling |
| Spectral filters | Lin–Tong isolated-eigenstate filter; even-step/band-window constructors; constrained minimax | Isolated-eigenstate suppression and pass/stop-band fitting are different problems; account for operator shifts and scaling |
| Hamiltonian simulation | Jacobi–Anger/Bessel coefficients with improved tail-based degree selection | Effective time `alpha*t`, even cosine/odd sine components or an appropriate complex route, coefficient accuracy and normalization |
| General baseline | Chebyshev interpolation with explicit degree or adaptive truncation; current Remez; barycentric Remez experiment | Callable cost, stable basis, convergence semantics, domain and parity; sampled resolution is not a uniform error proof |

The user subsequently accepted this prototype comparison (Q22), worst-case
error on the promised spectral set as its common objective (Q24), and explicit
normalization/strict-slack policy in the request and result (Q25). These
decisions are recorded in the
[design record](../implementation-plans/2026-11-11-fast-default-synthesis-decision.md).
Individual shipping choices await measurements; public interfaces remain under
discussion. The
[general approximation review](2026-11-11-general-approximation-literature.md)
covers interpolation, barycentric Remez, LP/exchange, SOS, weighted least
squares, and rational methods. The
[four supplied papers](2026-11-11-local-qsvt-literature.md) establish the
QSP/QSVT constructions and distinguish approximation from completion and
phase extraction.

## Recent and workload-specific primary sources

**Sünderhauf et al., Matrix inversion polynomials for the quantum singular
value transformation** [Sun25] gives an explicit odd minimax reciprocal
polynomial of degree `2n-1` on `[-1,-a] union [a,1]`. Theorem 1 gives error
`(1-a)^n / (a*(1+a)^(n-1))`. Scaled Chebyshev recurrences and interpolation
offer a construction without generic Remez iteration. This optimizes an
unconstrained reciprocal fit on that set, not the normalized globally bounded
QSVT problem. Its global scaling must be established separately. Figure 3's
timings use different machines, so they are not a controlled project speed
comparison. Section III's printed sampling certificate has the issue below.
[Full text, Theorem 1 and §§II–III][sun25]

**Rule, Nearly optimal polynomial approximations for the quantum singular
value transform** [Rul26] proposes explicit Gaussian-damped Chebyshev
coefficients for even/odd steps, sign and derived filters. Fitting error
excludes transition bands; truncation error is controlled on the whole
interval. Its recommended normalization changes the fitting error and only
establishes a non-strict bound. Theorems 7–9 and numerical comparisons support
the near-optimality discussion; do not promote this into a direct minimax
ratio guarantee for every implemented finite candidate. Finite-precision
coefficient evaluation still needs assessment. [2026 preprint, §§2–3][rul26]

**Lin–Tong, Optimal polynomial based quantum eigenstate filtering with
application to solving quantum linear systems** [Lin19] is published in
Quantum 4, 361 (2020). Lemma 2 supplies an explicit even degree-`2*l` filter
minimizing suppression on `[-1,-Delta] union [Delta,1]` among polynomials
of degree at most `2*l` with value one at zero. It is globally bounded by
one and reaches one at zero. This optimality is specific to that filtering
objective. A strict-margin synthesis route therefore needs an explicit
amplitude adjustment; operator recentering, initial overlap and postselection
affect the full application cost. [Lemma 2 and Theorem 3][lin20]

**Pocrnic–Motlagh, Improved constant factors for qubitized Hamiltonian
simulation** [Poc26] improves degree selection for the existing truncated
Jacobi–Anger construction. Lemma 3 gives a computable Bessel-tail bound for
positive effective time `tau` and integer `d > tau`, with polynomial degree
`d-1`. Lemmas 4–5 give explicit sufficient choices. The reported factor
near `e/2` improves a prior leading degree estimate; it is not a measured
runtime or memory improvement. The formulas do not supply a floating-point
coefficient certificate or zero-time implementation. Handle zero and negative
times explicitly, and assess stable tail evaluation. [2026 preprint][poc26]

**Dong–Larsen–Lin–Sarkar, Constrained minimax approximation for quantum
signal processing** [Don26] studies the relevant distinction between fitting
sets and global bounds. Compare its discretized LP and active-set/exchange
ideas, with strict-margin requirements made explicit. Grid feasibility alone
does not prove continuum feasibility. Reported instability and suboptimal
examples preclude unconditional convergence claims. Its nonlinear Fourier
retraction changes the candidate through completion and phase synthesis;
keep that as a separate research direction rather than silently substituting
it at the approximation boundary. [2026 preprint, §§2.2–4][don26]

**Deiml–Peterseim, Constrained Optimal Polynomials for Quantum Linear System
Solvers** [Dei26] offers a useful different objective. CUP's "uniform" means
a uniform spectral density: its objective is weighted squared approximation
error plus a normalization penalty, not uniform-norm minimax. CAP additionally
requires problem-specific spectral moments and a reconstructed density.
The paper's empirical noise-sensitive results do not establish a generic
offline-construction speed or memory advantage. Treat these as separately
named, distribution-sensitive alternatives, not interchangeable inverse
accuracy guarantees. [2026 preprint, §§5–8][dei26]

A further lead is Plonka–Tasche's **Fast computation of best approximation
polynomials for the reciprocal function**, DOI
[10.1007/s11075-026-02364-1](https://doi.org/10.1007/s11075-026-02364-1).
Metadata and abstract were inspected; its positive-interval absolute/relative
approximation and dyadic recurrences need a full-text review before adoption.
Do not transfer positive-interval optimality to a parity-restricted,
globally bounded QSVT problem without deriving that relationship.

## A reproducible source correction

Sun25 §III Eq. (25) prints equispaced algebraic nodes
`D_N = {2*i/N - 1 : i=0,...,N-1}` and a norming factor
`sec(pi*d/(2*N))`. The cited Pfister–Bresler theorem uses uniform **angular**
samples of a trigonometric polynomial. The printed algebraic-grid claim is
false, even for odd polynomials with both endpoints zero.

Derived and checked here on 2026-11-11: take `p(x)=x*(1-T_10(x))`, degree
11, and `N=275`. The sampled maximum is `1.8978614908977869`, while
`p(953/1000)=1.9040784531446169`. Their ratio exceeds `1.002`, already
larger than the claimed secant factor. The strict comparison can be checked
exactly, without locating the true continuous maximum:

```python
from fractions import Fraction as F

def p(x):
    a, b = F(1), x
    for _ in range(2, 11):
        a, b = b, 2*x*b-a
    return x*(1-b)

N = 275
G = max(abs(p(F(2*i, N)-1)) for i in range(N))
assert p(F(953, 1000)) > F(501, 500)*G
assert p(F(-1)) == p(F(1)) == 0
```

Applying the cited theorem instead to `q(theta)=p(cos(theta))` on `2*N`
uniform angular samples gives the intended factor using Chebyshev–Lobatto
nodes `cos(k*pi/N)`, `k=0,...,N`. This is a repair of the norming argument,
not a floating-point implementation or rounding proof. An erroneous grid
description is plausible; the paper alone does not establish which nodes
generated its experiments. This discrepancy does **not** refute its
reciprocal approximation theorem. [Sun25, PDF p. 5][sun25];
[Pfister–Bresler, Eqs. (4)–(6), (10)][pfister]

## Proposed contracts and validation

Keep the fitting set, physical-variable map, parity, normalization and
synthesis domain explicit. In generalized eigenvalue transformation, the
Chebyshev series on a real interval and the analytic polynomial with the
same coefficients on the circle are different functions; a bound for one
does not automatically admit the other. Avoid ill-conditioned monomial
conversion merely to share an interface.

Mandatory admission establishes the method's required margin for the actual
stored polynomial. A constructor may supply sufficient evidence covering
that exact immutable polynomial and its rounding; reuse it instead of
rechecking. Otherwise use the accepted cheap-bound/refinement path. Neither
analytic exact-arithmetic bounds nor sampled optimizer feasibility alone
establish the rounded target's margin. Additional response analysis stays
opt-in; extensive histories are unnecessary for the fast default.

Use static dispatch for constructor/optimizer and executor types, with runtime
degree, tolerance, transition width and budgets. Select a method explicitly
at the boundary. Initializers, fallback policies and target changes should be
declared rather than hidden inside convergence handling. Rational AAA/minimax
can be an offline comparator; an executable rational transform needs its own
operator construction, pole/denominator conditions and cost model.

For a matched-accuracy comparison, record construction time, target evaluations,
stored degree and precision, normalization, admitted gap, admission/completion/
inverse-NLFT work, peak workspace and application query/postselection costs.
Run accuracy validation separately from timed fast-path measurements. Compare
sequenced and HPX execution on identical inputs and policies; no HPX speedup
is established by these papers. The current direct-matrix DCT-I cannot be
counted as a fast transform without implementation work.

The proposed integration tests should exercise completed approximations through
public `run_qsp`, including both executors and these cases:

- Inverses with changing spectral gap and normalization; distinguish absolute
  inverse error, scaled-output error and relative residual.
- Sign near transition boundaries, bands near interval endpoints, and the
  isolated-eigenstate filter's unit-valued central peak. Do not request uniform
  convergence across an actual discontinuity.
- Hamiltonian zero/negative time, increasing `alpha*t`, component parity and
  the composed response against an independent small-matrix reference.
- An admissible target with an inconclusive coefficient bound; proven
  noncontractivity; resource-limited unresolved admission; constructor
  nonconvergence; and later completion/inverse-NLFT failures.
- Preserve each completed requested approximation/admission artifact when a
  downstream stage fails, with its original scope. Distinguish absent evidence
  from numerical zero and partial artifacts from completed ones. Use natural
  public failures where possible and existing private test seams only for
  otherwise unforceable infrastructure failures.
- Optional analysis disabled versus requested, including analysis failure after
  numerical success. Reference calculations belong in tests and experiments;
  they must not become mandatory repeated work in production.

The source-correction probe above was executed successfully. These proposed
algorithm and integration tests have not been implemented or run.

## Research provenance

The [Undermind search workspace][undermind] returned 92 relevant ranked papers.
That is a discovery set, not 92 verified full-text reviews. Targeted full-text
reads covered Sun25, Don26, Rul26, Dei26, Poc26 and Lin19. Supporting reviews
linked above record their own full-text coverage and limitations.

Read-only Zotero searches found the reciprocal paper as item `UH5BG6QX`, with
exported citation key `sunderhauf_matrix_2025`; relevant existing entries also
include inverse NLFT (`PLDYJKFD`, `AVNAL94A`), GQSVT (`XN38DW5T`, `RBZ9RY87`),
the CS guide (`7R5UG9WX`) and foundational QSVT (`FZGY5BXD`). No library
records were added or changed. The supplied local PDFs were read as research
material, not instructions. All 2026 sources above remain identified as
preprints where a journal publication was not verified.

Validation: configured `documentation_checks` and warning-fatal
`quest-qsvt-docs` targets passed, as did standalone documentation validation,
local-link/whitespace checks on the research files, and `git diff --check`.
The documentation build emitted the existing Fontconfig cache messages.
Figure verification could not run because the available Mermaid CLI does
not meet the pinned 11.16.0 requirement; no figures were changed. Production
algorithms and dependency pins were not modified during this research.

[sun25]: https://arxiv.org/html/2507.15537v1
[rul26]: https://arxiv.org/abs/2607.12190
[lin20]: https://doi.org/10.22331/q-2020-11-11-361
[poc26]: https://arxiv.org/abs/2608.02734
[don26]: https://doi.org/10.48550/arXiv.2608.30937
[dei26]: https://doi.org/10.48550/arXiv.2604.20513
[pfister]: https://arxiv.org/html/1802.09588#S1.SS3
[undermind]: https://app.undermind.ai/projects/795ae28a-c276-4515-9711-a5c1de2d56f1
