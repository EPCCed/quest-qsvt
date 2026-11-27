# Constrained minimax comparison

This preliminary, source-only note records the formulation, prototype design
and exact reference checks. It makes no measured comparison, optimizer
recommendation or default-selection claim.

The original `constrained_lp` and `constrained_exchange` campaign adapters are
preserved in the [common campaign harness](approximation_comparison.md).
Their numerical algorithms are also available as explicitly selected installed
`ConstrainedMinimax` strategies; see the
[public construction guide](../guides/qsp_synthesis.md#explicit-constrained-construction).
The detailed campaign fields and measurement protocol below describe those
original adapters. Large comparison campaigns and performance-based selection
are deferred and are not production acceptance requirements. Both algorithms
construct a polynomial in the same parity-restricted Chebyshev space and use
the same finite constraints and separation samples. Their numerical outputs
still pass the ordinary preparation and contractivity admission of the actual
stored synthesis target.

## Problem and evidence scopes

Write physical coordinates as `x = center + radius*y`, with positive radius.
The fitting set is the declared union of closed physical intervals, mapped
into `[-1,1]`; it can include isolated points. The construction bound applies
on the full standard interval. For the selected Chebyshev indices `J`, both
methods solve the numerical approximation of

\f[
 \min_{c\in\mathbb{R}^{|J|},\ t\geq0} t,\qquad
 |\sum_{j\in J}c_jT_j(y)-s f(x)|\leq t\quad(y\in F),\qquad
 |\sum_{j\in J}c_jT_j(y)|\leq\beta\quad(-1\leq y\leq1).
\f]

Here `t` alone is constrained nonnegative; coefficients are free real
variables. The output scale is `s=(1-strict_slack)/normalization`, evaluated
with the native scalar inputs. `global_bound` explicitly supplies `beta`
between zero and one for the **stored normalized polynomial**. It is
independent of the target scale and requested synthesis margin. There is no
post-construction rescaling, nonlinear Fourier retraction, or optimizer retry.
Forbidden-parity coefficients remain exact zeros in the degree-plus-one output.

Dong et al.'s constrained approximation formulation distinguishes the fitting
set from the full bound domain. Their exchange algorithm relaxes some bounds
and subsequently rescales; the independent prototypes here instead retain
the same bound rows in both finite models. Their algorithm's convergence or
performance claims do not transfer to these implementations.
See [Dong et al., §§1–3 and Eq. (3.7)](https://doi.org/10.48550/arXiv.2608.30937).

The `construction_constrained` fields have deliberately limited scope:

| Field | Meaning |
| --- | --- |
| `finite_objective` | Floating objective of the finite LP at the last completed optimizer solution. It is not a certified minimax lower bound. |
| `primal_residual` | Largest positive floating residual of the finite inequality rows. |
| `sampled_fitting_error` | Largest observed error on the declared separation samples, using the stored normalized polynomial. |
| `sampled_global_max` | Largest observed modulus on the global separation samples. |
| Iteration, row and evaluation counts | Charged construction activity, independent of wall time. |

Uniform fitting bounds, certified minimax lower bounds and certified optimality
gaps remain absent. A small finite optimizer residual or objective gap does
not establish a small approximation error. In particular, sampling cannot
establish continuum feasibility or the requested margin for rounded
coefficients. The real-interval construction bound also does not establish
disc contractivity for a generalized-control interpretation of the same
coefficient vector.

## Numerical methods and resources

Both methods form Chebyshev rows by recurrence and evaluate candidates with
Clenshaw recurrence. Fitting rows are `phi*c-t <= g` and `-phi*c-t <= -g`;
global rows are `phi*c <= beta` and `-phi*c <= beta`. The final row enforces
nonnegative `t`. Endpoint-inclusive Lobatto samples are generated separately
on every physical fitting piece and on the standard global interval. Target
values are evaluated before mapping physical nodes to the basis coordinate;
an affine round trip must not erase an isolated target. A singleton is evaluated
once. The prototypes accept requested degrees up to 128; larger requests report
a degree resource limit. Every separation pass adds at most the worst violated row pair from
each piece, in fixed piece order. Finding no sampled violation is a numerical
termination condition, not a root-isolation or continuum theorem.

The LP prototype uses a dense primal simplex tableau. It represents free
coefficients as `c=u-v`, with nonnegative `u,v`, and sets `t=M-z`, where `M`
is the maximum absolute fitting target in the current finite model. The
restriction `0<=t<=M` preserves the optimum because the zero polynomial with
`t=M` is feasible. The resulting initial slack basis is feasible without
Phase I. Entering variables and ratio ties follow deterministic Bland order.

The independent active-set method starts from that same zero polynomial and
uses rank-revealing QR of transposed active rows. It computes a projected
descent direction, scans all inactive rows for blocking steps, and examines
multiplier signs at a stationary point. Rank failure, numerical breakdown,
iteration limits and work limits remain explicit outcomes. It does not use
normal equations or an unconstrained alternation certificate. Inserting a
new constraint causes a charged cold restart in both methods.

For `m` allowed Chebyshev coefficients and `R` finite inequalities, the dense
simplex tableau has `(R+1)*(2*m+R+2)` binary64 entries, in addition to the
shared `R*(m+2)` matrix/right-side entries. The active-set model reserves a
conservative `16*(m+1)^2` scalar payload for its factorization and working
arrays. Sample storage, coefficient ownership and vector allowances are
included before the corresponding allocations. These are modeled dynamic
payloads, not allocator high-water marks or whole-process RSS. The common
harness measures process memory separately. Logical work and optimizer
iteration budgets are cumulative across constraint-generation restarts.

## SOS and dependency assessment

An interval SOS formulation can impose exact polynomial nonnegativity using
well-scaled interpolation values. For degree `D=2k`, the representation on
`[-1,1]` uses Gram block orders `k+1,k`; for `D=2k+1`, it uses `k+1,k+1`.
There are `D+1` interpolation equalities per nonnegative polynomial. Weighted
interval factors require orthogonalizing the weighted sampled basis, not
merely reusing unweighted Chebyshev orthogonality.
See [Papp, Eqs. (4)–(5), §4 and Lemma 6](https://doi.org/10.1137/15M1053578).

With two nondegenerate fitting intervals, `beta±p` and the two fitting
inequalities on each interval give six nonnegativity polynomials before
symmetry reduction. For six equal-degree inequalities, the following are
derived binary64 array sizes, **not measurements or solver workspace bounds**:

| Degree | Full Gram bytes | Sampled basis bytes | Expanded dense constraints | Dense equality Schur matrix |
| ---: | ---: | ---: | ---: | ---: |
| 16 | 6,960 | 13,872 | 118,320 | 83,232 |
| 64 | 101,424 | 202,800 | 6,592,560 | 1,216,800 |
| 256 | 1,585,200 | 3,170,352 | 407,396,400 | 19,022,112 |
| 1024 | 25,215,024 | 50,430,000 | 25,845,399,600 | 302,580,000 |

For Gram orders `b1,b2`, these counts are respectively
`8*K*sum(bi^2)`, `8*K*(D+1)*sum(bi)`,
`8*K*(D+1)*sum(bi^2)` and `8*(K*(D+1))^2`, with `K=6`.
A solver that explicitly exploits the sampled rank-one structure could avoid
the expanded dense constraints; interpolation scaling alone does not provide
that solver. Papp's reported solver experiments do not establish this saving.
Primal/dual copies, cone scaling, presolve, factorization and sparse fill
remain additional costs.

A nonpolynomial target needs an independently bounded surrogate error to
transfer SOS results to the requested function. A gapped reciprocal admits
an exact alternative: on each sign-definite fitting piece,
`|p-s/y|<=t` is equivalent to the two polynomial inequalities obtained by
multiplying by `|y|`. Their degree is at most `d+1`, while global-bound
inequalities retain degree `d`. Omitting the `|y|` multiplying `t` would change
the objective to residual approximation. Solver feasibility alone supplies
neither validated Gram positivity nor exact interpolation equalities for
rounded coefficients.

The native prototypes use existing Eigen and standard-library facilities.
They add no mandatory LP or SDP package. The prior dependency inventory found
an optional SciPy/HiGHS route in the pinned scientific Python environment,
but its process startup, model reconstruction, serialization and solver
workspace would need separate measurements. An executable-only CSDP package
does not establish a supported development dependency. The algebraic SOS
storage advantage alone is insufficient grounds for adopting an optimizer.

## Independent mathematical checks

On 2026-11-26, Mathematica 15.0.1 passed all twelve exact tests in
`test/qsp_tools/benchmarks/approximation/mathematics/constrained-reference.wlt`
in a fresh kernel with a 1 GiB per-file limit. They check the split-variable
and objective transformation, exact inverse/sign/soft-peak examples, KKT
signs, a missed grid maximum and insufficient strict margin. The independently
verified inverse example has fitting target `1/(2y)`, fitting pieces
`[-1,-1/2]` and `[1/2,1]`, degree one with odd parity, and `beta=3/4`.
Its exact polynomial is `(3/4)T1`, with fitting error `5/8`.
`test_native_constrained.cpp` checks that example through the concrete native
construction seam. Exact algebra supplies the expected answer; native
qualification and campaign measurements remain distinct evidence.
