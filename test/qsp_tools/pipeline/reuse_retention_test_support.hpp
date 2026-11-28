#pragma once

#include "graph_observer_test_support.hpp"
#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <memory>

namespace qsp_pipeline_test::reuse_retention {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Real;
using qsp_pipeline_test::Scalar;
namespace graph = qsp_tools::detail::graph_execution;
namespace pipeline = qsp_tools::solvers::detail;

struct NormStarts final {
	std::shared_ptr<std::atomic_size_t> count;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.kind == graph::GraphEventKind::task_start &&
		    event.subject.stage == graph::StageId::norm)
			count->fetch_add(1, std::memory_order_relaxed);
	}
};

inline auto target_polynomial() -> polynomial::Laurent<Scalar> {
	return polynomial::Laurent<Scalar>{{Scalar{0.125, 0.0}, Scalar{0.125, 0.0}},
	                                   0};
}

template <execution::QSPExecutor Executor>
auto check_reused_bound(Executor executor) -> void {
	auto original = make_polynomial_control_request(target_polynomial());
	REQUIRE(original);
	auto admitted = admit_qsp(executor, std::move(*original));
	REQUIRE(admitted);
	auto options = Options{};
	options.retention.source = true;
	options.retention.normalized_target = true;
	options.retention.norm_bound = true;
	options.retention.admitted_target = true;
	options.retention.max_bytes = 0;
	options.completion.max_grid_size = 1;
	auto starts = std::make_shared<std::atomic_size_t>();
	auto run = [&] {
		starts->store(0);
		auto request = make_admitted_control_request(*admitted, options);
		REQUIRE(request);
		return pipeline::submit_qsp_observed(
							 executor, std::move(*request),
							 graph::RootDescriptor{.domain = 7, .attempt = 0, .route = 1}, 1,
							 1, CallbackObserver::make(NormStarts{starts}))
		    .get();
	};
	// Discover the actual cumulative source, target and completed-bound
	// charges; no historical envelope size is baked into the fixture.
	for (int owner = 0; owner < 3; ++owner) {
		auto result = run();
		REQUIRE_FALSE(result);
		auto const* cause =
				std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
		REQUIRE(cause);
		REQUIRE(cause->kind == PipelineInfrastructureFailureKind::retention_limit);
		REQUIRE(cause->requested > options.retention.max_bytes);
		CHECK(starts->load() == 0);
		options.retention.max_bytes = cause->requested;
	}
	auto capped = run();
	REQUIRE_FALSE(capped);
	CHECK(capped.error().location().stage == PipelineStage::norm);
	CHECK(capped.error().code() == PipelineFailureCode::resource_limit);
	auto const* cause =
			std::get_if<PipelineInfrastructureFailure>(&capped.error().cause());
	REQUIRE(cause);
	CHECK(cause->kind == PipelineInfrastructureFailureKind::retention_limit);
	CHECK(cause->available == options.retention.max_bytes);
	REQUIRE(cause->requested > cause->available);
	CHECK(starts->load() == 0);
	auto const& evidence = capped.error().available_evidence();
	REQUIRE(evidence);
	CHECK(evidence->source.get() == &admitted->source());
	CHECK(evidence->normalized_target.get() == &admitted->polynomial());
	CHECK(evidence->admitted_gap_lower_bound == admitted->gap_lower_bound());
	CHECK_FALSE(evidence->admitted_target);
	CHECK_FALSE(evidence->completion);
	CHECK(evidence->norm_bound != nullptr);
	if (evidence->norm_bound) {
		CHECK(evidence->norm_bound->upper_bound() ==
		      admitted->norm_enclosure().upper_bound());
		CHECK(evidence->norm_bound->work().total_work_units() ==
		      admitted->norm_enclosure().work().total_work_units());
		CHECK(evidence->norm_bound->center() == Scalar{});
		CHECK(evidence->norm_bound->radius() == 1.0);
	}
	auto const all_owners = cause->requested;
	--options.retention.max_bytes;
	auto below_bound = run();
	REQUIRE_FALSE(below_bound);
	REQUIRE(below_bound.error().available_evidence());
	CHECK_FALSE(below_bound.error().available_evidence()->norm_bound);
	CHECK(starts->load() == 0);
	options.retention.max_bytes = all_owners;
	auto complete_owners = run();
	REQUIRE_FALSE(complete_owners);
	CHECK(complete_owners.error().location().stage == PipelineStage::completion);
	CHECK(starts->load() == 0);
	REQUIRE(complete_owners.error().available_evidence());
	CHECK(complete_owners.error().available_evidence()->norm_bound != nullptr);
	CHECK(complete_owners.error().available_evidence()->admitted_target !=
	      nullptr);
}
}  // namespace qsp_pipeline_test::reuse_retention
