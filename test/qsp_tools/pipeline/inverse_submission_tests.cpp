#include "late_inverse_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;
namespace nlft = qsp_tools::nlft;
namespace inverse = detail::nlft_graph;

struct PendingInverseWork final {
	hpx::promise<void> submitted;
	hpx::promise<graph::NodeResult<int, nlft::Error>> low;
	hpx::promise<graph::NodeResult<int, nlft::Error>> high;
	graph::NodeId low_node;
	graph::NodeId high_node;
	std::shared_ptr<nlft::details::NlftWorkspace<Scalar>> workspace;
	std::optional<graph::NodeTask<int, nlft::Error>> pending;
};

struct DeferredInverseSubmission final {
	std::shared_ptr<PendingInverseWork> state;
	bool reject_submission{};

	template <typename Context>
	auto operator()(Context const& context,
	                nlft::details::NlftPlan plan,
	                qsp_tools::polynomial::Laurent<Scalar>,
	                qsp_tools::polynomial::Laurent<Scalar>,
	                inverse::PlanNodePlacement placement) const
			-> std::expected<inverse::InverseGraphSubmission<Scalar>, nlft::Error> {
		struct Submitted final {
			hpx::promise<void>& signal;
			~Submitted() { signal.set_value(); }
		};
		auto notification = Submitted{state->submitted};
		auto workspace =
				inverse::make_workspace<Scalar>(plan, context.environment());
		if (!workspace) {
			return std::unexpected(workspace.error());
		}
		state->workspace = *workspace;
		state->low_node = inverse::node_id(plan.nodes().front(), placement);
		state->high_node = inverse::node_id(plan.nodes().back(), placement);
		auto const join_node = graph::NodeId{.stage = graph::StageId::inverse_nlft,
		                                     .index = state->high_node.index + 1};
		auto const root_node = graph::NodeId{.stage = graph::StageId::inverse_nlft,
		                                     .index = join_node.index + 1};
		auto lease = inverse::reserve_coefficient_slots(*workspace, 1);
		if (!lease) {
			return std::unexpected(lease.error());
		}
		state->pending.emplace(graph::submit_leaf(
				context,
				graph::NodeId{.stage = graph::StageId::inverse_nlft,
				              .index = root_node.index + 1},
				graph::SemanticNode::nlft_inverse_upper, 1,
				[owned = std::make_shared<inverse::CoefficientLease<Scalar>>(
						 std::move(*lease))]() mutable -> std::expected<int, nlft::Error> {
					owned.reset();
					return 1;
				}));
		if (reject_submission) {
			throw std::bad_alloc{};
		}
		auto tasks = std::vector<graph::IndexedNodeTask<int, nlft::Error>>{};
		tasks.emplace_back(state->high_node, state->high.get_future());
		tasks.emplace_back(state->low_node, state->low.get_future());
		auto joined = graph::join_indexed(context, join_node,
		                                  graph::SemanticNode::nlft_inverse_upper,
		                                  std::move(tasks));
		auto root = graph::dataflow_leaf(
				context, root_node, graph::SemanticNode::nlft_inverse_upper, 0,
				graph::IndexedNodeTask<std::vector<int>, nlft::Error>{
						join_node, std::move(joined)},
				[](std::vector<int>&&)
						-> std::expected<inverse::ResidentInverseAuxiliary<Scalar>,
						                 nlft::Error> {
					return std::unexpected(nlft::Error::InvalidInput);
				});
		auto residence = inverse::reserve_coefficient_slots(
				*workspace, plan.coefficient_count());
		if (!residence) {
			return std::unexpected(residence.error());
		}
		auto gamma = std::make_shared<inverse::GammaStorage<Scalar>>(
				inverse::GammaStorage<Scalar>{
						.residence = std::move(*residence),
						.coefficients = std::vector<Scalar>(plan.coefficient_count())});
		auto coefficients =
				std::shared_ptr<std::vector<Scalar>>{gamma, &gamma->coefficients};
		return inverse::InverseGraphSubmission<Scalar>{
				.root = {root_node, std::move(root)},
				.plan = std::move(plan),
				.workspace = std::move(*workspace),
				.reflection_coefficients = std::move(coefficients)};
	}
};

auto check_retained(
		Result const& result,
		std::shared_ptr<PipelinePartialEvidence<Real>> const& retained,
		PendingInverseWork const& state) -> void {
	REQUIRE_FALSE(result);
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
	REQUIRE(state.workspace);
	auto const measured = state.workspace->telemetry();
	CHECK(measured.active_coefficient_leases == 0);
	CHECK(measured.active_leases == 0);
	CHECK(measured.resident_coefficients_bytes == 0);
	CHECK(measured.leased_physical_bytes == 0);
	CHECK(measured.pending_requests == 0);
}

