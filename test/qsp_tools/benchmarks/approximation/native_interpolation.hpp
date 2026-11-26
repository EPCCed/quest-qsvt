#pragma once

#include "interpolation_constructor.hpp"
#include "native_construction.hpp"

namespace test::approximation_bench {
template <interpolation::Grid grid, typename Executor, typename Function>
auto interpolation_fixed(Request const& input,
                         Executor const& executor,
                         Function const& function) -> Construction {
	namespace app = qsp_tools::approximation;
	auto output = Construction{};
	output.target_evaluations = output.target_point_evaluations = 0;
	output.target_interval_evaluations = output.target_dual_evaluations = 0;
	auto session = interpolation::Session<double>{};
	auto const method = interpolation::Constructor<grid, double>{
			session, input.constructor_parameters.coefficient_tolerance,
			input.constructor_parameters.resolution_policy == "coefficient_envelope",
			input.mode == "profile"};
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
	options.parity = input.parity == "even" ? app::ParityRequirement::even
	                 : input.parity == "odd"
	                     ? app::ParityRequirement::odd
	                     : app::ParityRequirement::unrestricted;
	auto fixed = make_native_fixed_request(std::move(options));
	auto fail = [&](app::Failure const& failure) {
		output.failure =
				Failure{"approximation", approximation_code(failure.code), 0, {}};
		if (failure.exhausted)
			output.failure->exhausted = Resource{
					failure.exhausted->resource == app::Resource::degree ? "degree"
					: failure.exhausted->resource == app::Resource::logical_work
			        ? "logical_work"
			        : "bytes",
					failure.exhausted->requested, failure.exhausted->available};
	};
	if (!fixed) {
		fail(fixed.error());
		return output;
	}
	if (input.constructor_parameters.degree_mode != "fixed" &&
	    input.constructor_parameters.degree_mode != "tolerance") {
		fail(app::Failure{.code = app::FailureCode::unsupported_request});
		return output;
	}
	auto total_calls = std::size_t{};
	auto target = [&](double point) {
		++total_calls;
		return std::invoke(function, point);
	};
	auto selected = std::optional<app::ChebyshevApproximation<double>>{};
	auto sampled = std::optional<double>{};
	auto const begin = std::chrono::steady_clock::now();
	if (input.constructor_parameters.degree_mode == "tolerance") {
		auto search_options = app::ToleranceOptions<double>{};
		search_options.construction = fixed->options();
		search_options.criterion = {
				.tolerance = input.constructor_parameters.approximation_tolerance,
				.evidence = app::AcceptanceEvidence::equispaced_samples,
				.samples_per_interval =
						input.constructor_parameters.sampling_nodes == 0
				        ? 129U
				        : input.constructor_parameters.sampling_nodes};
		search_options.limits = {
				.max_degree = input.constructor_parameters.max_degree,
				.max_work = input.max_work,
				.max_resident_bytes = input.max_workspace_bytes};
		search_options.degree_step = input.constructor_parameters.degree_step;
		search_options.degree_schedule =
				input.constructor_parameters.degree_schedule == "doubling"
		        ? app::DegreeSchedule::doubling
		        : app::DegreeSchedule::additive;
		auto request = [&]() -> std::expected<app::ToleranceRequest<double>, app::Failure> {
			auto rounding = NativeNearestRounding{};
			auto failure = [] { return std::unexpected(app::Failure{
					.code = app::FailureCode::construction_failure,
					.remez_cause = qsp_tools::remez::RemezFailure::RoundingModeFailure}); };
			if (!rounding.admitted())
				return failure();
			auto result = app::ToleranceRequest<double>::create(std::move(search_options));
			if (!rounding.restore())
				return failure();
			return result;
		}();
		if (!request) {
			fail(request.error());
			return output;
		}
		auto result = app::approximate_tolerance(executor, std::tuple{method},
		                                         target, *request);
		output.charged_work = result.charged_work;
		output.peak_workspace_bytes = result.planned_peak_bytes;
		if (result.failure)
			fail(*result.failure);
		if (result.result) {
			selected = std::get<app::ChebyshevApproximation<double>>(
					std::move(*result.result));
			if (result.accepted_error)
				sampled =
						std::get<app::SampledMaximum<double>>(*result.accepted_error).value;
		}
	} else {
		auto plan = method.resource_plan(*fixed, fixed->degree());
		if (!plan) {
			fail(plan.error());
			return output;
		}
		auto stored = app::result_storage_bytes(*fixed, method.name);
		if (!stored) {
			fail(stored.error());
			return output;
		}
		using Size = qsp_tools::remez::detail::ResourceSize;
		auto const work = Size{plan->work_units} +
		                  Size{2} * (static_cast<std::size_t>(input.degree) + 1U);
		auto const bytes = Size{plan->peak_bytes} + *stored;
		if (!work.value || !bytes.value) {
			fail(app::Failure{.code = app::FailureCode::resource_overflow});
			return output;
		}
		if (*work.value > input.max_work ||
		    *bytes.value > input.max_workspace_bytes) {
			auto const is_work = *work.value > input.max_work;
			fail(app::Failure{
					.code = app::FailureCode::resource_limit,
					.exhausted = app::ResourceExhaustion{
							is_work ? app::Resource::logical_work
							        : app::Resource::modeled_bytes,
							is_work ? *work.value : *bytes.value,
							is_work ? input.max_work : input.max_workspace_bytes}});
			return output;
		}
		output.charged_work = *work.value;
		output.peak_workspace_bytes = *bytes.value;
		auto result = app::approximate(executor, method, target, *fixed);
		if (!result)
			fail(result.error());
		else
			selected = std::move(*result);
	}
	output.elapsed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
													std::chrono::steady_clock::now() - begin)
	                        .count();
	output.target_evaluations = output.target_point_evaluations = total_calls;
	if (selected) {
		output.coefficients.assign(selected->coefficients().begin(),
		                           selected->coefficients().end());
		output.output_owned_bytes = selected->modeled_storage_bytes();
	}
	auto const& stats = session.statistics;
	output.interpolation = InterpolationEvidence{
			.sample_count = static_cast<std::size_t>(session.samples.size()),
			.target_calls = stats.target_calls,
			.reused_samples = stats.reused_samples,
			.retained_sample_bytes =
					static_cast<std::size_t>(session.samples.size()) * sizeof(double),
			.peak_sample_bytes = stats.peak_sample_bytes,
			.effective_degree = stats.effective_degree,
			.resolution_cutoff = stats.resolution_cutoff,
			.coefficient_tail_estimate = scalar_text(stats.coefficient_tail_estimate),
			.coefficient_resolution = stats.coefficient_resolution,
			.target_evaluation_ns = method.profile
			                            ? std::optional{stats.target_evaluation_ns}
			                            : std::nullopt,
			.transform_ns =
					method.profile ? std::optional{stats.transform_ns} : std::nullopt,
			.sampled_error_estimate =
					sampled ? std::optional{scalar_text(*sampled)} : std::nullopt,
			.validation_calls = total_calls - stats.target_calls};
	return output;
}

