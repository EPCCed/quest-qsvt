# Reciprocal comparison prototypes

The reciprocal comparison adapters in `test/qsp_tools/benchmarks/approximation/`
are preserved build-tree tools. Their coefficient kernels are now shared with
the [installed reciprocal strategies](../guides/reciprocal_approximation.md).
The following records the original comparison interpretation and provenance;
production support does not depend on a performance campaign or change the
default method. Actual stored targets still require normal admission.

## Physical promise and explicit reciprocal

The physical variable is x, the positive physical radius is R, and y=x/R.
For a physical gap g, define a=g/R. Both methods fit 1/x on
[-R,-g] union [g,R], with 0<g<R. Their coefficients are exactly odd in y.
A nonzero map center is unsupported: shifting an inverse changes the function
and generally its parity. The serialized parameters retain physical g and R;
the numerical constructor uses their binary64 quotient.

For degree 2n-1, define

\f[
r=\frac{1-a}{1+a},\qquad t(y)=\frac{2y^2-1-a^2}{1-a^2},\qquad
P_{2n-1}(y)=\frac{1-(-1)^n\frac{(1+a)^2}{2a}r^n
 [T_n(t(y))+rT_{n-1}(t(y))]}{y}.
\f]

The quotient has a removable singularity and defines an odd polynomial with
P(0)=0. The exact polynomial is the absolute minimax reciprocal on the gapped
set, with error

\f[
E_{\rm abs}=\frac{(1-a)^n}{R a(1+a)^{n-1}}.
\f]

