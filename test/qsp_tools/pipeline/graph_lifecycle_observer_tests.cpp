#include "test_support.hpp"

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/executors.hpp>
#include <hpx/modules/futures.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "detail/graph_execution.hpp"

namespace {

using qsp_pipeline_test::CertifiedConstant;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Polynomial;
using qsp_pipeline_test::Real;
using qsp_pipeline_test::Result;
using qsp_pipeline_test::Scalar;
namespace graph = qsp_tools::detail::graph_execution;

class RuntimeOwner final {
 public:
	RuntimeOwner() {
		auto parameters = hpx::init_params{};
		parameters.mode = hpx::runtime_mode::local;
		parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
		parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
		started_ = runtime_.start(0, nullptr, parameters);
	}

	RuntimeOwner(RuntimeOwner const&) = delete;
	auto operator=(RuntimeOwner const&) -> RuntimeOwner& = delete;
	~RuntimeOwner() {
		if (started_) {
			static_cast<void>(runtime_.stop());
		}
	}

	[[nodiscard]] auto started() const noexcept -> bool { return started_; }

 private:
	hpx::manage_runtime runtime_;
	bool started_{};
};

struct EventState final {
	std::mutex mutex;
	std::vector<graph::GraphEvent> events;
};

class RecordingObserver final {
 public:
	explicit RecordingObserver(std::shared_ptr<EventState> state) noexcept
			: state_{std::move(state)} {}

	auto operator()(graph::GraphEvent event) const noexcept -> void {
		auto lock = std::scoped_lock{state_->mutex};
		state_->events.push_back(event);
	}

 private:
	std::shared_ptr<EventState> state_;
};

TEST_CASE("Unified QSP graph runs on a caller-owned HPX executor",
          "[unit][qsp][pipeline][scheduled][ownership]") {
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto runtime = RuntimeOwner{};
	REQUIRE(runtime.started());
	auto executor = hpx::run_as_hpx_thread([] {
		auto& pool = hpx::resource::get_thread_pool("default");
		return qsp_tools::detail::graph_execution::make_scheduled_executor(pool);
	});
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.0, 0.0}, Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(request.has_value());

	auto result =
			qsp_tools::solvers::submit_qsp(executor, std::move(*request)).get();
	REQUIRE(result.has_value());
	CHECK(std::get<qsp_tools::solvers::PhasePipelineOutcome<Real>>(
						result->outcome())
	          .phases.values()
	          .size() == 2U);
}

TEST_CASE(
		"Scheduled inverse planning preserves the same scoped upstream evidence",
		"[unit][qsp][pipeline][scheduled][evidence][inverse-plan]") {
	using namespace qsp_tools::solvers;
	auto runtime = RuntimeOwner{};
	REQUIRE(runtime.started());
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_tools::execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	auto options = Options{};
	options.nlft.max_resident_bytes = 1U;
	options.collect_fast_diagnostic = false;
	options.retention = {
			.source = true, .normalized_target = true, .completion = true};
	auto phase = make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
	auto control = make_polynomial_control_request(
			Polynomial{{Scalar{0.125, 0.0}, Scalar{0.0625, 0.0}}, 0}, options);
	REQUIRE(phase.has_value());
	REQUIRE(control.has_value());
	auto phase_result = run_qsp(executor, std::move(*phase));
	auto control_result = run_qsp(executor, std::move(*control));
	auto check = [](Result const& result, Scalar first, Scalar second,
	                bool classic) {
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().location() ==
		      PipelineFailureLocation{.stage = PipelineStage::inverse_nlft,
		                              .index = 0});
		CHECK(result.error().code() == PipelineFailureCode::resource_limit);
		REQUIRE(
				std::holds_alternative<qsp_tools::nlft::Error>(result.error().cause()));
		CHECK(std::get<qsp_tools::nlft::Error>(result.error().cause()) ==
		      qsp_tools::nlft::Error::ResourceLimit);
		auto const& evidence = result.error().available_evidence();
		REQUIRE(evidence);
		REQUIRE(evidence->source);
		REQUIRE(evidence->normalized_target);
		REQUIRE(evidence->completion);
		auto const& source =
				std::get<PolynomialSourceSnapshot<Real>>(*evidence->source);
		CHECK(source.basis == qsp_tools::polynomial::Basis::Chebyshev);
		REQUIRE(source.coefficients.size() == 2);
		CHECK(source.coefficients(0) == first);
		CHECK(source.coefficients(1) == second);
		REQUIRE(evidence->normalized_target->size() == 2);
		CHECK(evidence->normalized_target->offset() == 0);
		CHECK(evidence->normalized_target->at(0) ==
		      (classic ? Scalar{0.125, 0.0} : first));
		CHECK(evidence->normalized_target->at(1) ==
		      (classic ? Scalar{0.125, 0.0} : second));
		CHECK(evidence->admitted_gap_lower_bound ==
		      evidence->completion->admission().gap_lower_bound());
		REQUIRE(evidence->admitted_gap_lower_bound);
		CHECK(*evidence->admitted_gap_lower_bound > 0.7);
		CHECK(evidence->completion->residual().upper_bound() <= 2e-12);
		CHECK_FALSE(evidence->nlft);
		CHECK_FALSE(evidence->reflection_coefficients);
		CHECK_FALSE(evidence->direct_certificate);
		CHECK_FALSE(evidence->fast_diagnostic);
	};
	check(phase_result, Scalar{}, Scalar{0.25, 0.0}, true);
	check(control_result, Scalar{0.125, 0.0}, Scalar{0.0625, 0.0}, false);
}

