#pragma once

#include <algorithm>
#include <cmath>
#include <qsp_approximation.hpp>
#include <ranges>
#include <vector>
#include "analytic_filter_constructor.hpp"

namespace test::approximation_bench::reciprocal {
namespace app = qsp_tools::approximation;

// Build-tree numerical comparison prototype, not a new installed strategy.
struct Explicit final {
	static constexpr std::string_view name = "sunderhauf_reciprocal";
	double gap{}, physical_radius{1};

	template <typename Executor, typename Function>
	auto operator()(Executor const& executor,
	                Function const&,
	                app::FixedDegreeRequest<double> const& request) const
			-> std::expected<app::NumericalConstruction<double>, app::Failure> {
		return hpx::dataflow(
							 executor,
							 [&]() -> std::expected<app::NumericalConstruction<double>,
							                        app::Failure> {
								 auto rounding =
										 qsp_tools::remez::detail::NearestRoundingGuard::create();
								 if (!rounding)
									 return std::unexpected(app::Failure{
											 .code = app::FailureCode::construction_failure,
											 .remez_cause = rounding.error()});
								 auto const n = (request.degree() + 1) / 2;
								 auto const count =
										 static_cast<std::size_t>(request.degree()) + 2;
								 auto previous = std::vector<double>(count, 0.0);
								 auto current = previous, next = previous;
								 previous[0] = 1;
								 auto const square = gap * gap;
								 auto const denominator = (1 + gap) * (1 + gap);
								 auto const r = (1 - gap) / (1 + gap);
								 current[0] = square / denominator;
								 current[2] = -1 / denominator;
								 // F_j=(-r)^j T_j(t), t=(T_2-gap^2)/(1-gap^2).
								 // -2 r t = 2(gap^2-T_2)/(1+gap)^2 avoids exponentially
								 // large T_j(t(0)) and the removable quotient at small y.
								 for (int j = 2; j <= n; ++j) {
									 std::ranges::fill(next, 0.0);
									 for (std::size_t k = 0;
									      k <= static_cast<std::size_t>(2 * (j - 1)); k += 2) {
										 next[k] += 2 * square / denominator * current[k] -
										            r * r * previous[k];
										 next[k + 2] -= current[k] / denominator;
										 next[k > 2 ? k - 2 : 2 - k] -= current[k] / denominator;
									 }
									 previous.swap(current);
									 current.swap(next);
								 }
								 auto coefficients =
										 Eigen::VectorXd::Zero(request.degree() + 1).eval();
								 auto following = 0.0;
								 auto const prefactor = denominator / (2 * gap);
								 // Divide 1-C(F_n-r^2 F_(n-1)) by y in Chebyshev space.
								 // Nonconstant even coefficients determine the odd quotient
								 // uniquely; no subtraction of nearly equal values at y=0 is
								 // performed.
								 for (int k = request.degree() + 1; k >= 2; k -= 2) {
									 auto const index = static_cast<std::size_t>(k);
									 following = -2 * prefactor *
									                 (current[index] - r * r * previous[index]) -
									             following;
									 coefficients[k - 1] =
											 request.output_scale() * (following / physical_radius);
								 }
								 if (auto restored = rounding->restore(); !restored)
									 return std::unexpected(app::Failure{
											 .code = app::FailureCode::construction_failure,
											 .remez_cause = restored.error()});
								 return app::NumericalConstruction<double>{
										 .coefficients = std::move(coefficients)};
							 })
		    .get();
	}
};

struct Windowed final {
	static constexpr std::string_view name = "windowed_inverse";
	double gap{}, physical_radius{1};
	int window_degree{};
	double smoothing{};
	double* stored_window_l1_upper{};

	template <typename Executor, typename Function>
	auto operator()(Executor const& executor,
	                Function const&,
	                app::FixedDegreeRequest<double> const& request) const
			-> std::expected<app::NumericalConstruction<double>, app::Failure> {
		return hpx::dataflow(
							 executor,
							 [&]() -> std::expected<app::NumericalConstruction<double>,
							                        app::Failure> {
								 auto rounding =
										 qsp_tools::remez::detail::NearestRoundingGuard::create();
								 if (!rounding)
									 return std::unexpected(app::Failure{
											 .code = app::FailureCode::construction_failure,
											 .remez_cause = rounding.error()});
								 auto const inverse_degree = request.degree() - window_degree;
								 auto const b = (inverse_degree + 1) / 2;
								 auto probabilities =
										 std::vector<double>(static_cast<std::size_t>(b) + 1, 0);
								 probabilities[0] = 1;
								 // Binomial probabilities are formed without factorials or
								 // enormous integer coefficients. The full finite tail retains
								 // degree 2b-1.
								 for (int j = 1; j <= b; ++j)
									 probabilities[0] *= static_cast<double>(2 * j - 1) / (2 * j);
								 for (int j = 1; j <= b; ++j)
									 probabilities[static_cast<std::size_t>(j)] =
											 probabilities[static_cast<std::size_t>(j - 1)] *
											 static_cast<double>(b - j + 1) / (b + j);
								 auto inverse = std::vector<double>(
										 static_cast<std::size_t>(inverse_degree) + 1, 0);
								 auto tail = 0.0;
								 for (int j = b - 1; j >= 0; --j) {
									 tail += probabilities[static_cast<std::size_t>(j + 1)];
									 inverse[static_cast<std::size_t>(2 * j + 1)] =
											 (j % 2 == 0 ? 4 : -4) * tail;
								 }
								 auto const half_width = 0.75 * gap;
								 auto window = filters::erf_coefficients(
										 window_degree + 1, smoothing * (1 + half_width));
								 window = filters::affine(window, 1 / (1 + half_width),
								                          half_width / (1 + half_width));
								 window.resize(static_cast<std::size_t>(window_degree) + 1);
								 window[0] = 1 - window[0];
								 for (std::size_t j = 1; j < window.size(); ++j)
									 window[j] = j % 2 == 0 ? -window[j] : 0;
								 // RN addition followed by one representable step upward
								 // encloses each exact nonnegative sum. This bound covers the
								 // stored window, including the transition region, without a
								 // sampled-norm shortcut.
								 auto l1 = 0.0;
								 for (auto value : window)
									 l1 = std::nextafter(l1 + std::abs(value),
									                     std::numeric_limits<double>::infinity());
								 if (!std::isfinite(l1) || !(l1 > 0))
									 return std::unexpected(app::Failure{
											 .code = app::FailureCode::construction_failure});
								 *stored_window_l1_upper = l1;
								 auto coefficients =
										 Eigen::VectorXd::Zero(request.degree() + 1).eval();
								 for (std::size_t j = 1; j < inverse.size(); j += 2)
									 for (std::size_t k = 0; k < window.size(); k += 2) {
										 auto const value = 0.5 * inverse[j] * window[k];
										 coefficients[static_cast<Eigen::Index>(j + k)] += value;
										 coefficients[static_cast<Eigen::Index>(
												 j > k ? j - k : k - j)] += value;
									 }
								 for (Eigen::Index j = 1; j < coefficients.size(); j += 2)
									 coefficients[j] = request.output_scale() *
									                   (coefficients[j] / physical_radius);
								 if (auto restored = rounding->restore(); !restored)
									 return std::unexpected(app::Failure{
											 .code = app::FailureCode::construction_failure,
											 .remez_cause = restored.error()});
								 return app::NumericalConstruction<double>{
										 .coefficients = std::move(coefficients)};
							 })
		    .get();
	}
};
}  // namespace test::approximation_bench::reciprocal