This theorem concerns the exact polynomial P(y)/R and its fitting set. It does
not bound central-gap growth or the rounded coefficient error, and it is not a
residual-minimax theorem. See [Sünderhauf et al., Theorem 1 and Section III](https://arxiv.org/abs/2507.15537).

`sunderhauf_reciprocal` constructs F_j=(-r)^j T_j(t) in Chebyshev coordinates.
The recurrence uses the bounded multiplier
`-2*r*t=2*(a*a-T_2)/(1+a)^2`, avoiding separately overflowing Chebyshev values
at the gap center. Backward division of the nonconstant even numerator
coefficients yields the odd quotient. Neither construction nor evaluation
subtracts nearly equal numerator values and divides them by a small y.
Evaluation uses the retained Chebyshev representation and Clenshaw recurrence.
The algorithm uses quadratic work and linear coefficient storage, with a
declared prototype cap of degree 511 and preflighted coefficient, byte, and
logical-work caps.

## Windowed inverse and its bounded interpretation

`windowed_inverse` multiplies the full finite removable inverse

\f[
g_b(y)=\frac{1-(1-y^2)^b}{y}
=4\sum_{j=0}^{b-1}(-1)^j
\left[2^{-2b}\sum_{i=j+1}^{b}\binom{2b}{b+i}\right]T_{2j+1}(y)
\f]

by the high-pass complement of the reusable integrated-Gaussian window.
Binomial probabilities and their tails are formed without factorials or
large binomial integers. This is the full finite series of degree 2b-1;
there is no separately truncated degree whose index could be confused with
the actual odd degree.

The window has even requested degree w=`window_degree`, nominal edge 3a/4,
and smoothing k in the standard coordinate. Its shifted-erf arguments are
mapped into [-1,1], using the degree-w+1 odd erf polynomial and internal
smoothing k*(1+3a/4). The latter is capped at 32 by the inherited finite Bessel
prototype. The convolution stays in Chebyshev coordinates, and total requested
degree is 2b-1+w. Invalid subtraction/parity and resource requests are rejected
before degree-dependent allocation. Actual stored degree is reported after
any rounded trailing zeros.

The exact smooth high-pass window lies in [0,1]. Its finite stored polynomial
W does not inherit that bound automatically. The constructor records
`stored_window_coefficient_l1_upper_bound` L, formed by nonnegative additions
in round-to-nearest mode followed by one representable step upward per sum.
Finite L bounds the modulus of the stored window throughout real [-1,1],
including both transition bands. Thus W/L is a bounded window, with explicit
compensating factor L in the inverse amplitude: `(L*g_b)*(W/L)=g_b*W`.
There is no extra hidden division of the requested fitting target.

The recorded L does not bound convolution rounding, the product's actual
stored norm, or an analytic-disc lift. The whole product uses the request's
declared normalization and is admitted normally. Neither the source's
coupled epsilon/degree theorem nor its asymptotic query claim is asserted for
these fixed-degree choices. See [Martyn et al., Appendix C](https://doi.org/10.1103/PRXQuantum.2.040203)
and the [reusable window implementation](analytic_filter_comparison.md).

## Error and application accounting

With strict slack eta, whole-product normalization M, and s=(1-eta)/M, the
stored polynomial q represents s/x. The independent analysis reports

\f[
E_{\rm scaled}=\|q-s/x\|_F,\qquad
E_{\rm abs}=\|q/s-1/x\|_F=E_{\rm scaled}/s,\qquad
E_{\rm residual}=\|1-xq/s\|_F.
\f]

Residual weighting is different from absolute inverse error. The small
diagonal regression checks this distinction directly. Physical scaling by R
also remains in the target, rather than being silently absorbed into the
reported inverse error. Global and central-gap growth observations are
reported separately from fitting observations.

`reciprocals-v1.json` fixes seven physical-gap/normalization cases, seventeen
degree pairs, and two constructors per pair. Both executors use identical
numerical requests. The 82 planned baseline rows include fourteen expected
`CertifiedRemez` capability failures: its installed strategy does not support
the required odd disconnected fitting promise. Constrained approximation is
a separately qualified comparison; unsupported Remez rows are not successful
minimax comparators.

The half-gap and quarter-gap cases each include two normalizations. Smaller
normalizations deliberately expose fitting success with failed global
admission. The remaining cases include gap 1/8, gap 1/64, and non-dyadic
physical radius 13/10 with gap 3/10. The threshold is absolute inverse error
1/4, independent of the output scale. Construction, admission, reused
synthesis, paired process RSS, success mass, and the declared query model
are recorded by the [common campaign workflow](approximation_comparison.md).
This is a bounded fixed-degree comparison, not a minimum-degree search.

The reciprocal paper's equispaced algebraic-grid/secant claim is not used.
The independent exact check retains its counterexample
`p(x)=x*(1-T_10(x)), N=275`. No replacement angular norming certificate is
claimed. Public admission supplies the method precondition for each actual
stored target; sampled growth and fitting observations remain observations.

## Independent mathematics

`mathematics/reciprocal-reference.wl` checks low-degree exact public formulas
and twenty binomial-tail identities. The native worksheet independently
recovers Chebyshev coefficients from public formulas at 80 and 100 decimal
digits and two root-grid sizes. It compares those coefficients with the exact
serialized binary64 target and reports the coefficient difference separately
from sampled fitting, residual, central-gap, and global errors.

The native runner accepts the frozen auditor's `native-math-inputs.json` and a
fresh output directory. It preserves source/request/artifact identities,
records per-row errors and resource limits, and fails on incomplete or
unstable reference calculations. Successful reference precision checks alone
do not prove small native coefficient error or acceptable application error.
The exact and numerical classifications are retained in its report.

The sibling `verify_reciprocal_mathematics.py` checks report completeness and
source/input associations outside the kernel. Its coefficient-L1 threshold
is a numerical diagnostic, not a rounding or uniform-error certificate. The
maximum discrepancy, method, and actual degree remain visible even when that
diagnostic fails. A kernel exit code alone is insufficient evidence.

## Validation and measurement status

Focused native checks on 2026-11-27 covered both constructors, independent
low-degree coefficients, a small diagonal action, origin and near-origin
evaluation, non-dyadic physical scaling under directed caller rounding,
resource rejection, and retained admission evidence. In the admission test,
the degree-31 explicit reciprocal at gap 1/2 fits within 1e-6 on the checked
fitting points, fails at the norm stage for normalization 2, and is admitted
at normalization 8 with required margin 1/32. This is a regression result,
not an estimate of a minimum acceptable normalization.

The source evidence is `test_native_reciprocal.cpp` and the separate
`test_native_reciprocal_admission.cpp`, exercised through
`approximation_native_contract` at commit
`1d6c6ad7c1da2833723054c7b7f2543eb87bd805`. The versioned manifest contract
passed separately at `5e347ca12197746df0618bf1c6cfdc256c1e9b1f`.

The frozen campaign and actual-native Mathematica results are not yet
qualified. Consequently this page makes no constructor ranking, speed or
memory claim, adoption decision, or default recommendation. Those findings
require the recorded construction/synthesis samples, paired RSS, actual
stored-target admission, and independent application and coefficient checks.
