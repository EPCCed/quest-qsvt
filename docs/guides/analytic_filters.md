# Analytic sign, window, and isolated filters

Include `qsp_approximation_filters.hpp` through the installed
`quest_qsvt::qsp_utils` target. The five explicit strategies construct native
`float`, `double`, or `long double` Chebyshev coefficients and work with
sequenced and HPX executors. They use the existing
[approximation and synthesis APIs](qsp_synthesis.md#standalone-fixed-degree-approximation);
they do not change the default constructor or retry automatically.

| Strategy | Typed physical target | Degree | Construction |
|---|---|---|---|
| `ErfSign<Real>` | `SignTarget<Real>` | Odd, at least 1 | Integrated finite Gaussian–Bessel series. |
| `ErfWindow<Real>` | `WindowTarget<Real>` | Even, at least 2 | Half difference of two shifted odd erf polynomials. |
| `GaussianSign<Real>` | `SignTarget<Real>` | Odd, at least 1 | Gaussian-damped odd Chebyshev series. |
| `GaussianWindow<Real>` | `WindowTarget<Real>` | Even, at least 2 | Central-pass complement of the even Gaussian-damped series. |
| `LinTongIsolated<Real>` | `IsolatedTarget<Real>` | Even, at least 2 | Normalized Chebyshev recurrence for an isolated peak. |

The named target types prevent an analytic constructor from silently ignoring
an unrelated function. A sign target is minus one below `center` and plus one
at or above it. A window is one within `half_width` of `center` and zero outside.
An isolated target is one exactly at `center` and zero elsewhere. Their widths
and centers use physical coordinates; coefficient parity refers to the
request's standard Chebyshev coordinate. Match the target's `Real` type to
the strategy and request. Filter retry tuples use that same native type.

## Fitting promises and scaling

The request must specify the following ordered fitting intervals, all contained
in its physical domain:

- A sign uses two pieces outside the open transition band
  `center ± transition_width/2`.
- A window uses a left stopband, a central passband, and a right stopband.
  The two bands of full width `transition_width` around
  `center ± half_width` are excluded.
- An isolated filter uses a left stopband ending no later than `center-gap`,
  the singleton interval `[center, center]`, and a right stopband starting
  no earlier than `center+gap`.

Transition and gap widths must be positive and finite. A window must have a
nonempty plateau and exterior stopbands in the enclosing family interval.
Fitting endpoints are checked with outward interval arithmetic; a rounded
boundary cannot admit a point lying inside the excluded band. These checks
establish the meaning of the fitting set, not a fitting-error bound.

The enclosing family radius is the physical map radius plus the distance
between the map center and target center. Its normalized coordinate is
`z = (physical_x - target.center) / family_radius`. Construction and affine
composition stay in the Chebyshev basis, with the full constant coefficient.
The `smoothing` parameter is dimensionless in this family coordinate.
Equal smoothing parameters in the erf and Gaussian-damped strategies do not
imply equal approximation errors: the latter's smooth surrogate uses an
arcsine coordinate and has a separate infinite-series discrepancy.

A centered target accepts its natural parity or unrestricted parity. A target
shifted from the map center requires unrestricted parity. Such a polynomial
can contain both parities and can be rejected by classic phase synthesis.
Center the physical domain on the feature when a definite-parity classic
phase target is required.

All five strategies require explicit positive `strict_slack`. The stored
polynomial includes exactly the request's recorded output scale,
`(1-strict_slack)/normalization`; normalization need not equal one. This scaling
changes the represented function and peak amplitude. It does not establish the
contractivity margin required by synthesis.

## Construct and synthesize

This example is compiled both in the source tree and as an installed consumer.
Link `quest_qsvt::qsp_solver` for the synthesis operation.

<!-- documentation-example: docs/examples/qsp_analytic_filters.cpp -->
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

The immutable result retains its physical mapping, fitting set,
normalization/slack, required margin, method name, and native precision.
The caller retains the selected target and strategy parameters. These numerical
constructors supply no sampled, uniform, or minimax error claim by themselves.
`approximate_tolerance()` can inspect them under an explicitly selected
`equispaced_samples` criterion; its observation remains a finite-sample
maximum. Requiring `uniform_bound` cannot accept an unproved candidate.

For a bounded degree search, select `degree_step = 2`. An explicit tuple such
as two `GaussianSign<Real>` strategies with different smoothing parameters
uses the ordinary shared search budget and requested candidate retention.
Completed candidates can be retained after a later rejection. Synthesis of a
retained candidate still performs ordinary admission of its actual stored
target. `run_function_qsp()` also accepts these strategies and their typed
targets; `retain_approximation_on_failure` controls whether its completed
approximation survives a synthesis failure.

## Numerical bounds and evidence

`AnalyticFilterLimits` bounds producer degree, logical work, and modeled live
workspace. The numerical implementation has a fixed degree ceiling of 512;
the caller may lower it. The workspace model covers the live Chebyshev arrays,
their vector descriptors, mapped parameters, and numerical report. Common
result ownership and search retention are accounted separately. Logical work
is a conservative tariff including the bounded Bessel iteration count, not a
runtime measurement. These quantities
are not process RSS. Resource rejections retain their unit, requested amount,
and available amount in `Failure::exhausted`.

Gaussian-damped smoothing lies in `(0,64]`. Integrated-Gaussian construction
requires effective smoothing at most 32; for a window it is
`smoothing*(1+normalized_half_width)`. Its Bessel argument is also limited by
the native scalar exponent range, so `float` has a smaller admissible range.
Unrepresentable mappings and unsupported ranges are typed failures; no hidden
precision promotion occurs. Construction establishes and restores nearest
rounding on the executing thread.

The integrated-Gaussian formula follows Low and Chuang, Appendix A, Eq. (70)
and Corollaries 4–7 ([primary paper](https://arxiv.org/abs/1707.05391)). The
Gaussian-damped formulas follow Rule, Eqs. (22)–(23), with the central-pass
complement in Eq. (52) ([primary paper](https://arxiv.org/html/2607.12190v1)).
Their source bounds do not certify stored floating-point coefficients.

Lin and Tong, Lemma 2 and Appendix E
([primary paper](https://doi.org/10.22331/q-2020-11-11-361)), define an ideal
raw polynomial with a hard unit value at the isolated center. Its minimax
statement concerns the full symmetric stopband with that hard constraint.
It is different from minimizing a soft error over the peak and stopbands.
The implementation uses normalized denominator ratios to avoid overflow.
Rounding, affine substitution, normalization, and slack mean the returned
polynomial carries neither an exact unit-peak claim nor a minimax certificate.

Implementation evidence is `src/qsp_tools/utils/include/qsp_approximation_filters.hpp`.
Independent coefficient references and fitting/resource/rounding regressions
are in `test/qsp_tools/remez/analytic_filter_tests.cpp`. Synthesis admission,
failure retention, explicit retries, and both executors are covered by
`test/qsp_tools/solvers/analytic_filter_composition_tests.cpp` and the installed
`qsp_graph_consumer` fixture. The ordinary `unit_tests_approximation_filters`
target runs these focused tests. `qsp_analytic_filter_outputs` and
`test/qsp_tools/remez/analytic_filter_outputs.wls` provide a reproducible,
independent high-precision check of representative actual output coefficients;
their finite fitting observations are not uniform bounds.
