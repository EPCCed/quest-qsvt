#pragma once

#include "late_inverse_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

namespace qsp_pipeline_test {

template <qsp_tools::solvers::PipelineRoute Route, typename Executor>
auto check_root_failure_preserves_measured_telemetry(Executor executor)
		-> void {
	using namespace qsp_tools::solvers;
	namespace graph = qsp_tools::detail::graph_execution;
	using Report = PipelineSynthesisValue<Real, Route>;
	using Failure = detail::PipelineStageFailure<Real>;
	auto options = Options{};
	options.collect_fast_diagnostic = false;
	options.retention = {
			.source = true, .normalized_target = true, .completion = true};
	auto polynomial = Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto context = graph::make_graph_context(
			executor, graph::GraphDescriptor{.graph_id = graph::GraphId{0x1a7eaU}});
	REQUIRE(context);
	auto seal = detail::make_pipeline_root_seal<Real, Report>(
			*context, {.stage = graph::StageId::validation, .index = 0});
	auto root = [&] {
		if constexpr (Route == PipelineRoute::controls) {
			auto request = make_polynomial_control_request(polynomial, options);
			REQUIRE(request);
			return detail::PipelineBuilder<std::remove_cvref_t<decltype(*request)>>::
					submit(*context, std::move(*request), seal.state->evidence);
		} else {
			auto request = make_polynomial_phase_request(polynomial, options);
			REQUIRE(request);
			return detail::PipelineBuilder<std::remove_cvref_t<decltype(*request)>>::
					submit(*context, std::move(*request), seal.state->evidence);
		}
	}();
	auto const location =
			PipelineFailureLocation{.stage = detail::pipeline_stage(root.node.stage),
			                        .index = root.node.index};
	auto original = std::make_shared<std::optional<PipelineNlftEvidence>>();
	root.task = std::move(root.task).then(
			hpx::launch::sync,
			[original](auto completed) -> graph::NodeResult<Report, Failure> {
				auto result = completed.get();
				if (result) {
					*original = result->numerical->facts.inverse;
				}
				throw std::bad_alloc{};
			});
	detail::bind_pipeline_root(std::move(root), seal.state, seal.construction);
	auto result = seal.public_result.get();
	// The injected exception follows a successful producer chain, including
	// actual capture of final workspace telemetry; no evidence is test-seeded.
	REQUIRE(original->has_value());
	REQUIRE((*original)->final_telemetry);
	auto const measured = *(*original)->final_telemetry;
	CHECK(measured.resident_coefficients_bytes == 0U);
	CHECK(measured.leased_physical_bytes == 0U);
	CHECK(measured.active_coefficient_leases == 0U);
	CHECK(measured.active_leases == 0U);
	REQUIRE(result);
	REQUIRE(result->analysis.execution_failure);
	CHECK(result->analysis.execution_failure->location == location);
	CHECK(result->analysis.execution_failure->code ==
	      PipelineFailureCode::resource_limit);
	auto const* cause = std::get_if<PipelineInfrastructureFailure>(
			&result->analysis.execution_failure->cause);
	REQUIRE(cause);
	CHECK(cause->kind == PipelineInfrastructureFailureKind::allocation_failure);
	auto const& evidence = result->retained;
	REQUIRE(evidence);
	REQUIRE(evidence->source);
	REQUIRE(evidence->normalized_target);
	REQUIRE(evidence->completion);
	CHECK(evidence->admitted_gap_lower_bound ==
	      evidence->completion->admission().gap_lower_bound());
	REQUIRE(evidence->nlft);
	CHECK(evidence->nlft->coefficient_count == (*original)->coefficient_count);
	CHECK(evidence->nlft->node_count == (*original)->node_count);
	REQUIRE(evidence->nlft->final_telemetry);
	auto const& retained = *evidence->nlft->final_telemetry;
	CHECK(retained.resident_coefficients_bytes ==
	      measured.resident_coefficients_bytes);
	CHECK(retained.leased_physical_bytes == measured.leased_physical_bytes);
	CHECK(retained.active_coefficient_leases ==
	      measured.active_coefficient_leases);
	CHECK(retained.active_leases == measured.active_leases);
}

}  // namespace qsp_pipeline_test
