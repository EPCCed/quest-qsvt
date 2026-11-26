#pragma once
#include <atomic>
#include <chrono>
#include <cmath>
#include <qsp_approximation.hpp>
#include "native_dispatch.hpp"
#include "native_normalization.hpp"
namespace test::approximation_bench {
inline auto make_native_fixed_request(qsp_tools::approximation::FixedDegreeOptions<double> options)
		-> std::expected<qsp_tools::approximation::FixedDegreeRequest<double>, qsp_tools::approximation::Failure> {
	namespace app = qsp_tools::approximation;
	auto rounding = NativeNearestRounding{};
	auto fail = [] { return std::unexpected(app::Failure{
			.code = app::FailureCode::construction_failure,
			.remez_cause = qsp_tools::remez::RemezFailure::RoundingModeFailure}); };
	if (!rounding.admitted())
		return fail();
	auto result = app::FixedDegreeRequest<double>::create(std::move(options));
	if (!rounding.restore())
		return fail();
	return result;
}
struct TargetCounts final {
	std::atomic_size_t point{}, interval{}, dual{};
};
struct TrigonometricTarget final {
	bool cosine{};
	TargetCounts* evaluations{};
	double effective_time{1};
	template <typename Scalar>
	auto operator()(Scalar const& value) const -> Scalar {
		if constexpr (std::same_as<Scalar, double>)
			evaluations->point.fetch_add(1, std::memory_order_relaxed);
		else if constexpr (std::same_as<
													 Scalar,
													 qsp_tools::critical_point::interval_t<double>>)
			evaluations->interval.fetch_add(1, std::memory_order_relaxed);
		else
			evaluations->dual.fetch_add(1, std::memory_order_relaxed);
		using std::cos;
		using std::sin;
		if (effective_time == 1)
			return cosine ? Scalar{cos(value)} : Scalar{sin(value)};
		auto const angle = Scalar{effective_time} * value;
		return cosine ? Scalar{cos(angle)} : Scalar{sin(angle)};
	}
};
inline auto approximation_code(qsp_tools::approximation::FailureCode code)
		-> std::string {
	using enum qsp_tools::approximation::FailureCode;
	switch (code) {
		case invalid_request:
			return "invalid_request";
		case unsupported_request:
			return "unsupported_request";
		case resource_limit:
			return "resource_limit";
		case resource_overflow:
			return "resource_overflow";
		case allocation_failure:
			return "allocation_failure";
		case construction_failure:
			return "construction_failure";
		case nonconvergence:
			return "nonconvergence";
		case invalid_output:
			return "invalid_output";
	}
	return "unknown_failure";
}
inline auto termination(qsp_tools::remez::RemezTermination value)
		-> std::string {
	using enum qsp_tools::remez::RemezTermination;
	switch (value) {
		case Certified:
			return "certified";
		case IterationLimit:
			return "iteration_limit";
		case StationaryIsolationIncomplete:
			return "stationary_isolation_incomplete";
		case InsufficientAlternation:
			return "insufficient_alternation";
	}
	return "unknown";
}
inline auto remez_code(qsp_tools::remez::RemezFailure value) -> std::string {
	using enum qsp_tools::remez::RemezFailure;
	switch (value) {
		case InvalidDegree:
			return "invalid_degree";
		case InvalidDomain:
			return "invalid_domain";
		case InvalidConfiguration:
			return "invalid_configuration";
		case InvalidReferenceSet:
			return "invalid_reference_set";
		case TargetEvaluationFailure:
			return "target_evaluation_failure";
		case NonFiniteTargetValue:
			return "nonfinite_target_value";
		case InvalidIntervalEnclosure:
			return "invalid_interval_enclosure";
		case DirectedRoundingFailure:
			return "directed_rounding_failure";
		case RoundingModeFailure:
			return "rounding_mode_failure";
		case RootIsolationFailure:
			return "root_isolation_failure";
		case RootCallbackFailure:
			return "root_callback_failure";
		case RootInvalidConfiguration:
			return "root_invalid_configuration";
		case RootArithmeticFailure:
			return "root_arithmetic_failure";
		case RankDeficientSystem:
			return "rank_deficient_system";
		case SolveResidualTooLarge:
			return "solve_residual_too_large";
		case NonFiniteIterate:
			return "nonfinite_iterate";
		case ExchangeFailure:
			return "exchange_failure";
		case ArithmeticInvariantFailure:
			return "arithmetic_invariant_failure";
		case ResourceLimit:
			return "resource_limit";
		case ResourceOverflow:
			return "resource_overflow";
		case AllocationFailure:
			return "allocation_failure";
	}
	return "unknown_failure";
}
template <typename Executor>
auto construction(Request const& input, Executor const& executor)
		-> Construction {
	if (input.method == "frozen_chebyshev_fixture")
		return fixture(input);
	if (input.method != "certified_remez") {
		auto output = Construction{};
		output.failure = Failure{"approximation", "unsupported_method", 0, {}};
		output.target_evaluations = 0;
		return output;
	}
	namespace app = qsp_tools::approximation;
	auto output = Construction{};
	auto options = app::FixedDegreeOptions<double>{};
	options.degree = input.degree;
	options.physical_domain = {input.physical_domain[0],
	                           input.physical_domain[1]};
	for (auto const& interval : input.fitting_set)
		options.fitting_set.emplace_back(interval[0], interval[1]);
	options.normalization = input.normalization;
	options.strict_slack = input.strict_slack;
	options.required_contractivity_margin = input.required_contractivity_margin;
	options.max_result_bytes = input.max_workspace_bytes;
	options.parity =
			input.parity == "even"
	        ? app::ParityRequirement::even
	        : (input.parity == "odd" || input.parity == "component_even_odd"
	               ? app::ParityRequirement::odd
	               : app::ParityRequirement::unrestricted);
	auto fixed = make_native_fixed_request(std::move(options));
	if (!fixed || !app::CertifiedRemez<double>::supports(*fixed)) {
		output.failure = Failure{"approximation",
		                         fixed ? "unsupported_request" : "invalid_request",
		                         0,
		                         {}};
		output.target_evaluations = 0;
		return output;
	}
	auto const hamiltonian = input.target == "hamiltonian_cosine" ||
	                         input.target == "hamiltonian_sine";
	if (input.target != "cosine" && input.target != "sine" && !hamiltonian) {
		output.failure =
				Failure{"approximation", "unsupported_target_adapter", 0, {}};
		output.target_evaluations = 0;
		return output;
	}
	if (hamiltonian && (!std::isfinite(input.target_parameters.effective_time) ||
	                    input.target_parameters.map_center != 0 ||
	                    input.target_parameters.map_radius != 1)) {
		output.failure = Failure{"approximation", "unsupported_request", 0, {}};
		return output;
	}
	auto remez_options = qsp_tools::remez::RemezOptions<double>{};
	remez_options.max_iterations = input.max_iterations;
	remez_options.max_workspace_bytes = input.max_workspace_bytes;
	auto config = qsp_tools::remez::RemezConfig<double>::create(remez_options);
	if (!config) {
		output.failure = Failure{"approximation", "invalid_configuration", 0, {}};
		return output;
	}
	auto evaluations = TargetCounts{};
	auto const begin = std::chrono::steady_clock::now();
	auto result = app::approximate(
			executor, app::CertifiedRemez<double>{*config},
			TrigonometricTarget{
					input.target == "cosine" || input.target == "hamiltonian_cosine",
					&evaluations,
					hamiltonian ? input.target_parameters.effective_time : 1},
			*fixed);
	auto const end = std::chrono::steady_clock::now();
	output.elapsed_ns =
			std::chrono::duration_cast<std::chrono::nanoseconds>(end - begin).count();
	output.target_point_evaluations =
			evaluations.point.load(std::memory_order_relaxed);
	output.target_interval_evaluations =
			evaluations.interval.load(std::memory_order_relaxed);
	output.target_dual_evaluations =
			evaluations.dual.load(std::memory_order_relaxed);
	output.target_evaluations = *output.target_point_evaluations +
	                            *output.target_interval_evaluations +
	                            *output.target_dual_evaluations;
	if (!result) {
		output.failure = Failure{
				"approximation", approximation_code(result.error().code), 0, {}};
		if (result.error().termination)
			output.optimizer_termination = termination(*result.error().termination);
		if (result.error().remez_cause)
			output.failure->remez_cause = remez_code(*result.error().remez_cause);
		if (result.error().exhausted) {
			auto const& resource = *result.error().exhausted;
			output.failure->exhausted =
					Resource{resource.resource == app::Resource::degree
			                 ? "degree"
			                 : (resource.resource == app::Resource::logical_work
			                        ? "logical_work"
			                        : "bytes"),
					         resource.requested, resource.available};
		} else if (result.error().requested_bytes &&
		           result.error().available_bytes) {
			output.failure->exhausted =
					Resource{"bytes", *result.error().requested_bytes,
					         *result.error().available_bytes};
		}
		return output;
	}
	output.output_owned_bytes = result->modeled_storage_bytes();
	output.coefficients.assign(result->coefficients().begin(),
	                           result->coefficients().end());
	while (output.coefficients.size() > 1 && output.coefficients.back() == 0)
		output.coefficients.pop_back();
	if (result->error().uniform_upper_bound)
		output.fitting_uniform_upper_bound =
				scalar_text(result->error().uniform_upper_bound->value);
	if (result->error().minimax_gap)
		output.minimax_optimality_gap =
				scalar_text(result->error().minimax_gap->upper_bound);
	if (result->optimizer_termination())
		output.optimizer_termination =
				termination(*result->optimizer_termination());
	return output;
}
}  // namespace test::approximation_bench
