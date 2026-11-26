#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>
#include <qsp_approximation.hpp>
#include <ranges>
#include <vector>

namespace test::approximation_bench::filters {
namespace app = qsp_tools::approximation;

struct RuleGaussianSign final {
	static constexpr std::string_view name = "rule_gaussian_sign";
	double smoothing{};

	template <typename Executor, typename Function>
	auto operator()(Executor const& executor,
	                Function const&,
	                app::FixedDegreeRequest<double> const& request) const
			-> std::expected<app::NumericalConstruction<double>, app::Failure> {
		return hpx::dataflow(
							 executor,
							 [&] {
								 auto coefficients =
										 Eigen::VectorXd::Zero(request.degree() + 1).eval();
								 // Rule Eq. (22), a=0. Alternating signs and parity are
								 // structural.
								 for (int j = 1; j <= request.degree(); j += 2) {
									 auto const frequency = static_cast<double>(j) / smoothing;
									 auto const sign = j % 4 == 1 ? 1.0 : -1.0;
									 coefficients[j] =
											 request.output_scale() * 4 / std::numbers::pi * sign *
											 std::exp(-0.25 * frequency * frequency) / j;
								 }
								 return std::expected<app::NumericalConstruction<double>,
								                      app::Failure>{
										 app::NumericalConstruction<double>{
												 .coefficients = std::move(coefficients)}};
							 })
		    .get();
	}
};

// Build-tree comparison prototype. The hard peak belongs to the exact raw
// polynomial, not its stored coefficients or the strictly scaled result.
struct LinTongIsolated final {
	static constexpr std::string_view name = "lin_tong_isolated";
	double gap{};

	template <typename Executor, typename Function>
	auto operator()(Executor const& executor,
	                Function const&,
	                app::FixedDegreeRequest<double> const& request) const
			-> std::expected<app::NumericalConstruction<double>, app::Failure> {
		return hpx::dataflow(
							 executor,
							 [&] {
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
								 auto coefficients =
										 Eigen::VectorXd(static_cast<Eigen::Index>(count));
								 std::ranges::transform(current, coefficients.data(),
								                        [scale = request.output_scale()](
																						double x) { return scale * x; });
								 return std::expected<app::NumericalConstruction<double>,
								                      app::Failure>{
										 app::NumericalConstruction<double>{
												 .coefficients = std::move(coefficients)}};
							 })
		    .get();
	}
};
}  // namespace test::approximation_bench::filters