TEST_CASE(
		"Completion retention admission rejects before the producing subgraph "
		"starts",
		"[unit][qsp][pipeline][graph][observer][retention]") {
	using namespace qsp_tools::solvers;
	auto options = Options{};
	options.retention.completion = true;
	options.retention.max_bytes = 1U;
	auto request = make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request.has_value());
	auto events = std::make_shared<EventState>();
	auto result =
			detail::submit_qsp_observed(
					hpx::execution::sequenced_executor{}, std::move(*request),
					graph::RootDescriptor{.domain = std::uint64_t{0x515350524554ULL}}, 1,
					1, RecordingObserver{events})
					.get();
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().location().stage == PipelineStage::completion);
	CHECK(std::get<PipelineInfrastructureFailure>(result.error().cause()).kind ==
	      PipelineInfrastructureFailureKind::retention_limit);
	auto lock = std::scoped_lock{events->mutex};
	// Contractivity admission precedes completion ownership admission.
	CHECK(std::ranges::any_of(events->events, [](auto const& event) {
		return event.kind == graph::GraphEventKind::task_start &&
		       event.subject.stage == graph::StageId::norm;
	}));
	CHECK(std::ranges::none_of(events->events, [](auto const& event) {
		return event.kind == graph::GraphEventKind::task_start &&
		       event.subject.stage == graph::StageId::completion &&
		       event.subject.index != 0;
	}));
}

TEST_CASE("Unified QSP graph uses distinct cross-stage dependency identities",
          "[unit][qsp][pipeline][graph][topology]") {
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(request.has_value());
	auto owned = std::move(*request);
	using Request = std::remove_cvref_t<decltype(owned)>;
	auto const instance =
			qsp_tools::solvers::detail::PipelineBuilder<Request>::instance(owned);
	auto const owned_options = owned.options();
	auto events = std::make_shared<EventState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{
					.domain = std::uint64_t{0x51535050495045ULL},
					.instance = instance,
					.attempt = 0,
					.route = static_cast<std::uint64_t>(Request::route)},
			1, 1,
			graph::GraphOptions{
					.transient_workspace_capacity =
							owned_options.max_graph_transient_workspace_bytes},
			RecordingObserver{events});
	REQUIRE(context.has_value());
	auto root = qsp_tools::solvers::detail::PipelineBuilder<Request>::submit(
			*context, std::move(owned));
	auto result = qsp_tools::solvers::detail::project_pipeline_root(
										*context, std::move(root))
	                  .get();
	REQUIRE(result.has_value());

	auto observed = std::vector<graph::GraphEvent>{};
	{
		auto lock = std::scoped_lock{events->mutex};
		observed = events->events;
	}
	auto edges =
			observed | std::views::filter([](auto const& event) {
				return event.kind == graph::GraphEventKind::edge && event.has_peer;
			});
	CHECK_FALSE(std::ranges::any_of(
			edges, [](auto const& event) { return event.subject == event.peer; }));
	CHECK(std::ranges::any_of(edges, [](auto const& event) {
		return event.subject == graph::NodeId{.stage = graph::StageId::inverse_nlft,
		                                      .index = 0} &&
		       event.peer.stage == graph::StageId::completion;
	}));
	CHECK(std::ranges::any_of(edges, [](auto const& event) {
		return event.subject ==
		           graph::NodeId{.stage = graph::StageId::reconstruction,
		                         .index = 2} &&
		       event.peer == graph::NodeId{.stage = graph::StageId::reconstruction,
		                                   .index = 1};
	}));
}