TEST_CASE(
		"Inverse submission failure drains submitted coefficient leases",
		"[unit][qsp][pipeline][evidence][inverse-late][submission][drainage]") {
	auto const controls = GENERATE(false, true);
	auto const scheduled = GENERATE(false, true);
	CAPTURE(controls, scheduled);
	with_executor(scheduled, [&](auto executor) {
		auto input = completed_input(1, controls);
		auto const retained = input->prepared.retention.evidence;
		auto state = std::make_shared<PendingInverseWork>();
		auto submitted = state->submitted.get_future();
		auto context = graph::make_graph_context(
				executor, graph::GraphDescriptor{.graph_id = graph::GraphId{0x1a7e5U}},
				graph::GraphOptions{.transient_workspace_capacity = 1});
		REQUIRE(context);
		auto held = context->gate().acquire(1).get();
		REQUIRE(held);
		auto future = publish_inverse_failure(
				*context, std::move(input), DeferredInverseSubmission{state, true});
		submitted.get();
		REQUIRE(state->pending);
		CHECK_FALSE(state->pending->is_ready());
		CHECK_FALSE(future.is_ready());
		CHECK(state->workspace->telemetry().active_coefficient_leases == 1);
		held->release();
		auto result = future.get();
		CHECK(state->pending->get().has_value());
		check_retained(result, retained, *state);
		CHECK(result.error().location() ==
		      PipelineFailureLocation{.stage = PipelineStage::inverse_nlft,
		                              .index = 0});
		CHECK(result.error().code() == PipelineFailureCode::resource_limit);
		CHECK(
				std::get<PipelineInfrastructureFailure>(result.error().cause()).kind ==
				PipelineInfrastructureFailureKind::allocation_failure);
	});
}

TEST_CASE(
		"Inverse sibling failures keep the original indexed cause in either order",
		"[unit][qsp][pipeline][evidence][inverse-late][siblings][determinism]") {
	auto const controls = GENERATE(false, true);
	auto const scheduled = GENERATE(false, true);
	auto const low_first = GENERATE(false, true);
	auto const infrastructure = GENERATE(false, true);
	CAPTURE(controls, scheduled, low_first, infrastructure);
	with_executor(scheduled, [&](auto executor) {
		auto input = completed_input(2048, controls);
		auto const retained = input->prepared.retention.evidence;
		auto state = std::make_shared<PendingInverseWork>();
		auto submitted = state->submitted.get_future();
		auto context = graph::make_graph_context(
				executor, graph::GraphDescriptor{.graph_id = graph::GraphId{0x1a7e6U}},
				graph::GraphOptions{.transient_workspace_capacity = 1});
		REQUIRE(context);
		auto future = publish_inverse_failure(
				*context, std::move(input), DeferredInverseSubmission{state, false});
		submitted.get();
		REQUIRE(state->pending);
		REQUIRE(state->pending->get().has_value());
		REQUIRE(state->low_node < state->high_node);
		auto low = [&] {
			if (infrastructure) {
				state->low.set_exception(std::make_exception_ptr(
						std::runtime_error{"inverse task infrastructure"}));
			} else {
				state->low.set_value(std::unexpected(graph::IndexedFailure<nlft::Error>{
						state->low_node, nlft::Error::InvalidInput}));
			}
		};
		auto high = [&] {
			state->high.set_value(std::unexpected(graph::IndexedFailure<nlft::Error>{
					state->high_node, nlft::Error::MultiplyFailed}));
		};
		if (low_first) {
			low();
		} else {
			high();
		}
		CHECK_FALSE(future.is_ready());
		if (low_first) {
			high();
		} else {
			low();
		}
		auto result = future.get();
		check_retained(result, retained, *state);
		CHECK(result.error().location() ==
		      PipelineFailureLocation{.stage = PipelineStage::inverse_nlft,
		                              .index = state->low_node.index});
		if (infrastructure) {
			CHECK(result.error().code() == PipelineFailureCode::executor_failure);
			CHECK(std::get<PipelineInfrastructureFailure>(result.error().cause())
			          .kind ==
			      PipelineInfrastructureFailureKind::unexpected_exception);
		} else {
			CHECK(result.error().code() == PipelineFailureCode::invalid_polynomial);
			CHECK(std::get<nlft::Error>(result.error().cause()) ==
			      nlft::Error::InvalidInput);
		}
	});
}

}  // namespace
