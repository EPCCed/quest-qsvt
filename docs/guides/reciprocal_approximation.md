# Reciprocal approximation

`qsp_approximation_reciprocal.hpp`, part of the installed
`quest_qsvt::qsp_utils` target, provides two fixed-degree strategies in
`qsp_tools::approximation` for the target `ReciprocalTarget<Real>{.gap = g}`:
`SunderhaufReciprocal<Real>` and `WindowedInverse<Real>`. They return the same
immutable approximation, and take part in tolerance search and synthesis in the
same way, as the other methods described in [QSP synthesis](qsp_synthesis.md).
Neither is selected automatically.

## Domain and normalization

The physical domain is [-R,R], with R>0, and the gap is 0<g<R. The two
ordered fitting intervals must lie within [-R,-g] and [g,R]; smaller
intervals and single points are allowed. The target is 1/x in the physical
variable x. A map with a non-zero centre is not supported, even with
unrestricted parity, because shifting the map would change the inverse being
approximated.

The stored Chebyshev coefficients refer to y=x/R and are exactly odd. The
degree must be positive and odd, with odd or unrestricted parity. With
normalization M>0 and strict slack 0<eta<1, the stored polynomial q represents
s/x, where s=(1-eta)/M; the division by R belongs to the construction and is
independent of this scaling.

The result records the request, the physical map, the fitting set, the
normalization and slack, the required admission margin, the degree actually
attained, the method name and the native precisions of construction and
storage. Construction reports no uniform fitting bound, minimax gap or sampled
error. A tolerance search can add a sampled observation, but this does not
become a proof.

## The two constructions

`SunderhaufReciprocal<Real>` implements the odd polynomial of degree 2n-1 of
[Sünderhauf et al., Theorem 1 and Section III](https://arxiv.org/abs/2507.15537).
With a=g/R, the exact polynomial has absolute error

\f[
E_{\mathrm{abs}}=\frac{(1-a)^n}{R\,a(1+a)^{n-1}}
\f]

in the inverse on the whole gapped set. This minimax result concerns the exact
formula; it does not cover the rounded stored coefficients, the residual error,
the growth inside the central gap or admissibility on the complex disc. The
implementation uses a scaled Chebyshev recurrence followed by division of the
coefficients, rather than pointwise subtraction and division near zero, and
evaluates by Clenshaw's method.

`WindowedInverse<Real>{.window_degree = w, .smoothing = k}` multiplies the
truncated geometric series for the inverse,

\f[
g_b(y)=\frac{1-(1-y^2)^b}{y},\qquad b=(d-w+1)/2,
\f]

of odd degree d-w, by the high-pass complement of an integrated Gaussian window
with nominal edge 3a/4. The polynomial approximation of the error function has
odd degree w+1; composing it with an affine Chebyshev map gives an even window
of degree w, and a full Chebyshev product then gives total degree d. The
coefficients of the inverse are computed from binomial probabilities and
complete finite tails, without factorials or conversion to monomials. See
[Martyn et al., Appendix C](https://doi.org/10.1103/PRXQuantum.2.040203) and
[Low and Chuang, Appendix A, Eq. 70](https://arxiv.org/abs/1707.05391).

The constructor computes an outward-rounded sum L of the absolute values of the
window coefficients. A finite positive L shows that W/L is bounded on the real
interval [-1,1], including the transitions. The inverse factor is multiplied by
L in compensation, so the product is still g_b W and no hidden division alters
the target. This check neither bounds the rounding error of the product nor
replaces admission of the product. Fixed choices of d, w and k do not inherit
the coupled bounds on error and degree proved in the paper.

## Construction and synthesis

Link `quest_qsvt::qsp_solver` to compose the construction with synthesis. The
example is `docs/examples/qsp_reciprocals.cpp`.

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

The other method is selected by passing
`WindowedInverse<double>{.window_degree = 4, .smoothing = 2.0}` at total degree
7. Both strategies accept the sequenced and the scheduled HPX executor; the
latter requires an active HPX runtime.

An accurate fit does not establish contractivity. The stored target is
admitted by `run_approximation_qsp`, or explicitly through
`make_approximation_phase_request` or `admit_qsp`, and an admitted target may be
reused for a margin it covers through `make_admitted_phase_request`. When
`retain_approximation_on_failure` is selected and its storage limit allows, a
failed synthesis keeps the completed approximation. These rules apply equally
to targets that grow inside the central gap.

`approximate_tolerance` accepts a tuple of strategies sharing one budget for
work and retention. An additive degree step of two keeps the degrees odd.
Changing the method, normalization, precision or a window parameter requires a
new request; nothing is retried implicitly.

## Limits and numerical scope

`ReciprocalLimits` bounds the degree, the logical work and the modelled
workspace of the construction. A fixed ceiling of degree 511 applies even if
the caller raises the degree limit. For the windowed method the work includes
the bounded iterations of the special functions, and the modelled bytes
include the live vectors and their contents, separately from the storage of the
immutable result.

The window degree must be even, at least two and smaller than the odd total
degree, and the smoothing must be finite and positive. The effective smoothing
of the error function, k(1+3a/4), may not exceed 32, and beta=k_eff^2/2 may not
exceed either 512 or `log(std::numeric_limits<Real>::max()) - 4`. Combinations of
precision and range outside these limits fail with an error rather than
silently raising the precision.

Construction works in the native type `Real` and restores the calling thread's
rounding mode. Non-finite stored coefficients are rejected. Finite
coefficients do not in themselves guarantee the requested accuracy, especially
for narrow gaps or where rounding causes cancellation at high degree. No
certificate on an equispaced algebraic grid or by secants is used.

For the retained polynomial, three fitting errors are distinguished:

\f[
E_{\mathrm{scaled}}=\|q-s/x\|_F,\qquad
E_{\mathrm{abs}}=\|q/s-1/x\|_F=E_{\mathrm{scaled}}/s,\qquad
E_{\mathrm{residual}}=\|1-xq/s\|_F.
\f]

The tests in `test/qsp_tools/remez/reciprocal_construction_tests.cpp` and
`test/qsp_tools/solvers/reciprocal_composition_tests.cpp` cover exact
low-degree examples, evaluation near the origin, narrow gaps, physical scaling,
resource limits, admission and explicit retries on both executors.
