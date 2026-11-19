#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <new>
#include <stdexcept>

namespace {
using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;

struct CountInverseSubmission final {
	std::size_t* calls;
	template <typename... Arguments>
	auto operator()(Arguments&&... arguments) const {
		++*calls;
		return detail::PipelineInverseSubmission{}(
				std::forward<Arguments>(arguments)...);
	}
};

TEST_CASE("Reflection ownership failure precedes inverse submission",
          "[unit][qsp][pipeline][reflection-allocation][sequenced]") {
	auto options = Options{};
	options.retention.admitted_target = true;
	options.retention.completion = true;
	auto request = make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request);
	auto completed =
			run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
	REQUIRE(completed);
	REQUIRE(completed->retained);
	REQUIRE(completed->retained->completion);
	REQUIRE(completed->retained->admitted_target);
	auto context = graph::make_graph_context(
			qsp_tools::execution::SequencedExecutor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xa84U}});
	REQUIRE(context);
	auto prepared = detail::PipelineAdmittedTargetFactory::prepare(
			*completed->retained->admitted_target, Options{}, {});
	REQUIRE(prepared);
	auto input = std::make_shared<detail::ReflectionInput<Real>>(
			detail::ReflectionInput<Real>{
					.prepared = std::move(*prepared),
					.completion = completed->retained->completion});
	auto length_failure = false;
	SECTION("bad_alloc retains the completed input") {}
	SECTION("length_error retains the completed input") {
		length_failure = true;
	}
	auto retained = std::make_shared<PipelinePartialEvidence<Real>>();
	retained->completion = completed->retained->completion;
	input->prepared.retention.evidence = retained;
	auto allocations = std::size_t{};
	auto submissions = std::size_t{};
	auto allocate = [&]<typename Value, typename... Arguments>(
											Arguments&&...) -> std::shared_ptr<Value> {
		++allocations;
		CHECK(submissions == 0);
		if (length_failure)
			throw std::length_error{"reflection owner overflow"};
		throw std::bad_alloc{};
	};
	auto inverse = detail::submit_gamma_graph(
			*context, input, 1, CountInverseSubmission{&submissions}, allocate);
	auto result = inverse.task.get();
	REQUIRE_FALSE(result);
	CHECK(allocations == 1);
	CHECK(submissions == 0);
	auto failure = detail::public_failure<Real>(std::move(result.error()));
	CHECK(failure.location() ==
	      PipelineFailureLocation{PipelineStage::inverse_nlft, 0});
	CHECK(failure.available_evidence() == retained);
	REQUIRE(retained->completion);
	CHECK_FALSE(retained->reflection_coefficients);
	auto const& cause = std::get<PipelineInfrastructureFailure>(failure.cause());
	CHECK(cause.kind ==
	      (length_failure
						 ? PipelineInfrastructureFailureKind::length_error
						 : PipelineInfrastructureFailureKind::allocation_failure));
	CHECK(allocations == 1);
}
}  // namespace
