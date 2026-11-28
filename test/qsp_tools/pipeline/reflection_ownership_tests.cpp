#include "graph_observer_test_support.hpp"
#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <memory>
#include <new>
#include <stdexcept>

namespace {
using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;

TEST_CASE("Completed reflection retention survives later lowering rejection",
          "[unit][qsp][pipeline][reflection-ownership][sequenced]") {
	auto options = Options{};
	options.retention.reflection_coefficients = true;
	options.lowering.max_output_bytes = 1;
	SECTION("Selected reflection coefficients remain available") {}
	SECTION("Unselected reflection coefficients remain absent") {
		options.retention.reflection_coefficients = false;
		options.retention.max_bytes = 0;
	}
	auto request = make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request);
	auto result =
			run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
	REQUIRE_FALSE(result);
	CHECK(result.error().location().stage == PipelineStage::lowering);
	auto const& retained = result.error().available_evidence();
	if (options.retention.reflection_coefficients) {
		REQUIRE(retained);
		REQUIRE(retained->reflection_coefficients);
		CHECK(retained->reflection_coefficients->size() == 2);
		CHECK_FALSE(retained->numerical_phases);
		REQUIRE(retained->nlft);
		REQUIRE(retained->nlft->final_telemetry);
		CHECK(retained->nlft->final_telemetry->active_coefficient_leases == 0);
	} else if (retained) {
		CHECK_FALSE(retained->reflection_coefficients);
	}
}

struct ObserveInverse final {
	std::shared_ptr<std::atomic_size_t> starts;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.kind == graph::GraphEventKind::task_start &&
		    event.subject.stage == graph::StageId::inverse_nlft &&
		    event.subject.index != 0)
			++*starts;
	}
};

TEST_CASE("Selected reflection ownership capacity rejects before inverse work",
          "[unit][qsp][pipeline][reflection-ownership][sequenced]") {
	auto options = Options{};
	options.retention.reflection_coefficients = true;
	options.retention.max_bytes = 1;
	auto request = make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request);
	auto starts = std::make_shared<std::atomic_size_t>();
	auto result =
			detail::submit_qsp_observed(
					qsp_tools::execution::SequencedExecutor{}, std::move(*request),
					graph::RootDescriptor{.domain = 8}, 1, 1,
					CallbackObserver::make(ObserveInverse{starts}))
					.get();
	REQUIRE_FALSE(result);
	CHECK(starts->load() == 0);
	CHECK(result.error().location().stage == PipelineStage::inverse_nlft);
	auto const& cause =
			std::get<PipelineInfrastructureFailure>(result.error().cause());
	CHECK(cause.kind == PipelineInfrastructureFailureKind::retention_limit);
	CHECK(cause.requested > options.retention.max_bytes);
	CHECK(cause.available == options.retention.max_bytes);
}
}  // namespace
