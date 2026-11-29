# Constrained minimax approximation

`ConstrainedMinimax<ConstrainedMethod::simplex>` and
`ConstrainedMinimax<ConstrainedMethod::active_set>` construct a polynomial that
approximates a target on declared fitting pieces while bounding its modulus on
the whole standard interval. Both are explicitly selected installed strategies
in `qsp_approximation_constrained.hpp`; see the
[QSP synthesis guide](qsp_synthesis.md) for how approximations compose with
synthesis. Both methods construct a polynomial in the same parity-restricted
Chebyshev space and use the same finite constraints and separation samples.
Their numerical outputs still pass the ordinary preparation and contractivity
admission of the actual stored synthesis target.

## Problem and result scope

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
set from the full bound domain; their exchange algorithm relaxes some bounds
and subsequently rescales, whereas both methods here retain the same bound
rows in the finite model. Their convergence or performance claims do not
transfer to these implementations.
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
not establish a small approximation error. Sampling cannot establish
continuum feasibility or the requested margin for rounded coefficients. The
real-interval construction bound also does not establish disc contractivity
for a generalized-control interpretation of the same coefficient vector.

## Numerical methods and resources

Both methods form Chebyshev rows by recurrence and evaluate candidates with
Clenshaw recurrence. Fitting rows are `phi*c-t <= g` and `-phi*c-t <= -g`;
global rows are `phi*c <= beta` and `-phi*c <= beta`. The final row enforces
nonnegative `t`. Endpoint-inclusive Lobatto samples are generated separately
on every physical fitting piece and on the standard global interval. Target
values are evaluated before mapping physical nodes to the basis coordinate, so
an affine round trip cannot erase an isolated target; a singleton is evaluated
once. Requested degrees above 128 report a degree resource limit. Every
separation pass adds at most the worst violated row pair from each piece, in
fixed piece order. Finding no sampled violation is a numerical termination
condition, not a root-isolation or continuum theorem.

The simplex method uses a dense primal simplex tableau. It represents free
coefficients as `c=u-v`, with nonnegative `u,v`, and sets `t=M-z`, where `M`
is the maximum absolute fitting target in the current finite model. The
restriction `0<=t<=M` preserves the optimum because the zero polynomial with
`t=M` is feasible, so the initial slack basis is feasible without Phase I.
Entering variables and ratio ties follow deterministic Bland order.

The active-set method starts from that same zero polynomial and uses
rank-revealing QR of transposed active rows. It computes a projected descent
direction, scans all inactive rows for blocking steps, and examines multiplier
signs at a stationary point. Rank failure, numerical breakdown, iteration
limits and work limits remain explicit outcomes. It does not use normal
equations or an unconstrained alternation certificate. Inserting a new
constraint causes a charged cold restart in both methods.

For `m` allowed Chebyshev coefficients and `R` finite inequalities, the dense
simplex tableau has `(R+1)*(2*m+R+2)` binary64 entries, in addition to the
shared `R*(m+2)` matrix and right-hand-side entries. The active-set model
reserves a conservative `16*(m+1)^2` scalar payload for its factorization and
working arrays. Sample storage, coefficient ownership and vector allowances are
admitted before the corresponding allocations. These are modelled dynamic
payloads, not allocator high-water marks. Logical work and optimizer iteration
budgets are cumulative across constraint-generation restarts.