TEST_CASE("Internal QSP submission preserves one observed graph context",
          "[unit][qsp][pipeline][graph][observer]") {
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(request.has_value());
	auto owned = std::move(*request);
	using Request = std::remove_cvref_t<decltype(owned)>;
	auto const root = graph::RootDescriptor{
			.domain = std::uint64_t{0x51535050495045ULL},
			.instance =
					qsp_tools::solvers::detail::PipelineBuilder<Request>::instance(owned),
			.attempt = 2,
			.route = static_cast<std::uint64_t>(Request::route),
			.catalog_attempt = true,
			.catalog_index = 1,
			.retry_tier = 2,
	};
	auto const options = owned.options();
	auto events = std::make_shared<EventState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{}, root, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity =
			                        options.max_graph_transient_workspace_bytes},
			RecordingObserver{events});
	REQUIRE(context.has_value());

	auto result = qsp_tools::solvers::detail::submit_qsp_on_context(
										*context, std::move(owned))
	                  .get();
	REQUIRE(result.has_value());

	auto observed = std::vector<graph::GraphEvent>{};
	{
		auto lock = std::scoped_lock{events->mutex};
		observed = events->events;
	}
	REQUIRE_FALSE(observed.empty());
	CHECK(observed.front().kind == graph::GraphEventKind::graph_start);
	CHECK(observed.back().kind == graph::GraphEventKind::graph_finish);
	CHECK(std::ranges::all_of(observed, [&](auto const& event) {
		return event.graph_id == graph::derive_graph_id(root) &&
		       event.root == root && event.requested_workers == 1U &&
		       event.effective_workers == 1U &&
		       event.executor_kind == graph::ExecutorKind::sequenced &&
		       event.scheduler_kind == graph::SchedulerKind::inline_deferred;
	}));
}

TEST_CASE("Unified QSP graph publishes authoritative logical-work evidence",
          "[unit][qsp][pipeline][graph][observer][work]") {
	auto options = Options{};
	options.collect_fast_diagnostic = false;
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
					&result->source());
	REQUIRE(source != nullptr);
	auto const* outcome =
			std::get_if<qsp_tools::solvers::PhasePipelineOutcome<Real>>(
					&result->outcome());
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
	CHECK(norm->logical_work == result->reflection()
	                                .completion.admission()
	                                .norm_enclosure()
	                                .work()
	                                .total_work_units());

	auto const completion =
			std::ranges::find_if(observed, [&](auto const& event) {
				return successful_finish(event) &&
				       event.subject.stage == graph::StageId::completion &&
				       event.has_logical_work &&
				       event.logical_work ==
				           result->reflection().completion.resources().work();
			});
	REQUIRE(completion != observed.end());

	auto const nlft = metric_for(
			graph::NodeId{.stage = graph::StageId::inverse_nlft, .index = 1});
	REQUIRE(nlft != observed.end());
	REQUIRE(nlft->has_logical_work);
	CHECK(nlft->logical_work == result->reflection().nlft.logical_work);

	auto const direct = metric_for(
			graph::NodeId{.stage = graph::StageId::reconstruction, .index = 3});
	REQUIRE(direct != observed.end());
	REQUIRE(direct->has_logical_work);
	CHECK(direct->logical_work ==
	      result->reflection().direct_certificate.plan().work());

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
	      outcome->evidence.exported_phase_certificate.plan().work());
}

