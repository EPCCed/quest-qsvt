#pragma once

#include <algorithm>
#include <cmath>
#include <qsp_approximation.hpp>
#include <ranges>
#include <vector>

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
		return hpx::dataflow(executor, [&]()
				-> std::expected<app::NumericalConstruction<double>, app::Failure> {
			auto rounding = qsp_tools::remez::detail::NearestRoundingGuard::create();
			if (!rounding)
				return std::unexpected(app::Failure{
						.code = app::FailureCode::construction_failure,
						.remez_cause = rounding.error()});
			auto const n = (request.degree() + 1) / 2;
			auto const count = static_cast<std::size_t>(request.degree()) + 2;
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
				for (std::size_t k = 0; k <= static_cast<std::size_t>(2*(j-1)); k += 2) {
					next[k] += 2*square/denominator*current[k] - r*r*previous[k];
					next[k+2] -= current[k]/denominator;
					next[k > 2 ? k-2 : 2-k] -= current[k]/denominator;
				}
				previous.swap(current);
				current.swap(next);
			}
			auto coefficients = Eigen::VectorXd::Zero(request.degree()+1).eval();
			auto following = 0.0;
			auto const prefactor = denominator/(2*gap);
			// Divide 1-C(F_n-r^2 F_(n-1)) by y in Chebyshev space.
			// Nonconstant even coefficients determine the odd quotient uniquely;
			// no subtraction of nearly equal values at y=0 is performed.
			for (int k = request.degree()+1; k >= 2; k -= 2) {
				auto const index = static_cast<std::size_t>(k);
				following = -2*prefactor*(current[index]-r*r*previous[index])-following;
				coefficients[k-1] = request.output_scale() * (following/physical_radius);
			}
			if (auto restored = rounding->restore(); !restored)
				return std::unexpected(app::Failure{
						.code = app::FailureCode::construction_failure,
						.remez_cause = restored.error()});
			return app::NumericalConstruction<double>{.coefficients=std::move(coefficients)};
		}).get();
	}
};
}  // namespace test::approximation_bench::reciprocal
