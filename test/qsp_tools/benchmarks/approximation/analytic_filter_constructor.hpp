#pragma once

#include <algorithm>
#include <boost/math/policies/policy.hpp>
#include <boost/math/special_functions/bessel.hpp>
#include <cmath>
#include <numbers>
#include <qsp_approximation.hpp>
#include <ranges>
#include <vector>

namespace test::approximation_bench::filters {
namespace app = qsp_tools::approximation;

// This prototype bounds beta=k^2/2 by 512: both factors are finite binary64
// numbers, and the exponentially scaled Bessel value is formed immediately.
using BesselPolicy = boost::math::policies::policy<
		boost::math::policies::promote_float<false>,
		boost::math::policies::promote_double<false>,
		boost::math::policies::max_series_iterations<100000>,
		boost::math::policies::evaluation_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::overflow_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::domain_error<boost::math::policies::throw_on_error>,
		boost::math::policies::underflow_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::denorm_error<boost::math::policies::throw_on_error>>;

inline auto affine(std::vector<double> const& input,
                   double slope,
                   double offset) -> std::vector<double> {
	auto previous = std::vector<double>(input.size(), 0);
	auto current = previous, next = previous, output = previous;
	previous[0] = 1;
	output[0] = input[0];
	if (input.size() == 1)
		return output;
	current[0] = offset;
	current[1] = slope;
	for (std::size_t j = 1; j < input.size(); ++j) {
		for (std::size_t k = 0; k <= j; ++k)
			output[k] += input[j] * current[k];
		if (j + 1 == input.size())
			break;
		std::ranges::fill(next, 0);
		for (std::size_t k = 0; k <= j; ++k) {
			next[k] += 2 * offset * current[k] - previous[k];
			// 2 y T_k(y) = T_(k+1)(y) + T_|k-1|(y), including k=0.
			next[k + 1] += slope * current[k];
			next[k == 0 ? 1 : k - 1] += slope * current[k];
		}
		previous.swap(current);
		current.swap(next);
	}
	return output;
}

inline auto erf_coefficients(int degree, double smoothing)
		-> std::vector<double> {
	auto result = std::vector<double>(static_cast<std::size_t>(degree) + 1, 0);
	auto const beta = 0.5 * smoothing * smoothing;
	auto const damping = std::exp(-beta);
	auto const prefactor = 2 * smoothing / std::sqrt(std::numbers::pi);
	auto scaled_bessel = [&](int order) {
		return damping * boost::math::cyl_bessel_i(order, beta, BesselPolicy{});
	};
	result[1] = prefactor * scaled_bessel(0);
	for (int j = 1; j <= (degree - 1) / 2; ++j) {
		auto const weight =
				prefactor * (j % 2 == 0 ? 1.0 : -1.0) * scaled_bessel(j);
		result[static_cast<std::size_t>(2 * j + 1)] += weight / (2 * j + 1);
		result[static_cast<std::size_t>(2 * j - 1)] -= weight / (2 * j - 1);
	}
	return result;
}

template <bool Window>
struct ErfFilter final {
	static constexpr std::string_view name = Window ? "erf_window" : "erf_sign";
	double smoothing{}, half_width{};
	double slope{1}, offset{};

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
								 auto raw = erf_coefficients(
										 request.degree() + (Window ? 1 : 0),
										 smoothing * (Window ? 1 + half_width : 1));
								 if constexpr (Window) {
									 raw = affine(raw, 1 / (1 + half_width),
									              half_width / (1 + half_width));
									 // E is odd. [E((y+a)/(1+a))-E((y-a)/(1+a))]/2 is
									 // exactly the even part of the first term, not an optimizer
									 // projection.
									 raw.resize(static_cast<std::size_t>(request.degree()) + 1);
									 for (std::size_t j = 1; j < raw.size(); j += 2)
										 raw[j] = 0;
								 }
								 if (slope != 1 || offset != 0)
									 raw = affine(raw, slope, offset);
								 auto coefficients =
										 Eigen::VectorXd(static_cast<Eigen::Index>(raw.size()));
								 std::ranges::transform(raw, coefficients.data(),
								                        [scale = request.output_scale()](
																						double x) { return scale * x; });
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

template <bool Window>
struct RuleGaussian final {
	static constexpr std::string_view name =
			Window ? "rule_gaussian_window" : "rule_gaussian_sign";
	double smoothing{}, half_width{};
	double slope{1}, offset{};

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
								 auto coefficients =
										 Eigen::VectorXd::Zero(request.degree() + 1).eval();
								 if constexpr (Window)
									 coefficients[0] = request.output_scale() * 2 *
									                   std::asin(half_width) / std::numbers::pi;
								 // Rule Eq. (22) at a=0, or the central-pass complement of
								 // Eq. (23). Parity zeros are structural; c0 has full weight.
								 for (int j = Window ? 2 : 1; j <= request.degree(); j += 2) {
									 auto const frequency = static_cast<double>(j) / smoothing;
									 auto const sign = Window
									                       ? -std::sin(j * std::acos(half_width))
									                       : (j % 4 == 1 ? 1.0 : -1.0);
									 coefficients[j] =
											 request.output_scale() * 4 / std::numbers::pi * sign *
											 std::exp(-0.25 * frequency * frequency) / j;
								 }
								 if (slope != 1 || offset != 0) {
									 auto const shifted =
											 affine(std::vector<double>(
																	coefficients.data(),
																	coefficients.data() + coefficients.size()),
											        slope, offset);
									 std::ranges::copy(shifted, coefficients.data());
								 }
								 if (auto restored = rounding->restore(); !restored)
									 return std::unexpected(app::Failure{
											 .code = app::FailureCode::construction_failure,
											 .remez_cause = restored.error()});
								 return std::expected<app::NumericalConstruction<double>,
								                      app::Failure>{
										 app::NumericalConstruction<double>{
												 .coefficients = std::move(coefficients)}};
							 })
		    .get();
	}
};
using RuleGaussianSign = RuleGaussian<false>;
using RuleGaussianWindow = RuleGaussian<true>;