TEST_CASE("Control lowering publishes its exact logical-work evidence",
          "[unit][qsp][pipeline][graph][observer][work][controls]") {
	auto request = qsp_tools::solvers::make_polynomial_control_request(
			Polynomial{{Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(request.has_value());
	auto events = std::make_shared<EventState>();
	auto result =
			qsp_tools::solvers::detail::submit_qsp_observed(
					hpx::execution::sequenced_executor{}, std::move(*request),
					graph::RootDescriptor{.domain = std::uint64_t{0x515350434f4e54ULL}},
					1, 1, RecordingObserver{events})
					.get();
	REQUIRE(result.has_value());
	auto const* outcome =
			std::get_if<qsp_tools::solvers::ControlPipelineOutcome<Real>>(
					&result->outcome());
	REQUIRE(outcome != nullptr);

	auto observed = std::vector<graph::GraphEvent>{};
	{
		auto lock = std::scoped_lock{events->mutex};
		observed = events->events;
	}
	auto const lowering = std::ranges::find_if(observed, [](auto const& event) {
		return event.kind == graph::GraphEventKind::task_finish &&
		       event.outcome == graph::GraphEventOutcome::success &&
		       event.subject ==
		           graph::NodeId{.stage = graph::StageId::lowering, .index = 0};
	});
	REQUIRE(lowering != observed.end());
	REQUIRE(lowering->has_logical_work);
	CHECK(lowering->logical_work == outcome->controls.gates.size() * 5U);
}

TEST_CASE("QSP public seal publishes only after submitted graph work is idle",
          "[unit][qsp][pipeline][graph][quiescence]") {
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0x51535051U}});
	REQUIRE(context.has_value());
	auto const validation =
			graph::NodeId{.stage = graph::StageId::validation, .index = 0};
	auto seal = qsp_tools::solvers::detail::make_pipeline_root_seal<Real>(
			*context, validation);
	auto submitted_activity = context->begin_activity();
	seal.record_failure(
			validation,
			graph::InfrastructureFailure{
					.kind = graph::InfrastructureFailureKind::unexpected_exception});

	CHECK_FALSE(seal.public_result.is_ready());
	submitted_activity.complete();
	auto result = seal.public_result.get();
	REQUIRE_FALSE(result.has_value());
	CHECK(
			result.error().location() ==
			qsp_tools::solvers::PipelineFailureLocation{
					.stage = qsp_tools::solvers::PipelineStage::validation, .index = 0});
	CHECK(result.error().code() ==
	      qsp_tools::solvers::PipelineFailureCode::executor_failure);
}

TEST_CASE("QSP public seal translates exceptional root futures",
          "[unit][qsp][pipeline][graph][exception]") {
	using StageFailure = qsp_tools::solvers::detail::PipelineStageFailure<Real>;
	using Report = qsp_tools::solvers::PhaseSynthesisResult<Real>;
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0x51535052U}});
	REQUIRE(context.has_value());
	auto const root_node =
			graph::NodeId{.stage = graph::StageId::report_seal, .index = 0};
	auto source = hpx::promise<graph::NodeResult<Report, StageFailure>>{};
	auto projected = qsp_tools::solvers::detail::project_pipeline_root(
			*context, qsp_tools::solvers::detail::PipelineNodeTask<Real>{
										root_node, source.get_future()});
	source.set_exception(
			std::make_exception_ptr(std::runtime_error{"executor completion"}));

	auto result = std::optional<Result>{};
	REQUIRE_NOTHROW(result.emplace(projected.get()));
	REQUIRE(result.has_value());
	REQUIRE_FALSE(result->has_value());
	CHECK(result->error().code() ==
	      qsp_tools::solvers::PipelineFailureCode::executor_failure);
}

}  // namespace
