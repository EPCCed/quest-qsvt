# Analytic sign, window and isolated filters

`qsp_approximation_filters.hpp`, part of the installed `quest_qsvt::qsp_utils`
target, provides five filter constructions. Each produces Chebyshev
coefficients in `float`, `double` or `long double`, works with the sequenced
and HPX executors, and uses the
[approximation and synthesis interfaces](qsp_synthesis.md). None replaces the
default constructor or is used in an automatic retry.

| Strategy | Target type | Degree | Construction |
|---|---|---|---|
| `ErfSign<Real>` | `SignTarget<Real>` | Odd, at least 1 | Integrated finite Gaussian–Bessel series. |
| `ErfWindow<Real>` | `WindowTarget<Real>` | Even, at least 2 | Half the difference of two shifted odd erf polynomials. |
| `GaussianSign<Real>` | `SignTarget<Real>` | Odd, at least 1 | Gaussian-damped odd Chebyshev series. |
| `GaussianWindow<Real>` | `WindowTarget<Real>` | Even, at least 2 | Central-pass complement of the even Gaussian-damped series. |
| `LinTongIsolated<Real>` | `IsolatedTarget<Real>` | Even, at least 2 | Normalized Chebyshev recurrence for an isolated peak. |

Each strategy accepts only its own target type, so that it cannot silently
ignore an unrelated function. A sign target is minus one below `center` and
plus one at or above it; a window is one within `half_width` of `center` and
zero outside; an isolated target is one exactly at `center` and zero elsewhere.
Widths and centres are in physical coordinates, whereas parity refers to the
standard Chebyshev coordinate of the request. The target, the strategy, the
request and any retry tuple must all use the same `Real` type.

## Fitting sets and scaling

The request must declare the following ordered fitting intervals, all within
its physical domain:

- for a sign, two intervals outside the open transition band
  `center ± transition_width/2`;
- for a window, a left stopband, a central passband and a right stopband,
  excluding the two bands of total width `transition_width` around
  `center ± half_width`;
- for an isolated filter, a left stopband ending at or before `center-gap`, the
  single point `[center, center]`, and a right stopband starting at or after
  `center+gap`.

Transition widths and gaps must be positive and finite, and a window must have
a non-empty plateau and stopbands within the enclosing interval of its family.
The endpoints of the fitting intervals are checked in outward-rounded interval
arithmetic, so that rounding cannot admit a point inside an excluded band.
These checks fix the meaning of the fitting set; they do not bound the error.

The radius of the enclosing family interval is the radius of the physical map
plus the distance between the centre of the map and that of the target, and
the normalized coordinate is `z = (physical_x - target.center) / family_radius`.
Construction and affine composition remain in the Chebyshev basis, with the
constant coefficient not halved. The `smoothing` parameter is dimensionless in
this coordinate. Equal smoothing parameters in the erf and Gaussian-damped
methods do not give equal errors: the latter's smooth surrogate uses an arcsine
coordinate and has its own discrepancy from truncating an infinite series.

A target at the centre of the map accepts its natural parity or unrestricted
parity, while a target away from the centre requires unrestricted parity. The
resulting polynomial may mix both parities, in which case classic phase
synthesis rejects it; centre the physical domain on the feature when classic
phases of definite parity are required.

All five strategies require an explicit positive `strict_slack`. The stored
polynomial includes exactly the recorded output scale,
`(1-strict_slack)/normalization`, where the normalization need not be one. This
scaling changes the function represented and its peak amplitude, but does not
establish the contractivity margin that synthesis requires.

## Construction and synthesis

The example is `docs/examples/qsp_analytic_filters.cpp`; link
`quest_qsvt::qsp_solver` for the synthesis step.

