#include <qsp_solver.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/executors.hpp>
#include <hpx/modules/futures.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <catch2/catch_test_macros.hpp>

#include <complex>
#include <concepts>
#include <expected>
#include <limits>
#include <memory>
#include <mutex>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "detail/graph_execution.hpp"

namespace {

using Real = double;
using Scalar = std::complex<Real>;
using Polynomial = qsp_tools::polynomial::Chebyshev<Scalar>;
using Options = qsp_tools::solvers::PipelineOptions<Real>;
using Result = qsp_tools::solvers::PipelineResult<Real>;
namespace graph = qsp_tools::detail::graph_execution;

static_assert(qsp_tools::solvers::PipelineReal<float>);
static_assert(qsp_tools::solvers::PipelineReal<double>);
static_assert(qsp_tools::solvers::PipelineReal<long double>);
static_assert(!qsp_tools::solvers::PipelineReal<int>);
static_assert(
		std::same_as<
				decltype(std::declval<qsp_tools::solvers::PipelineReport<Real>&&>()
				             .into_outcome()),
				qsp_tools::solvers::PipelineOutcome<Real>>);

TEST_CASE("Chebyshev-to-Laurent indices remain representable at int limits",
          "[unit][qsp][pipeline][preparation][index]") {
	constexpr auto maximum_degree = std::numeric_limits<int>::max() - 1;
	constexpr auto indices =
			qsp_tools::solvers::detail::chebyshev_to_laurent_indices(maximum_degree,
			                                                         maximum_degree);

	STATIC_REQUIRE(indices.has_value());
	STATIC_REQUIRE(indices->first == maximum_degree);
	STATIC_REQUIRE(indices->second == 0);
	STATIC_REQUIRE_FALSE(qsp_tools::solvers::detail::chebyshev_to_laurent_indices(
													 maximum_degree, -1)
	                         .has_value());
}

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

struct CertifiedConstant final {
	template <typename Value>
	[[nodiscard]] auto operator()(Value const&) const -> Value {
		return Value{0.25};
	}
};

class MoveOnlyCertifiedConstant final {
 public:
	explicit MoveOnlyCertifiedConstant(std::shared_ptr<int> lifetime)
			: lifetime_{std::move(lifetime)} {}
	MoveOnlyCertifiedConstant(MoveOnlyCertifiedConstant const&) = delete;
	auto operator=(MoveOnlyCertifiedConstant const&)
			-> MoveOnlyCertifiedConstant& = delete;
	MoveOnlyCertifiedConstant(MoveOnlyCertifiedConstant&&) noexcept = default;
	auto operator=(MoveOnlyCertifiedConstant&&) noexcept
			-> MoveOnlyCertifiedConstant& = default;

	template <typename Value>
	[[nodiscard]] auto operator()(Value const&) const -> Value {
		return Value{0.25};
	}

 private:
	std::shared_ptr<int> lifetime_;
};

struct PointOnly final {
	[[nodiscard]] auto operator()(Real value) const -> Real { return value; }
};

template <typename Function>
concept FunctionPhaseRequestable = requires(Function&& function) {
	qsp_tools::solvers::make_function_phase_request<Real>(
			std::forward<Function>(function), 0,
			qsp_tools::critical_point::interval_t<Real>{-1.0, 1.0}, Options{});
};

static_assert(FunctionPhaseRequestable<CertifiedConstant>);
static_assert(FunctionPhaseRequestable<CertifiedConstant&>);
static_assert(FunctionPhaseRequestable<MoveOnlyCertifiedConstant>);
static_assert(!FunctionPhaseRequestable<MoveOnlyCertifiedConstant&>);
static_assert(!FunctionPhaseRequestable<PointOnly>);

static_assert(requires(Polynomial polynomial, Options options) {
	{
		qsp_tools::solvers::make_polynomial_phase_request(std::move(polynomial),
		                                                  options)
	};
	{
		qsp_tools::solvers::make_polynomial_control_request(std::move(polynomial),
		                                                    options)
	};
});

TEST_CASE("Unified QSP requests expose executor-first submit and run roots",
          "[unit][qsp][pipeline][api]") {
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.0, 0.0}, Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(request.has_value());