// Build-tree comparison prototype. The hard peak belongs to the exact raw
// polynomial, not its stored coefficients or the strictly scaled result.
struct LinTongIsolated final {
	static constexpr std::string_view name = "lin_tong_isolated";
	double gap{};
	double slope{1}, offset{};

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
								 auto const count =
										 static_cast<std::size_t>(request.degree()) + 1;
								 auto previous = std::vector<double>(count, 0.0);
								 auto current = previous;
								 auto next = previous;
								 previous[0] = 1;
								 auto const square = gap * gap;
								 current[0] = square / (1 + square);
								 current[2] = -1 / (1 + square);
								 // D_l = cosh(2 l atanh(gap)); q avoids overflowing D_l.
								 auto const q = (1 - gap) / (1 + gap);
								 auto const q2 = q * q;
								 auto power = q2;
								 auto old_ratio = 2 * q / (1 + q2);
								 for (int ell = 2; ell <= request.degree() / 2; ++ell) {
									 auto const new_power = power * q2;
									 auto const ratio = q * (1 + power) / (1 + new_power);
									 // 2 D_(l-1) / ((1-gap^2) D_l), with cancellation removed.
									 auto const factor = 2 / ((1 + gap) * (1 + gap)) *
									                     (1 + power) / (1 + new_power);
									 std::ranges::fill(next, 0.0);
									 for (std::size_t j = 0;
									      j <= static_cast<std::size_t>(2 * (ell - 1)); j += 2) {
										 next[j] += factor * square * current[j] -
										            ratio * old_ratio * previous[j];
										 // T_2 T_j = (T_(j+2) + T_|j-2|)/2, including j=0.
										 next[j + 2] -= 0.5 * factor * current[j];
										 next[j > 2 ? j - 2 : 2 - j] -= 0.5 * factor * current[j];
									 }
									 previous.swap(current);
									 current.swap(next);
									 power = new_power;
									 old_ratio = ratio;
								 }
								 if (slope != 1 || offset != 0)
									 current = affine(current, slope, offset);
								 auto coefficients =
										 Eigen::VectorXd(static_cast<Eigen::Index>(count));
								 std::ranges::transform(current, coefficients.data(),
								                        [scale = request.output_scale()](
																						double x) { return scale * x; });
								 if (auto restored = rounding->restore(); !restored)
									 return std::unexpected(app::Failure{
											 .code = app::FailureCode::construction_failure,
											 .remez_cause = restored.error()});
								 return std::expected<app::NumericalConstruction<double>,
								                      app::Failure>{
										 app::NumericalConstruction<double>{
												 .coefficients = std::move(coefficients)}};
							 })
		    .get();
	}
};
}  // namespace test::approximation_bench::filters
