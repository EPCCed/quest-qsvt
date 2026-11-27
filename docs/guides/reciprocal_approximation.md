# Reciprocal approximation

Include `qsp_approximation_reciprocal.hpp` through the installed
`quest_qsvt::qsp_utils` target. In `qsp_tools::approximation`,
`SunderhaufReciprocal<Real>` and `WindowedInverse<Real>` are explicit
fixed-degree strategies for `ReciprocalTarget<Real>{.gap = g}`. They use the
same immutable approximation, tolerance-search, and synthesis boundaries as
the [general approximation interface](qsp_synthesis.md). Defaults remain
unchanged; neither method is selected automatically.

## Physical promise and normalization

The physical domain is [-R,R], with R>0 and a physical gap 0<g<R.
The two ordered fitting intervals must lie in [-R,-g] and [g,R]; contained
subintervals and singletons are allowed. The target is 1/x in the physical
variable x. Nonzero map centers are unsupported even when parity is
unrestricted: shifting the map would change the inverse being approximated.

The stored Chebyshev coefficients use y=x/R and are exactly odd. The requested
degree must be positive and odd, with odd or unrestricted parity. With
normalization M>0 and positive strict slack eta<1, the stored polynomial q
represents s/x, where s=(1-eta)/M. Physical division by R is part of construction
and is independent of this output scaling.

The immutable result retains the request, physical map, fitting set,
normalization/slack, required admission margin, actual polynomial degree,
method name, and native producing/stored precision. Construction reports no
uniform fitting bound, minimax gap, or sampled error. Explicit tolerance search
can add a sampled criterion observation; it cannot turn that observation into
a proof.

## Two constructions