	static_assert(std::same_as<decltype(qsp_tools::solvers::submit_qsp(
																 hpx::execution::sequenced_executor{},
																 std::move(*request))),
	                           hpx::future<Result>>);

	auto second = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.0, 0.0}, Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(second.has_value());
	static_assert(std::same_as<decltype(qsp_tools::solvers::run_qsp(
																 hpx::execution::sequenced_executor{},
																 std::move(*second))),
	                           Result>);
}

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
			Polynomial{{Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(request.has_value());

	auto result =
			qsp_tools::solvers::submit_qsp(executor, std::move(*request)).get();
	REQUIRE(result.has_value());
	CHECK(std::get<qsp_tools::solvers::PhasePipelineOutcome<Real>>(
						result->outcome())
	          .phases.values()
	          .size() == 1U);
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
	auto const options = owned.options();
	auto events = std::make_shared<EventState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{
					.domain = std::uint64_t{0x51535050495045ULL},
					.instance = instance,
					.attempt = 0,
					.route = static_cast<std::uint64_t>(Request::route)},
			1, 1,
			graph::GraphOptions{.transient_workspace_capacity =
			                        options.max_graph_transient_workspace_bytes},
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
	using Report = qsp_tools::solvers::PipelineReport<Real>;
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

TEST_CASE("QSP function requests decay-own move-only certifying callables",
          "[unit][qsp][pipeline][api][ownership]") {
	auto lifetime = std::make_shared<int>(17);
	auto request = qsp_tools::solvers::make_function_phase_request<Real>(
			MoveOnlyCertifiedConstant{lifetime}, 0,
			qsp_tools::critical_point::interval_t<Real>{-1.0, 1.0}, Options{});
	REQUIRE(request.has_value());
	CHECK(lifetime.use_count() == 2);
}

TEST_CASE("QSP polynomial requests materialize owned coefficients",
          "[unit][qsp][pipeline][api][ownership]") {
	auto polynomial = Polynomial{{Scalar{0.125, 0.0}, Scalar{0.25, 0.0}}, 0};
	auto request =
			qsp_tools::solvers::make_polynomial_phase_request(polynomial, Options{});
	REQUIRE(request.has_value());

	polynomial = Polynomial{{Scalar{0.5, 0.0}}, 0};
	CHECK(request->polynomial().coeffs_dense()(0) == Scalar{0.125, 0.0});
	CHECK(request->polynomial().coeffs_dense()(1) == Scalar{0.25, 0.0});
}

TEST_CASE("Unified function-to-phase graph retains atomic certified evidence",
          "[unit][qsp][pipeline][function][evidence]") {
	auto request = qsp_tools::solvers::make_function_phase_request<Real>(
			CertifiedConstant{}, 0,
			qsp_tools::critical_point::interval_t<Real>{-1.0, 1.0}, Options{});
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE(result.has_value());

	auto const* source =
			std::get_if<qsp_tools::solvers::FunctionSourceEvidence<Real>>(
					&result->source());
	REQUIRE(source != nullptr);
	CHECK(source->approximation.termination() ==
	      qsp_tools::remez::RemezTermination::Certified);
	CHECK(source->domain_map().domain().lower_unchecked() == -1.0);
	CHECK(source->domain_map().domain().upper_unchecked() == 1.0);

	auto const* outcome =
			std::get_if<qsp_tools::solvers::PhasePipelineOutcome<Real>>(
					&result->outcome());
	REQUIRE(outcome != nullptr);
	CHECK(outcome->phases.values().size() == 1U);
	REQUIRE(result->reflection().reflection_coefficients != nullptr);
	CHECK(result->reflection().reflection_coefficients->size() == 1U);
	CHECK(result->reflection()
	          .direct_certificate.reconstruction_upper_bound()
	          .has_value());
	CHECK(result->reflection().direct_certificate.response_upper_bound() <=
	      result->options().gamma_response_tolerance);
	CHECK(result->reflection().nlft.final_resident_coefficients_bytes == 0U);
	CHECK(result->reflection().nlft.final_leased_physical_bytes == 0U);
	CHECK(result->reflection().nlft.final_active_coefficient_leases == 0U);
	CHECK(result->reflection().nlft.final_active_leases == 0U);
	REQUIRE(result->reflection().fast_diagnostic.has_value());
	REQUIRE(result->reflection().fast_diagnostic->has_value());
	CHECK(result->reflection().fast_diagnostic->value().response_l1_upper_bound <=
	      result->options().gamma_response_tolerance);
	CHECK(outcome->evidence.exported_phase_certificate.response_upper_bound() <=
	      result->options().phase_response_tolerance);
	CHECK(result->outward_total_upper_bound().has_value());
}

TEST_CASE("Fast reconstruction diagnostics are an explicit optional branch",
          "[unit][qsp][pipeline][diagnostic]") {
	auto options = Options{};
	options.collect_fast_diagnostic = false;
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE(result.has_value());
	CHECK_FALSE(result->reflection().fast_diagnostic.has_value());
}

TEST_CASE("Unified control route is explicit about pre-lowering evidence scope",
          "[unit][qsp][pipeline][controls][evidence]") {
	auto request = qsp_tools::solvers::make_polynomial_control_request(
			Polynomial{{Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE(result.has_value());
	auto const* outcome =
			std::get_if<qsp_tools::solvers::ControlPipelineOutcome<Real>>(
					&result->outcome());
	REQUIRE(outcome != nullptr);
	CHECK(outcome->controls.gates.size() == 1U);
	CHECK_FALSE(result->outward_total_upper_bound().has_value());
}

TEST_CASE("Direct-certificate caps remain independent pipeline policies",
          "[unit][qsp][pipeline][resources][direct-certificate]") {
	auto options = Options{};
	options.direct_certificate.max_work = 1U;
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.0, 0.0}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().code() ==
	      qsp_tools::solvers::PipelineFailureCode::resource_limit);
	CHECK(std::holds_alternative<qsp_tools::solvers::direct_certificate::Failure>(
			result.error().cause()));
	CHECK(std::get<qsp_tools::solvers::direct_certificate::Failure>(
						result.error().cause()) ==
	      qsp_tools::solvers::direct_certificate::Failure::WorkLimit);
}

TEST_CASE("Polynomial coefficient admission precedes source snapshotting",
          "[unit][qsp][pipeline][resources][materialization]") {
	auto options = Options{};
	options.preparation.max_coefficients = 1U;
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.0, 0.0}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().location() ==
	      qsp_tools::solvers::PipelineFailureLocation{
						.stage = qsp_tools::solvers::PipelineStage::materialization,
						.index = 0});
	CHECK(result.error().code() ==
	      qsp_tools::solvers::PipelineFailureCode::resource_limit);
	auto const* cause =
			std::get_if<qsp_tools::solvers::PipelineInfrastructureFailure>(
					&result.error().cause());
	REQUIRE(cause != nullptr);
	CHECK(
			cause->kind ==
			qsp_tools::solvers::PipelineInfrastructureFailureKind::coefficient_limit);
}

TEST_CASE("Direct-certificate internal failures do not blame admitted sources",
          "[unit][qsp][pipeline][failure-mapping]") {
	auto const non_finite = qsp_tools::solvers::detail::map_direct_failure<Real>(
			qsp_tools::solvers::direct_certificate::Failure::InvalidInput);
	auto const support = qsp_tools::solvers::detail::map_direct_failure<Real>(
			qsp_tools::solvers::direct_certificate::Failure::SupportRange);

	CHECK(non_finite.code ==
	      qsp_tools::solvers::PipelineFailureCode::numerical_failure);
	CHECK(support.code ==
	      qsp_tools::solvers::PipelineFailureCode::executor_failure);
}

}  // namespace
