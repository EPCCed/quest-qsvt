#pragma once
#include <algorithm>
#include <chrono>
#include <complex>
#include <qsp_solver.hpp>
#include <ranges>
#include <type_traits>
#include "native_dispatch.hpp"
#include "native_observer.hpp"
namespace test::approximation_bench {
namespace synthesis = qsp_tools::solvers;
using Clock = std::chrono::steady_clock;
inline auto nanos(Clock::time_point first, Clock::time_point last)
		-> std::int64_t {
	return std::chrono::duration_cast<std::chrono::nanoseconds>(last - first)
	    .count();
}
inline auto stage_name(synthesis::PipelineStage value) -> std::string {
	using enum synthesis::PipelineStage;
	switch (value) {
		case validation:
			return "validation";
		case approximation:
			return "approximation";
		case materialization:
			return "materialization";
		case preparation:
			return "preparation";
		case normalization:
			return "normalization";
		case norm:
			return "admission";
		case completion:
			return "completion";
		case inverse_nlft:
			return "inverse_nlft";
		case reconstruction:
			return "reconstruction";
		case lowering:
			return "lowering";
		case report:
			return "report";
	}
	return "unknown";
}
inline auto code_name(synthesis::PipelineFailureCode value) -> std::string {
	using enum synthesis::PipelineFailureCode;
	switch (value) {
		case invalid_request:
			return "invalid_request";
		case invalid_configuration:
			return "invalid_configuration";
		case approximation_failure:
			return "approximation_failure";
		case invalid_polynomial:
			return "invalid_polynomial";
		case basis_conversion_failure:
			return "basis_conversion_failure";
		case non_contractive_target:
			return "proven_noncontractive";
		case convergence_failure:
			return "nonconvergence_or_unresolved_admission";
		case numerical_failure:
			return "numerical_failure";
		case resource_limit:
			return "resource_limit";
		case executor_failure:
			return "executor_failure";
		case unknown_failure:
			return "unknown_failure";
	}
	return "unknown_failure";
}
inline auto failure_row(Row& row,
                        synthesis::PipelineFailure<double> const& failure)
		-> void {
	row.failure = Failure{stage_name(failure.location().stage),
	                      code_name(failure.code()),
	                      failure.location().index,
	                      {}};
	row.status = row.failure->code;
	if (failure.location().stage == synthesis::PipelineStage::norm &&
	    failure.code() == synthesis::PipelineFailureCode::convergence_failure) {
		row.status = "unresolved_admission";
		row.failure->code = row.status;
	}
	std::visit(
			[&](auto const& cause) {
				using Type = std::remove_cvref_t<decltype(cause)>;
				if constexpr (std::same_as<Type,
				                           synthesis::PipelineInfrastructureFailure>) {
					using Kind = synthesis::PipelineInfrastructureFailureKind;
					auto unit = std::string{"unavailable"};
					if (cause.kind == Kind::coefficient_limit)
						unit = "coefficients";
					if (cause.kind == Kind::work_limit)
						unit = "logical_work";
					if (cause.kind == Kind::workspace_limit ||
					    cause.kind == Kind::retention_limit)
						unit = "bytes";
					row.failure->exhausted =
							Resource{unit, cause.requested, cause.available};
				} else if constexpr (std::same_as<Type,
				                                  synthesis::PipelineCompletionFailure<
																							double>>) {
					auto const& facts = cause.facts;
					if (facts.residual_upper_bound)
						row.completion_residual_upper_bound =
								scalar_text(*facts.residual_upper_bound);
					row.completion_iterations = facts.completed_iteration;
					row.completion_final_grid_size = facts.completed_grid_size;
					row.completion_charged_work = facts.charged_logical_work;
					row.completion_peak_workspace_bytes =
							facts.peak_admitted_workspace_bytes;
					row.completion_last_workspace_model_bytes =
							facts.modeled_workspace_bytes;
					if (facts.resource) {
						using Kind = qsp_tools::weiss::CompletionResourceKind;
						auto unit = std::string{"iterations"};
						if (facts.resource->kind == Kind::grid_size)
							unit = "grid_entries";
						if (facts.resource->kind == Kind::logical_work)
							unit = "logical_work";
						if (facts.resource->kind == Kind::workspace_bytes)
							unit = "bytes";
						row.failure->exhausted = Resource{unit, facts.resource->requested,
						                                  facts.resource->available};
					}
				}
			},
			failure.cause());
}
inline auto policy(Request const& request)
		-> synthesis::PipelineOptions<double> {
	auto options = synthesis::PipelineOptions<double>{};
	options.required_contractivity_margin = request.required_contractivity_margin;
	options.completion_tolerance = request.completion_tolerance;
	options.preparation.max_coefficients = request.max_coefficients;
	options.preparation.max_workspace_bytes = request.max_workspace_bytes;
	options.preparation.max_work = request.max_work;
	options.norm = {request.max_grid_size, request.max_workspace_bytes,
	                request.max_work};
	options.completion.max_iterations = request.max_iterations;
	options.completion.max_grid_size = request.max_grid_size;
	options.completion.max_workspace_bytes = request.max_workspace_bytes;
	options.completion.max_work = request.max_work;
	options.nlft.max_resident_bytes = request.max_workspace_bytes;
	options.nlft.max_work = request.max_work;
	options.lowering.max_workspace_bytes = request.max_workspace_bytes;
	options.lowering.max_work = request.max_work;
	options.analysis.phase_certificate = false;
	options.analysis.phase_total_certificate = false;
	options.analysis.reflection_certificate = false;
	options.analysis.fast_diagnostic = false;
	return options;
}
template <synthesis::PipelineRoute Route,
          typename Executor,
          bool Profile = false>
auto numerical(Request const& input, Executor const& executor) -> Row {
	auto row = metadata(input);
	auto profile = std::shared_ptr<ProfileStore>{};
	if constexpr (Profile)
		profile = std::make_shared<ProfileStore>();
	auto const begin = Clock::now();
	auto made = construct(input, executor);
	auto const construction_finished = Clock::now();
	row.construction_duration_samples_ns =
			made.elapsed_ns ? std::optional{std::vector{*made.elapsed_ns}}
			                : std::nullopt;
	row.target_evaluations = made.target_evaluations;
	row.target_point_evaluations = made.target_point_evaluations;
	row.target_interval_evaluations = made.target_interval_evaluations;
	row.target_dual_evaluations = made.target_dual_evaluations;
	row.construction_output_owned_bytes = made.output_owned_bytes;
	row.construction_charged_work = made.charged_work;
	row.construction_peak_workspace_bytes = made.peak_workspace_bytes;
	row.construction_numerical_tail_log_estimate =
			made.numerical_tail_log_estimate;
	row.construction_first_omitted_order = made.first_omitted_order;
	row.construction_interpolation = std::move(made.interpolation);
	row.construction_constrained = std::move(made.constrained);
	row.construction_barycentric = std::move(made.barycentric);
	row.construction_reciprocal = std::move(made.reciprocal);
	row.fitting_uniform_upper_bound = made.fitting_uniform_upper_bound;
	row.minimax_optimality_gap = made.minimax_optimality_gap;
	row.optimizer_termination = made.optimizer_termination;
	if (made.failure) {
		row.failure = std::move(made.failure);
		row.status = row.failure->code;
		row.duration_samples_ns.push_back(nanos(begin, Clock::now()));
		// A constructor may explicitly retain its last completed candidate on
		// failure. Publish that owner after timing, without admitting or solving
		// it.
		if (!made.coefficients.empty()) {
			auto const last_nonzero =
					std::ranges::find_if(made.coefficients | std::views::reverse,
					                     [](double x) { return x != 0; });
			row.actual_degree = last_nonzero == made.coefficients.rend()
			                        ? 0U
			                        : static_cast<std::size_t>(
																		std::distance(made.coefficients.begin(),
																		              last_nonzero.base()) -
																		1);
			std::ranges::transform(made.coefficients,
			                       std::back_inserter(row.stored_coefficients),
			                       scalar_text);
		}
		return row;
	}
	using Complex = std::complex<double>;
	auto values = Eigen::VectorX<Complex>(
			static_cast<Eigen::Index>(made.coefficients.size()));
	std::ranges::transform(made.coefficients, values.data(),
	                       [](double x) { return Complex{x, 0}; });
	auto polynomial =
			qsp_tools::polynomial::Chebyshev<Complex>{std::move(values), 0};
	auto const options = policy(input);
	auto request = [&] {
		if constexpr (Route == synthesis::PipelineRoute::phases)
			return synthesis::make_polynomial_phase_request(std::move(polynomial),
			                                                options);
		else
			return synthesis::make_polynomial_control_request(std::move(polynomial),
			                                                  options);
	}();
	auto const materialized = Clock::now();
	row.materialization_duration_samples_ns.push_back(
			nanos(made.elapsed_ns ? construction_finished : begin, materialized));
	auto const last_nonzero = std::ranges::find_if(
			made.coefficients | std::views::reverse, [](double x) { return x != 0; });
	row.actual_degree =
			last_nonzero == made.coefficients.rend()
	        ? 0U
	        : static_cast<std::size_t>(
								std::distance(made.coefficients.begin(), last_nonzero.base()) -
								1);
	if (!request) {
		failure_row(row, request.error());
		row.duration_samples_ns.push_back(nanos(begin, Clock::now()));
		std::ranges::transform(made.coefficients,
		                       std::back_inserter(row.stored_coefficients),
		                       scalar_text);
		return row;
	}
	auto admitted = synthesis::admit_qsp(executor, std::move(*request));
	auto const admitted_time = Clock::now();
	row.admission_duration_samples_ns.push_back(
			nanos(materialized, admitted_time));
	if (!admitted) {
		failure_row(row, admitted.error());
		row.duration_samples_ns.push_back(nanos(begin, admitted_time));
		std::ranges::transform(made.coefficients,
		                       std::back_inserter(row.stored_coefficients),
		                       scalar_text);
		return row;
	}
	auto reused = [&] {
		if constexpr (Route == synthesis::PipelineRoute::phases)
			return synthesis::make_admitted_phase_request(*admitted, options);
		else
			return synthesis::make_admitted_control_request(*admitted, options);
	}();
	if (!reused) {
		failure_row(row, reused.error());
		row.duration_samples_ns.push_back(nanos(begin, Clock::now()));
		return row;
	}
	auto result = [&] {
		if constexpr (Profile)
			return synthesis::detail::submit_qsp_observed(
								 executor, std::move(*reused),
								 observed_graph::RootDescriptor{.domain =
								                                    0x415050524f585052ULL},
								 input.workers, input.workers, ProfileObserver{profile})
			    .get();
		else
			return synthesis::run_qsp(executor, std::move(*reused));
	}();
	auto const finished = Clock::now();
	if constexpr (Profile)
		export_profile(*profile, row);
	row.synthesis_duration_samples_ns.push_back(nanos(admitted_time, finished));
	row.duration_samples_ns.push_back(nanos(begin, finished));
	// Serialization and all evidence copying occurs after numerical clocks stop.
	std::ranges::transform(made.coefficients,
	                       std::back_inserter(row.stored_coefficients),
	                       scalar_text);
	row.admitted_target_offset = admitted->polynomial().offset();
	row.admitted_target_analytic = row.admitted_target_offset >= 0;
	auto const center = admitted->norm_enclosure().center();
	row.admitted_norm_center =
			ComplexText{scalar_text(center.real()), scalar_text(center.imag())};
	row.admitted_norm_radius = scalar_text(admitted->norm_enclosure().radius());
	row.admission_domain =
			row.admitted_target_analytic && center == Complex{} &&
							admitted->norm_enclosure().radius() == 1.0
	        ? "closed_unit_disc_of_exact_analytic_prepared_target"
	        : "recorded_disc_enclosure";
	for (auto const coefficient : admitted->polynomial().coeffs_dense())
		row.admitted_target.push_back(
				{scalar_text(coefficient.real()), scalar_text(coefficient.imag())});
	row.admitted_gap_lower_bound = scalar_text(admitted->gap_lower_bound());
	row.norm_lower_bound = scalar_text(admitted->norm_enclosure().lower_bound());
	row.norm_upper_bound = scalar_text(admitted->norm_enclosure().upper_bound());
	// The public enclosure reports only its final call, not admission's
	// coefficient pass and all threshold-driven refinements.
	row.final_enclosure_work =
			admitted->norm_enclosure().work().total_work_units();
	if (!result) {
		failure_row(row, result.error());
		return row;
	}
	row.numerical_completed = bool(result->numerical);
	row.analysis_outcomes_present =
			bool(result->analysis.reflection_certificate) ||
			bool(result->analysis.fast_diagnostic);
	if constexpr (Route == synthesis::PipelineRoute::phases)
		row.analysis_outcomes_present = row.analysis_outcomes_present ||
		                                bool(result->analysis.phase_certificate) ||
		                                bool(result->analysis.total_certificate);
	if (result->execution_failure)
		row.execution_failure =
				Failure{stage_name(result->execution_failure->location.stage),
				        code_name(result->execution_failure->code),
				        result->execution_failure->location.index,
				        {}};
	row.status =
			row.execution_failure
	        ? "execution_failure"
	        : (row.numerical_completed ? "completed" : "missing_numerical_owner");
	if (!result->numerical)
		return row;
	auto const& facts = result->numerical->facts;
	row.completion_residual_upper_bound =
			scalar_text(facts.completion_residual_upper_bound);
	row.completion_iterations = facts.completion_iterations;
	row.completion_final_grid_size = facts.completion_final_grid_size;
	row.completion_peak_grid_size = facts.completion_peak_grid_size;
	row.completion_peak_workspace_bytes = facts.completion_peak_workspace_bytes;
	row.completion_charged_work = facts.completion_charged_work;
	row.inverse_logical_work = facts.inverse.logical_work;
	row.inverse_planned_workspace_bytes = facts.inverse.admitted_workspace_bytes;
	row.inverse_known_resident_bytes = facts.inverse.known_resident_bytes;
	if (facts.inverse.final_telemetry)
		row.inverse_measured_leased_bytes =
				facts.inverse.final_telemetry->leased_physical_bytes;
	row.output_owned_bytes = facts.output_owned_bytes;
	if constexpr (Route == synthesis::PipelineRoute::phases) {
		for (auto value : result->numerical->phases.values())
			row.phases.push_back(scalar_text(value));
	} else {
		for (auto const& gate : result->numerical->controls.gates) {
			auto exported = GateText{};
			for (int i = 0; i < 4; ++i)
				exported[static_cast<std::size_t>(i)] = {
						scalar_text(gate(i / 2, i % 2).real()),
						scalar_text(gate(i / 2, i % 2).imag())};
			row.controls.push_back(std::move(exported));
		}
	}
	return row;
}
}  // namespace test::approximation_bench