```cpp
#include <qsp_approximation_filters.hpp>
#include <qsp_approximation_synthesis.hpp>

int main() {
	namespace app = qsp_tools::approximation;
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 7,
			 .physical_domain = {2.0, 6.0},
			 .fitting_set = {{2.0, 3.5}, {4.5, 6.0}},
			 .normalization = 4.0,
			 .strict_slack = 0.0625,
			 .parity = app::ParityRequirement::odd});
	if (!request)
		return 1;
	auto executor = qsp_tools::execution::SequencedExecutor{};
	auto source = app::approximate(
			executor, app::GaussianSign<double>{.smoothing = 2.0},
			app::SignTarget<double>{.center = 4.0, .transition_width = 1.0},
			*request);
	if (!source)
		return 2;
	// The source approximates (15/64)*sign(x-4) on the two physical intervals.
	// Its numerical construction supplies no uniform fitting-error proof.
	auto result = qsp_tools::solvers::run_approximation_qsp(executor, *source);
	return result.synthesis ? 0 : 3;
}
```

The result records its physical map, fitting set, normalization and slack,
required margin, method name and native precision; the caller keeps the target
and the strategy parameters. These constructors make no claim, sampled,
uniform or minimax, about the error. `approximate_tolerance()` can assess them
with an explicitly selected `equispaced_samples` criterion, whose observation
remains a maximum over finitely many samples; a `uniform_bound` criterion can
never accept a candidate without a proof.

For a bounded degree search, use `degree_step = 2`. A tuple of, for example,
two `GaussianSign<Real>` strategies with different smoothing parameters shares
the ordinary search budget and candidate retention, and completed candidates
can be kept after a later rejection. Synthesis of a retained candidate still
admits the polynomial actually stored. `run_function_qsp()` also accepts these
strategies and their targets, and `retain_approximation_on_failure` determines
whether the completed approximation is kept when synthesis fails.

## Numerical limits and sources

`AnalyticFilterLimits` bounds the degree, the logical work and the modelled
workspace of the construction. The implementation has a fixed ceiling of
degree 512, which the caller may lower. The workspace model covers the live
Chebyshev arrays, their vector descriptors, the mapped parameters and the
numerical report; the storage of the result and of search retention are
counted separately. Work is a conservative count that includes the bounded
number of Bessel iterations, not a measurement of run time, and none of these
quantities measures process memory. A failure caused by a limit records the
unit, the requested amount and the available amount in `Failure::exhausted`.

The smoothing of the Gaussian-damped methods must lie in `(0,64]`. The
integrated-Gaussian construction requires an effective smoothing of at most 32,
which for a window is `smoothing*(1+normalized_half_width)`. Its Bessel argument
is further limited by the exponent range of the scalar type, so `float` admits
a smaller range. Maps that cannot be represented and unsupported ranges are
reported as failures, and the precision is never raised silently.
Construction rounds to nearest on the executing thread and restores the
previous mode.

The integrated-Gaussian formula follows Low and Chuang, Appendix A, Eq. (70) and
Corollaries 4–7 ([primary paper](https://arxiv.org/abs/1707.05391)). The
Gaussian-damped formulas follow Rule, Eqs. (22)–(23), with the central-pass
complement of Eq. (52) ([primary paper](https://arxiv.org/html/2607.12190v1)).
The bounds proved in these papers do not cover the stored floating-point
coefficients.

Lin and Tong, Lemma 2 and Appendix E
([primary paper](https://doi.org/10.22331/q-2020-11-11-361)), define an ideal
polynomial taking exactly the value one at the isolated centre. Their minimax
statement concerns the whole symmetric stopband under that constraint, which
differs from minimizing a soft error over the peak and the stopbands. The
implementation forms normalized ratios of denominators to avoid overflow.
Because of rounding, the affine substitution, normalization and slack, the
returned polynomial carries neither an exact unit peak nor a minimax
certificate.

The implementation is in `src/qsp_tools/utils/include/qsp_approximation_filters.hpp`.
Independent reference coefficients and fitting checks are in
`test/qsp_tools/remez/analytic_filter_tests.cpp`, and synthesis admission,
explicit retries and both executors are tested in
`test/qsp_tools/solvers/analytic_filter_composition_tests.cpp`.