template <interpolation::Grid grid, typename Executor>
auto interpolation_target(Request const& input, Executor const& executor)
		-> Construction {
	if (input.target == "cosine")
		return interpolation_fixed<grid>(input, executor,
		                                 [](double x) { return std::cos(x); });
	if (input.target == "sine")
		return interpolation_fixed<grid>(input, executor,
		                                 [](double x) { return std::sin(x); });
	if (input.target == "inverse")
		return interpolation_fixed<grid>(input, executor,
		                                 [](double x) { return 1.0 / x; });
	auto const parameters = input.target_parameters;
	if (std::isfinite(parameters.map_center) &&
	    std::isfinite(parameters.map_radius) && parameters.map_radius > 0 &&
	    std::isfinite(parameters.effective_time)) {
		if (input.target == "hamiltonian_cosine")
			return interpolation_fixed<grid>(input, executor, [parameters](double x) {
				return std::cos(parameters.effective_time *
				                ((x - parameters.map_center) / parameters.map_radius));
			});
		if (input.target == "hamiltonian_sine")
			return interpolation_fixed<grid>(input, executor, [parameters](double x) {
				return std::sin(parameters.effective_time *
				                ((x - parameters.map_center) / parameters.map_radius));
			});
		if (input.target == "absolute")
			return interpolation_fixed<grid>(input, executor, [parameters](double x) {
				return std::abs((x - parameters.map_center) / parameters.map_radius);
			});
		if (input.target == "tanh16")
			return interpolation_fixed<grid>(input, executor, [parameters](double x) {
				return std::tanh(16.0 *
				                 ((x - parameters.map_center) / parameters.map_radius));
			});
		if (input.target == "cosine_sum64")
			return interpolation_fixed<grid>(input, executor, [parameters](double x) {
				auto const y = (x - parameters.map_center) / parameters.map_radius;
				return std::ranges::fold_left(
						std::views::iota(1, 65), 0.0, [y](double sum, int k) {
							auto const index = static_cast<double>(k);
							return sum + std::cos(index * y) / (index * index);
						});
			});
	}
	auto output = Construction{};
	output.failure =
			Failure{"approximation", "unsupported_target_adapter", 0, {}};
	output.target_evaluations = output.target_point_evaluations = 0;
	return output;
}

template <typename Executor>
auto interpolation_construction(Request const& input, Executor const& executor)
		-> Construction {
	return input.method == "interpolation_extrema_fft"
						 ? interpolation_target<interpolation::Grid::extrema>(input,
						                                                      executor)
						 : interpolation_target<interpolation::Grid::roots>(input,
						                                                    executor);
}
}  // namespace test::approximation_bench
