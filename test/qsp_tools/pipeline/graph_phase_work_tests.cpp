#include <catch2/catch_test_macros.hpp>
#include <ranges>
#include <type_traits>
#include "graph_observer_test_support.hpp"
namespace {
using namespace qsp_pipeline_test;
TEST_CASE("Unified QSP graph publishes authoritative logical-work evidence",
          "[unit][qsp][pipeline][graph][observer][work]") {
	auto options = Options{};
	options.retention.source = true;
	options.retention.completion = true;
	options.analysis.phase_certificate = true;
	options.analysis.reflection_certificate = true;
	auto request = qsp_tools::solvers::make_function_phase_request<Real>(
			CertifiedConstant{}, 0,
			qsp_tools::critical_point::interval_t<Real>{-1.0, 1.0}, options);
	REQUIRE(request.has_value());
	auto owned = std::move(*request);
	using Request = std::remove_cvref_t<decltype(owned)>;
	auto const owned_options = owned.options();
	auto events = std::make_shared<EventState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{
					.domain = std::uint64_t{0x51535050495045ULL},
					.instance =
							qsp_tools::solvers::detail::PipelineBuilder<Request>::instance(
									owned),
					.route = static_cast<std::uint64_t>(Request::route)},
			1, 1,
			graph::GraphOptions{
					.transient_workspace_capacity =
							owned_options.max_graph_transient_workspace_bytes},
			RecordingObserver{events});
	REQUIRE(context.has_value());

	auto result = qsp_tools::solvers::detail::submit_qsp_on_context(
										*context, std::move(owned))
	                  .get();
	REQUIRE(result.has_value());
	auto const* source =
			std::get_if<qsp_tools::solvers::FunctionSourceEvidence<Real>>(
					result->retained->source.get());
	REQUIRE(source != nullptr);
	auto const* outcome = result->numerical.get();
	REQUIRE(result->retained->completion);
	REQUIRE(result->analysis.phase_certificate);
	REQUIRE(result->analysis.phase_certificate->has_value());
	REQUIRE(result->analysis.reflection_certificate);
	REQUIRE(result->analysis.reflection_certificate->has_value());
	REQUIRE(outcome != nullptr);

	auto observed = std::vector<graph::GraphEvent>{};
	{
		auto lock = std::scoped_lock{events->mutex};
		observed = events->events;
	}
	auto const successful_finish = [](graph::GraphEvent const& event) {
		return event.kind == graph::GraphEventKind::task_finish &&
		       event.outcome == graph::GraphEventOutcome::success;
	};
	auto const metric_for = [&](graph::NodeId node) {
		return std::ranges::find_if(observed, [&](auto const& event) {
			return successful_finish(event) && event.subject == node;
		});
	};
	auto const validation = metric_for(
			graph::NodeId{.stage = graph::StageId::validation, .index = 0});
	REQUIRE(validation != observed.end());
	CHECK_FALSE(validation->has_logical_work);

	auto const remez = std::ranges::find_if(observed, [&](auto const& event) {
		return successful_finish(event) &&
		       event.semantic == graph::SemanticNode::remez_approximation;
	});
	REQUIRE(remez != observed.end());
	REQUIRE(remez->has_logical_work);
	auto const& remez_work = source->approximation.work();
	CHECK(remez->logical_work == remez_work.linear_solves() +
	                                 remez_work.point_evaluations() +
	                                 remez_work.interval_evaluations());

	auto const norm = std::ranges::find_if(observed, [&](auto const& event) {
		return successful_finish(event) &&
		       event.subject.stage == graph::StageId::norm;
	});
	REQUIRE(norm != observed.end());
	REQUIRE(norm->has_logical_work);
	CHECK(norm->logical_work == result->retained->completion->admission()
	                                .norm_enclosure()
	                                .work()
	                                .total_work_units());

	auto const completion =
			std::ranges::find_if(observed, [&](auto const& event) {
				return successful_finish(event) &&
				       event.subject.stage == graph::StageId::completion &&
				       event.has_logical_work &&
				       event.logical_work ==
				           result->numerical->facts.completion_charged_work;
			});
	REQUIRE(completion != observed.end());

	auto const nlft = metric_for(
			graph::NodeId{.stage = graph::StageId::inverse_nlft, .index = 1});
	REQUIRE(nlft != observed.end());
	REQUIRE(nlft->has_logical_work);
	CHECK(nlft->logical_work == result->numerical->facts.inverse.logical_work);

	auto const direct = metric_for(
			graph::NodeId{.stage = graph::StageId::reconstruction, .index = 3});
	REQUIRE(direct != observed.end());
	REQUIRE(direct->has_logical_work);
	CHECK(
			direct->logical_work ==
			result->analysis.reflection_certificate->value().report().plan().work());

	auto const lowering =
			metric_for(graph::NodeId{.stage = graph::StageId::lowering, .index = 0});
	REQUIRE(lowering != observed.end());
	REQUIRE(lowering->has_logical_work);
	CHECK(lowering->logical_work == outcome->phases.values().size() * 3U);

	auto const phase_certificate =
			metric_for(graph::NodeId{.stage = graph::StageId::lowering, .index = 1});
	REQUIRE(phase_certificate != observed.end());
	REQUIRE(phase_certificate->has_logical_work);
	CHECK(phase_certificate->logical_work ==
	      result->analysis.phase_certificate->value().report().plan().work());
}

}  // namespace
