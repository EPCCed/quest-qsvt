#pragma once

#include <qsp_approximation_search.hpp>

#include <array>
#include <concepts>
#include <expected>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace strategy_test {
namespace approximation = qsp_tools::approximation;

// A concrete point constructor: sample the mapped center and add a declared
// offset. The offset gives independent, exact dyadic fitting-error fixtures.
template <qsp_tools::critical_point::interval_real Real, std::size_t Index>
struct Constant final {
	using real_type = Real;
	static constexpr std::string_view name =
			std::array<std::string_view, 3>{"constant_first", "constant_second",
			                                "constant_third"}[Index];
	std::array<std::size_t, 3>* calls;
	Real offset{};
	bool supported{true};
	std::optional<approximation::Failure> plan_failure;
	std::optional<approximation::Failure> producer_failure;
	bool invalid_output{};

	auto supports(approximation::FixedDegreeRequest<Real> const& request) const
			-> bool {
		return supported && request.degree() == 0;
	}
	auto resource_plan(approximation::FixedDegreeRequest<Real> const&, int) const
			-> std::expected<approximation::ConstructionResources,
			                 approximation::Failure> {
		if (plan_failure) {
			return std::unexpected(*plan_failure);
		}
		return approximation::ConstructionResources{
				7, sizeof(approximation::NumericalConstruction<Real>) + sizeof(Real)};
	}
	template <typename Executor, typename Function>
	auto construct_candidate(
			Executor const&, Function const& target,
			approximation::FixedDegreeRequest<Real> const& request) const
			-> std::expected<approximation::NumericalConstruction<Real>,
			                 approximation::Failure> {
		++(*calls)[Index];
		if (producer_failure) {
			return std::unexpected(*producer_failure);
		}
		auto const value = invalid_output
		                       ? std::numeric_limits<Real>::quiet_NaN()
		                       : target(request.domain_map().center()) + offset;
		return approximation::NumericalConstruction<Real>{
				.coefficients = Eigen::VectorX<Real>::Constant(1, value)};
	}
	template <typename Executor, typename Function>
	auto operator()(Executor const& executor, Function const& target,
	                approximation::FixedDegreeRequest<Real> const& request) const {
		return construct_candidate(executor, target, request);
	}
};

struct Quarter final {
	std::array<std::size_t, 3>* calls{};
	bool fail_double_observation{};
	template <std::floating_point Real>
	auto operator()(Real point) const -> Real {
		if (calls) {
			constexpr auto index = std::same_as<Real, float> ? 0U
			                       : std::same_as<Real, double> ? 1U : 2U;
			++(*calls)[index];
		}
		if constexpr (std::same_as<Real, double>) {
			if (fail_double_observation && point < Real{}) {
				throw std::runtime_error{"declared observation failure"};
			}
		}
		return Real{0.25};
	}
};

template <qsp_tools::critical_point::interval_real Real>
auto options() -> approximation::ToleranceOptions<Real> {
	return {.construction = {.degree = 0,
	                         .required_contractivity_margin = Real{0.0625}},
	        .criterion = {.tolerance = Real{},
	                      .evidence =
	                          approximation::AcceptanceEvidence::equispaced_samples,
	                      .samples_per_interval = 2},
	        .limits = {.max_degree = 0},
	        .retention = approximation::CandidateRetention::last_and_best};
}
}  // namespace strategy_test
