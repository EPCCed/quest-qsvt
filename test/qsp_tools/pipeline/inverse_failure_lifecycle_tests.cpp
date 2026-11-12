#include "late_inverse_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <limits>
#include <memory>
#include <utility>
#include <variant>

namespace {

using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;
namespace nlft = qsp_tools::nlft;

struct BodyFailureObservation final {
	std::shared_ptr<nlft::details::NlftWorkspace<Scalar>> workspace;
};

struct InvalidInverseBody final {
	std::shared_ptr<BodyFailureObservation> observation;

	template <typename Context>
	auto operator()(Context const& context,
	                nlft::details::NlftPlan plan,
	                qsp_tools::polynomial::Laurent<Scalar> factor,
	                qsp_tools::polynomial::Laurent<Scalar> target,
	                detail::nlft_graph::PlanNodePlacement placement) const {
		// Corrupt only the execution copy at the private boundary. The completed
		// Weiss report remains immutable and associated with the retained target.
		factor = qsp_tools::polynomial::Laurent<Scalar>{
				Eigen::VectorX<Scalar>::Zero(factor.size()).eval(), factor.offset()};
		auto submitted = detail::nlft_graph::submit_inverse_graph(
				context, std::move(plan), std::move(factor), std::move(target), true,
				std::move(placement));
		if (submitted) {
			observation->workspace = submitted->workspace;
		}
		return submitted;
	}
};

TEST_CASE("Inverse placement rejection preserves completion and admitted plan",
          "[unit][qsp][pipeline][evidence][inverse-late][placement]") {
	auto const controls = GENERATE(false, true);
	auto const scheduled = GENERATE(false, true);
	CAPTURE(controls, scheduled);
	with_executor(scheduled, [&](auto executor) {
		// A multi-node plan is needed to overflow a placement range. A serial
		// plan with only ordinal zero accepts every representable base.
		auto input = completed_input(2048, controls);
		auto const retained = input->prepared.retention.evidence;
		auto context = graph::make_graph_context(
				executor, graph::GraphDescriptor{.graph_id = graph::GraphId{0x1a7eU}});
		REQUIRE(context);
		auto result =
				publish_inverse_failure(*context, std::move(input),
				                        detail::PipelineInverseSubmission{},
				                        std::numeric_limits<std::size_t>::max())
						.get();
		REQUIRE_FALSE(result);
		CHECK(result.error().location() ==
		      PipelineFailureLocation{.stage = PipelineStage::inverse_nlft,
		                              .index = 0});
		CHECK(result.error().code() == PipelineFailureCode::resource_limit);
		CHECK(std::get<nlft::Error>(result.error().cause()) ==
		      nlft::Error::ResourceLimit);
		REQUIRE(result.error().available_evidence());
		CHECK(result.error().available_evidence() == retained);
		REQUIRE(retained->nlft);
		CHECK(retained->nlft->coefficient_count == 2049);
		CHECK_FALSE(retained->nlft->final_telemetry);
		CHECK(retained->completion);
		CHECK(retained->admitted_gap_lower_bound ==
		      retained->completion->admission().gap_lower_bound());
	});
}

TEST_CASE("Inverse task-body failure preserves evidence and releases leases",
          "[unit][qsp][pipeline][evidence][inverse-late][body][leases]") {
	auto const controls = GENERATE(false, true);
	auto const scheduled = GENERATE(false, true);
	CAPTURE(controls, scheduled);
	with_executor(scheduled, [&](auto executor) {
		auto input = completed_input(1, controls);
		auto const retained = input->prepared.retention.evidence;
		auto observation = std::make_shared<BodyFailureObservation>();
		auto context = graph::make_graph_context(
				executor, graph::GraphDescriptor{.graph_id = graph::GraphId{0x1a7e4U}});
		REQUIRE(context);
		auto result = publish_inverse_failure(*context, std::move(input),
		                                      InvalidInverseBody{observation})
		                  .get();
		REQUIRE_FALSE(result);
		CHECK(result.error().location() ==
		      PipelineFailureLocation{.stage = PipelineStage::inverse_nlft,
		                              .index = 1});
		CHECK(result.error().code() == PipelineFailureCode::invalid_polynomial);
		CHECK(std::get<nlft::Error>(result.error().cause()) ==
		      nlft::Error::InvalidInput);
		REQUIRE(result.error().available_evidence());
		CHECK(result.error().available_evidence() == retained);
		CHECK(retained->source);
		CHECK(retained->normalized_target);
		CHECK(retained->completion);
		CHECK(retained->admitted_gap_lower_bound ==
		      retained->completion->admission().gap_lower_bound());
		REQUIRE(retained->nlft);
		CHECK_FALSE(retained->nlft->final_telemetry);
		CHECK_FALSE(retained->reflection_coefficients);
		REQUIRE(observation->workspace);
		auto const measured = observation->workspace->telemetry();
		CHECK(measured.active_leases == 0);
		CHECK(measured.active_coefficient_leases == 0);
		CHECK(measured.leased_physical_bytes == 0);
		CHECK(measured.resident_coefficients_bytes == 0);
		CHECK(measured.pending_requests == 0);
	});
}

}  // namespace
