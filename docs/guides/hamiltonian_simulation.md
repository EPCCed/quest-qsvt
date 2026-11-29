# Hamiltonian simulation approximations

The installed `qsp_approximation_hamiltonian.hpp` constructs Chebyshev
approximations of `cos(tau*x)` and `sin(tau*x)` for Hamiltonian simulation by
the Jacobi–Anger expansion.

## Construction and synthesis

`HamiltonianCosine<Real>` and `HamiltonianSine<Real>` are typed targets, and
`JacobiAnger<Real>` is their static constructor. A target stores signed
**physical time**. Its `FixedDegreeRequest` supplies the physical energy
interval `[-alpha,alpha]`, with `alpha>0`; the constructor consequently uses
effective time `alpha*time`. The supported fitting set is the full physical
interval and the physical map must be symmetric about zero. Cosine supports
even or unrestricted requests, and sine supports odd or unrestricted requests.

Call `approximate(executor, JacobiAnger<Real>{}, target, request)` for a
fixed degree, or pass the same arguments to `run_function_qsp` for explicit
construction and synthesis. Completed approximations also compose through
`make_approximation_phase_request` and `run_approximation_qsp`. Both supported
executors use the same constructor contract. Synthesis admits the actual
stored polynomial through the usual contractivity boundary; neither a tail
estimate nor approximation normalization replaces admission. Retention and
explicit retry follow the common
[approximation composition contract](qsp_synthesis.md).

`select_jacobi_anger_degree<JacobiAngerTail::factorial>` and
`select_jacobi_anger_degree<JacobiAngerTail::kapteyn>` select a degree before
construction. They take a typed target, a validated fixed-request prototype,
and `JacobiAngerTailOptions<Real>`. The selected request preserves the
prototype's map, fitting set, normalization, slack, parity, result limit and
required admission margin, replacing only its degree. The separate selection
report records the chosen bound, signed effective time, first omitted order,
numerical log-tail estimate and prepaid search work. Pass its `request` to
the same fixed constructor. Its tolerance concerns the **unscaled exact
truncation**, rather than the rounded stored coefficients or the subsequent
synthesis response.

`JacobiAngerOptions` limits producer work and modelled workspace; common
construction separately limits immutable result ownership. Tail selection has
independent degree, iteration and work limits. Unsupported maps or parity
return `unsupported_request`; invalid numeric parameters return
`invalid_request`; exhausted degree, work or bytes return `resource_limit`;
unresolved time, coefficient or requested-accuracy precision returns
`nonconvergence`. There is no automatic degree relaxation, precision
escalation or fallback method.

## Coefficient conventions

For a Hermitian encoded contraction `A=H/alpha`, with `alpha>0`, the signed
effective time is `tau=alpha*t`. The target is `exp(-i*tau*A)=exp(-i*t*H)`.
Approximation normalization is a separate quantity. For `u=abs(tau)`,
ascending Chebyshev coefficients are

\f[
C_0=J_0(u),\qquad C_{2k}=2(-1)^kJ_{2k}(u),\qquad C_{2k+1}=0,
\f]
\f[
S_{2k}=0,\qquad S_{2k+1}=\operatorname{sign}(\tau)2(-1)^kJ_{2k+1}(u).
\f]

The combined target is `C-i*S`. The constant is not doubled. Both signs of
zero take the exact branch `C=1,S=0`. Negative time preserves cosine and
reverses sine. These conventions follow Martyn et al., Sec. VI.A,
Eqs. 76–80 ([primary paper](https://doi.org/10.1103/PRXQuantum.2.040203)).

Fixed-degree construction retains exactly `D+1` entries, including structural
zeros. The recorded actual degree excludes trailing zero padding. A fixed
degree does not promise a requested application accuracy and does not require
a tail theorem to apply.

## Tail selection and numerical scope

The first omitted Bessel order is `d`; the retained polynomial degree is
`D=d-1`. On the conservative factorial domain `u>0`, integer
`d>=max(1,u)`, the factorial selector uses

\f[
B_F(u,d)=4(u/2)^d/d!.
\f]

It follows from the real-argument Bessel majorant and a geometric tail:
`2*(u/2)^d/(d!*(1-u/(2*(d+1)))) <= B_F(u,d)` on that domain.
Low and Chuang discuss the factorial/exponential truncation estimates in
Sec. 6 ([primary paper](https://arxiv.org/abs/1610.06546)).

For `u>0` and integer `d>u`, Pocrnic and Motlagh, Lemma 3, give

\f[
B_K(u,d)=\frac{2\exp[-d\operatorname{acosh}(d/u)+\sqrt{d^2-u^2}]}
{1-\exp[-\operatorname{acosh}(d/u)]}
\f]

([primary preprint](https://arxiv.org/abs/2608.02734)). Both estimates are
evaluated in the log domain. Near `d=u`, the positive series `atanh(v)-v`,
where `v=sqrt((d-u)/d)*sqrt(1+u/d)`, is summed with 32 bounded terms for
`v<1/4`; the omitted exact series remainder is less than `2^-139` there.
Away from that boundary, `log(d)-log(u)+log1p(v)` avoids overflowing `d/u`,
and the denominator is evaluated as `log(2*v)-log1p(v+u/d)`.

Tolerance mode searches consecutive integer orders from `floor(u)+1` and
accepts the first log estimate meeting the declared unscaled tail tolerance.
It is a numerical evaluation of an exact-arithmetic truncation theorem;
`construction_numerical_tail_log_estimate` is **not** a uniform error bound for
the rounded stored polynomial, and it never populates
`fitting_uniform_upper_bound`. Numerical tolerances below a conservative
`64*epsilon_Real*(D+1)` resolution floor are unresolved rather than silently
relaxed. Effective times above `2^20` return an unresolved precision outcome.

Integer-order Boost.Math Bessel calls evaluate in the requested native `Real`
with internal promotion disabled and a fixed iteration policy. For nonzero
effective time, nonfinite, zero-underflow, and subnormal computed coefficients
cause a typed failure instead of being silently accepted. Construction enters
nearest rounding and restores the caller's rounding mode on return. Reported
logical work reserves bounded library iterations and tail operations; it is
not a measured FLOP count.

The exact tail theorem does not certify coefficient rounding, time rounding,
or the actual prepared circle target. Scaling uses the recorded
`s=(1-strict_slack)/normalization`, and an unscaled-target comparison must
also account for `abs(1-s)`. Actual phase admission and synthesis still run
through their normal public entry points.

## Composing the evolution operator

An application coherently combines the separately synthesized standard cosine
and sine transforms, with a selector phase of `-i` on the sine branch.
Projection occurs after composition. Its logical block is
`(p_cos-i*p_sin)/2`; with common scale `s`, the ideal amplitude is `s/2`, and
the ideal logical success mass is `s*s/4`. For a Hermitian encoding with a
shared subspace, the even cosine singular transform acts as cosine on signed
eigenvalues, while the odd sine transform includes their sign; this follows
from the parity-dependent [standard QSVT action](../theory/qsvt.md).