`SunderhaufReciprocal<Real>` implements the odd degree-2n-1 formula of
[Sünderhauf et al., Theorem 1 and Section III](https://arxiv.org/abs/2507.15537).
For a=g/R its exact polynomial has absolute inverse error

\f[
E_{\mathrm{abs}}=\frac{(1-a)^n}{R\,a(1+a)^{n-1}}
\f]

on the full gapped set. This is an absolute-minimax theorem for the exact
formula. It does not certify the rounded stored coefficients, residual error,
central-gap growth, or complex-disc admissibility. The implementation uses a
scaled Chebyshev recurrence and backward coefficient division, avoiding
pointwise subtraction followed by division near zero. Evaluation uses Clenshaw.

`WindowedInverse<Real>{.window_degree = w, .smoothing = k}` uses
the complete finite geometric inverse

\f[
g_b(y)=\frac{1-(1-y^2)^b}{y},\qquad b=(d-w+1)/2,
\f]

of odd degree d-w, multiplied by the high-pass complement of an
integrated-Gaussian window. The nominal window edge is 3a/4. Its finite erf
polynomial has odd degree w+1; affine Chebyshev composition gives an even
degree-w window, followed by a full Chebyshev product of total degree d.
The inverse coefficients use binomial probabilities and complete finite tails,
without factorials or a monomial conversion. See
[Martyn et al., Appendix C](https://doi.org/10.1103/PRXQuantum.2.040203) and
[Low and Chuang, Appendix A, Eq. 70](https://arxiv.org/abs/1707.05391).

The constructor computes an outward-rounded coefficient sum L for the stored
window W. A finite positive L establishes that W/L is bounded on real [-1,1],
including transitions. The compensating factor in the inverse is L, so the
product remains g_b W: no hidden division changes the fitting target.
This internal guard neither bounds product-rounding error nor replaces actual
product admission. Fixed choices of d, w and k do not inherit the paper's
coupled epsilon/degree theorem.

## Construction and synthesis

Link `quest_qsvt::qsp_solver` for the synthesis composition.

<!-- documentation-example: docs/examples/qsp_reciprocals.cpp -->
```cpp
#include <qsp_approximation_reciprocal.hpp>
#include <qsp_approximation_synthesis.hpp>

int main() {
	namespace app = qsp_tools::approximation;
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 7,
			 .physical_domain = {-2.0, 2.0},
			 .fitting_set = {{-2.0, -1.0}, {1.0, 2.0}},
			 .normalization = 8.0,
			 .strict_slack = 0.0625,
			 .required_contractivity_margin = 0.03125,
			 .parity = app::ParityRequirement::odd});
	if (!request)
		return 1;
	auto executor = qsp_tools::execution::SequencedExecutor{};
	auto source =
			app::approximate(executor, app::SunderhaufReciprocal<double>{},
			                 app::ReciprocalTarget<double>{.gap = 1.0}, *request);
	if (!source)
		return 2;
	// The polynomial represents (15/128)/x on the physical fitting intervals.
	// Synthesis still admits its actual stored target, including central growth.
	auto result = qsp_tools::solvers::run_approximation_qsp(executor, *source);
	return result.synthesis ? 0 : 3;
}
```

To select the other method, pass
`WindowedInverse<double>{.window_degree = 4, .smoothing = 2.0}`
at total degree 7. Either strategy accepts sequenced and scheduled HPX
executors. An active HPX runtime is required for a scheduled executor.

Accurate fitting does not establish contractivity. The actual stored target
is admitted by `run_approximation_qsp` or by the explicit
`make_approximation_phase_request` / `admit_qsp` boundary.
An admitted target may be reused at a covered margin through
`make_admitted_phase_request`. Failed synthesis can retain the completed
approximation when `retain_approximation_on_failure` is selected and its
byte cap permits it. These rules also apply to targets with central-gap growth.

`approximate_tolerance` accepts an explicit tuple of strategies and one
shared work/retention budget. Use an additive degree step of two to retain odd
degrees. Changing methods, normalization, precision, or a window parameter
requires an explicit request; no implicit retry is performed.

## Limits and numerical scope

`ReciprocalLimits` supplies degree, logical-work and modeled producer-workspace
caps. A fixed implementation ceiling of degree 511 applies even when the caller
raises its degree cap. Work accounting includes the bounded special-function
iteration tariff for the windowed method; modeled bytes include live vector
owners and payloads, separately from common immutable-result ownership.

The window degree must be even, at least two, and less than the requested odd
total degree. Smoothing must be finite and positive. The effective erf
smoothing k(1+3a/4) is at most 32, with the additional native exponent restriction
that beta=k_eff^2/2 cannot exceed either 512 or
`log(std::numeric_limits<Real>::max()) - 4`. Unsupported precision/range
combinations return a typed failure instead of promoting precision silently.

Construction uses native `Real` and restores the calling thread's rounding
mode. Nonfinite stored coefficients are rejected. Finite coefficients alone
do not promise a requested fitting accuracy, especially for narrow gaps or
rounded high-degree cancellations. No equispaced algebraic-grid/secant
certificate is used.

For the retained polynomial, the three fitting errors are distinct:

\f[
E_{\mathrm{scaled}}=\|q-s/x\|_F,\qquad
E_{\mathrm{abs}}=\|q/s-1/x\|_F=E_{\mathrm{scaled}}/s,\qquad
E_{\mathrm{residual}}=\|1-xq/s\|_F.
\f]

The focused tests in `reciprocal_construction_tests.cpp` and
`reciprocal_composition_tests.cpp` cover exact low-degree examples,
near-origin evaluation, narrow gaps, physical scaling, resource rejection,
admission, retained ownership, and explicit retries. The installed consumer
exercises both strategies and executors.

`qsp_reciprocal_outputs` exports actual immutable coefficients for eight
representative cases under both executors, including two extreme physical
scalings with finite inverse targets and stored coefficients. The adjacent
`test/qsp_tools/remez/reciprocal_outputs.wls` decodes exact binary64 inputs,
compares independent primary formulas at 80 and 120 digits, and keeps scaled,
absolute, residual, and central-gap observations separate. It rejects missing,
duplicate, malformed, or discrepant outputs. These are numerical diagnostics,
not a uniform certificate or a performance comparison.
