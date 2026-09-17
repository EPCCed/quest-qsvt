#include "test_support.hpp"

#include <hpx/modules/async_local.hpp>
#include <hpx/modules/executors.hpp>

#include <cfenv>
#include <cstddef>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

namespace graph = qsp_tools::detail::graph_execution;
namespace nlft = qsp_tools::nlft;
namespace nlft_detail = qsp_tools::nlft::details;
namespace nlft_graph = qsp_tools::nlft::details::nlft_graph_implementation;

namespace {

using nlft_executor_root_test::event_position;
using nlft_executor_root_test::FloatingEnvironmentOwner;
using nlft_executor_root_test::input;
using nlft_executor_root_test::ObserverState;
using nlft_executor_root_test::RecordingObserver;
using nlft_executor_root_test::Scalar;
using nlft_executor_root_test::snapshot;

[[nodiscard]] constexpr auto nlft_node(std::size_t ordinal) noexcept
		-> graph::NodeId {
	return {.stage = graph::StageId::inverse_nlft, .index = ordinal};
}

}  // namespace

TEST_CASE("NLFT lane requests distinguish serial subtrees from single kernels",
          "[unit][nlft][graph][workspace][lane-request]") {
	auto const node = [](nlft_detail::NodeKind kind, std::size_t fft_length) {
		return nlft_detail::PlanNode{.kind = kind, .fft_length = fft_length};
	};

	for (auto const kind : {nlft_detail::NodeKind::ForwardSerial,
	                        nlft_detail::NodeKind::InverseSerial,
	                        nlft_detail::NodeKind::GammaSerial}) {
		auto const serial =
				nlft_detail::nlft_graph_implementation::lane_request(node(kind, 16U));
		CHECK(serial.maximum_transform_length == 16U);
		CHECK(serial.required_transform_lengths ==
		      std::vector<std::size_t>{2U, 4U, 8U, 16U});
	}

	for (auto const kind : {nlft_detail::NodeKind::ForwardMerge,
	                        nlft_detail::NodeKind::InverseMidpoint,
	                        nlft_detail::NodeKind::InverseOutput}) {
		auto const kernel =
				nlft_detail::nlft_graph_implementation::lane_request(node(kind, 16U));
		CHECK(kernel.maximum_transform_length == 16U);
		CHECK(kernel.required_transform_lengths == std::vector<std::size_t>{16U});
	}
}

TEST_CASE("Owned forward roots admit vector capacity rather than logical size",
          "[unit][nlft][graph][executor][ownership][resource]") {
	constexpr auto count = std::size_t{17};
	auto default_coefficients = input(count);
	default_coefficients.reserve(1024);
	auto default_result =
			nlft::submit_forward_transform(hpx::execution::sequenced_executor{},
			                               std::move(default_coefficients))
					.get();
	REQUIRE(default_result.has_value());

	auto coefficients = input(count);
	coefficients.reserve(1024);
	REQUIRE(coefficients.capacity() >= 1024);
	auto const plan = nlft_detail::make_forward_plan(count, 0, sizeof(Scalar));
	REQUIRE(plan.has_value());
	REQUIRE(coefficients.capacity() * sizeof(Scalar) >
	        plan->requested_workspace_bytes());
	auto exact_coefficients = input(count);
	exact_coefficients.reserve(1024);
	auto const exact_capacity_bytes =
			plan->requested_workspace_bytes() +
			(exact_coefficients.capacity() - count) * sizeof(Scalar);
	auto exact =
			nlft::submit_forward_transform(
					hpx::execution::sequenced_executor{}, std::move(exact_coefficients),
					0, nlft::Options{.max_resident_bytes = exact_capacity_bytes})
					.get();
	REQUIRE(exact.has_value());

	auto under_coefficients = input(count);
	under_coefficients.reserve(1024);
	auto const under_capacity_bytes =
			plan->requested_workspace_bytes() +
			(under_coefficients.capacity() - count) * sizeof(Scalar);
	auto one_under =
			nlft::submit_forward_transform(
					hpx::execution::sequenced_executor{}, std::move(under_coefficients),
					0, nlft::Options{.max_resident_bytes = under_capacity_bytes - 1U})
					.get();
	REQUIRE_FALSE(one_under.has_value());
	CHECK(one_under.error() == nlft::Error::ResourceLimit);

	auto result =
			nlft::submit_forward_transform(
					hpx::execution::sequenced_executor{}, std::move(coefficients), 0,
					nlft::Options{.max_resident_bytes =
					                  plan->requested_workspace_bytes()})
					.get();
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == nlft::Error::ResourceLimit);
}

TEST_CASE("NLFT work and resident caps admit exactly and reject one unit under",
          "[unit][nlft][graph][resource][boundary]") {
	constexpr auto count = std::size_t{2049};
	auto const gamma = input(count);
	auto const plan = nlft_detail::make_forward_plan(count, 0, sizeof(Scalar));
	REQUIRE(plan.has_value());

	auto options =
			nlft::Options{.max_work = plan->work(),
			              .max_resident_bytes = plan->requested_workspace_bytes()};
	auto exact =
			nlft::submit_forward_transform(hpx::execution::sequenced_executor{},
			                               std::vector<Scalar>{gamma}, 0, options)
					.get();
	REQUIRE(exact.has_value());

	--options.max_work;
	auto work_under =
			nlft::submit_forward_transform(hpx::execution::sequenced_executor{},
			                               std::vector<Scalar>{gamma}, 0, options)
					.get();
	REQUIRE_FALSE(work_under.has_value());
	CHECK(work_under.error() == nlft::Error::ResourceLimit);

	options.max_work = plan->work();
	--options.max_resident_bytes;
	auto resident_under =
			nlft::submit_forward_transform(hpx::execution::sequenced_executor{},
			                               std::vector<Scalar>{gamma}, 0, options)
					.get();
	REQUIRE_FALSE(resident_under.has_value());
	CHECK(resident_under.error() == nlft::Error::ResourceLimit);
}

TEST_CASE("Workspace admission failures retain typed terminal evidence",
          "[unit][nlft][graph][workspace][failure][evidence]") {
	auto created =
			nlft_detail::NlftWorkspace<Scalar>::create({.max_resident_bytes = 0});
	REQUIRE(created.has_value());
	auto workspace =
			std::make_shared<nlft_detail::NlftWorkspace<Scalar>>(std::move(*created));
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x57464cU, .instance = 2}, 1, 1, {},
			RecordingObserver{observations});
	REQUIRE(context.has_value());

	auto invoked = false;
	auto const id = nlft_node(17);
	auto result =
			nlft_graph::submit_workspace_leaf(
					*context, workspace, id, graph::SemanticNode::nlft_forward,
					graph::GraphEventMetrics{},
					nlft_detail::NlftLaneRequest{.maximum_transform_length = 2,
					                             .required_transform_lengths = {2}},
					[&invoked](nlft_detail::NlftWorkspace<Scalar>::LaneLease&)
							-> std::expected<int, nlft::Error> {
						invoked = true;
						return 7;
					})
					.get();
	REQUIRE_FALSE(result.has_value());
	REQUIRE(result.error().body_error() != nullptr);
	CHECK(*result.error().body_error() == nlft::Error::ResourceLimit);
	CHECK_FALSE(invoked);

	auto const events = snapshot(observations);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::task_submit &&
					       event.subject == id;
				}) == 1);
	CHECK(std::ranges::none_of(events, [&](auto const& event) {
		return event.kind == graph::GraphEventKind::task_start &&
		       event.subject == id;
	}));
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::task_finish &&
					       event.subject == id &&
					       event.outcome == graph::GraphEventOutcome::body_failure;
				}) == 1);
	auto const telemetry = workspace->telemetry();
	CHECK(telemetry.active_leases == 0);
	CHECK(telemetry.leased_physical_bytes == 0);
	CHECK(telemetry.pending_requests == 0);
}

TEST_CASE("NLFT coefficient budgets drain queued lanes only after fenv restore",
          "[unit][nlft][graph][workspace][fenv][ordering]") {
	constexpr auto transform_length = std::size_t{2};
	constexpr auto lane_slots = 4U * transform_length;
	constexpr auto lane_bytes = lane_slots * sizeof(Scalar);
	auto environment_owner = FloatingEnvironmentOwner{};
	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x46454eU, .instance = 1}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 0});
	REQUIRE(context.has_value());
	REQUIRE(std::fesetround(FE_UPWARD) == 0);

	auto created = nlft_detail::NlftWorkspace<Scalar>::create(
			{.max_resident_bytes = 2U * lane_bytes});
	REQUIRE(created.has_value());
	auto workspace =
			std::make_shared<nlft_detail::NlftWorkspace<Scalar>>(std::move(*created));
	auto queued_observation = std::optional<hpx::future<std::pair<int, bool>>>{};
	auto body_rounding = std::optional<int>{};
	auto const id = nlft_node(91);
	auto task = nlft_graph::submit_budgeted_workspace_leaf(
			*context, workspace, id, graph::SemanticNode::nlft_forward,
			graph::GraphEventMetrics{},
			nlft_detail::NlftLaneRequest{
					.maximum_transform_length = transform_length,
					.required_transform_lengths = {transform_length}},
			lane_slots,
			[&](nlft_detail::NlftWorkspace<Scalar>::LaneLease&,
			    std::shared_ptr<nlft_graph::CoefficientLease<Scalar>> const&)
					-> std::expected<int, nlft::Error> {
				body_rounding = std::fegetround();
				auto waiting = workspace->acquire(transform_length);
				queued_observation.emplace(hpx::dataflow(
						hpx::execution::sequenced_executor{},
						hpx::unwrapping([](auto admitted) {
							return std::pair{std::fegetround(), admitted.has_value()};
						}),
						std::move(waiting)));
				return 7;
			},
			nlft_graph::ResidentFinalizer<Scalar, int>{.retained_bytes = 0});
	auto result = task.get();
	REQUIRE(result.has_value());
	CHECK(result->value == 7);
	REQUIRE(body_rounding.has_value());
	CHECK(*body_rounding == FE_DOWNWARD);
	REQUIRE(queued_observation.has_value());
	auto const [continuation_rounding, admitted] = queued_observation->get();
	CHECK(admitted);
	CHECK(continuation_rounding == FE_UPWARD);
	CHECK(std::fegetround() == FE_UPWARD);
	result = std::unexpected(
			graph::IndexedFailure<nlft::Error>{id, nlft::Error::InvalidInput});
	auto const telemetry = workspace->telemetry();
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
	CHECK(telemetry.pending_requests == 0);
}

TEST_CASE("Root sealing joins tracked work before publishing typed failure",
          "[unit][nlft][graph][root][lifetime][failure][evidence]") {
	using Result = std::expected<int, nlft::Error>;
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x534541U, .instance = 1}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 1},
			RecordingObserver{observations});
	REQUIRE(context.has_value());
	auto held = context->gate().acquire(1).get();
	REQUIRE(held.has_value());
	auto const root_id = nlft_node(31);
	auto const child_id = nlft_node(32);
	auto seal = nlft_graph::make_root_seal<Result>(*context, root_id);
	auto child_ran = false;
	auto child =
			graph::submit_leaf(*context, child_id, graph::SemanticNode::nlft_forward,
			                   1, [&child_ran]() noexcept -> Result {
													 child_ran = true;
													 return 1;
												 });
	auto root =
			nlft_graph::body_failure_task<int>(root_id, nlft::Error::InvalidInput);
	nlft_graph::bind_graph_root(*context, std::move(root), seal.state,
	                            std::move(seal.construction));
	CHECK_FALSE(seal.public_result.is_ready());
	CHECK_FALSE(child_ran);

	held->release();
	auto result = seal.public_result.get();
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == nlft::Error::InvalidInput);
	CHECK(child_ran);
	CHECK(child.get().has_value());
	auto const events = snapshot(observations);
	auto const child_finish =
			event_position(events, graph::GraphEventKind::task_finish, child_id,
			               graph::SemanticNode::nlft_forward);
	auto const graph_finish =
			event_position(events, graph::GraphEventKind::graph_finish, root_id,
			               graph::SemanticNode::report_seal);
	REQUIRE(child_finish.has_value());
	REQUIRE(graph_finish.has_value());
	CHECK(*child_finish < *graph_finish);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::graph_finish &&
					       event.subject == root_id &&
					       event.outcome == graph::GraphEventOutcome::body_failure;
				}) == 1);
	CHECK(std::ranges::none_of(
			events | std::views::drop(*graph_finish + 1U), [](auto const& event) {
				return event.kind == graph::GraphEventKind::task_submit ||
				       event.kind == graph::GraphEventKind::task_start ||
				       event.kind == graph::GraphEventKind::task_finish;
			}));
}

TEST_CASE("Singleton forward root records live input and output coefficients",
          "[unit][nlft][graph][workspace][forward][singleton]") {
	constexpr auto count = std::size_t{1};
	constexpr auto planned_bytes = 24U * sizeof(Scalar);
	// The singleton leaf needs only its exact two-coefficient result while the
	// one-coefficient source remains live.
	constexpr auto admitted_peak_bytes = 3U * sizeof(Scalar);
	constexpr auto completed_output_bytes = 2U * sizeof(Scalar);
	auto plan = nlft_detail::make_forward_plan(count, 0, sizeof(Scalar));
	REQUIRE(plan.has_value());
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x534631U, .instance = count}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 0},
			RecordingObserver{observations});
	REQUIRE(context.has_value());

	auto submitted = nlft_graph::submit_forward_graph(*context, std::move(*plan),
	                                                  input(count), 0);
	REQUIRE(submitted.has_value());
	auto const ready = submitted->workspace->telemetry();
	CHECK(ready.resident_coefficients_bytes == completed_output_bytes);
	CHECK(ready.resident_coefficients_high_water_bytes == admitted_peak_bytes);
	CHECK(ready.known_resident_bytes == completed_output_bytes);
	CHECK(ready.known_high_water_bytes == admitted_peak_bytes);
	CHECK(ready.active_coefficient_leases == 1);
	auto completed =
			nlft_graph::project_graph_root(*context, std::move(submitted->root));
	REQUIRE(completed.get().has_value());

	CHECK(submitted->plan.requested_workspace_bytes() == planned_bytes);
	auto const telemetry = submitted->workspace->telemetry();
	CHECK(telemetry.resident_coefficients_bytes == 0);
	CHECK(telemetry.resident_coefficients_high_water_bytes ==
	      admitted_peak_bytes);
	CHECK(telemetry.known_resident_bytes == 0);
	CHECK(telemetry.known_high_water_bytes == admitted_peak_bytes);
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
}

TEST_CASE("Singleton inverse root records inputs gamma and auxiliary output",
          "[unit][nlft][graph][workspace][inverse][singleton]") {
	constexpr auto count = std::size_t{1};
	constexpr auto planned_bytes = 36U * sizeof(Scalar);
	// The singleton auxiliary pair overlaps the 2N input and preallocated gamma.
	constexpr auto admitted_peak_bytes = 5U * sizeof(Scalar);
	constexpr auto completed_output_bytes = 3U * sizeof(Scalar);
	auto const forward = nlft::forward_transform(input(count));
	REQUIRE(forward.has_value());
	auto plan = nlft_detail::make_inverse_plan(
			count, forward->a.offset(), forward->b.offset(), sizeof(Scalar));
	REQUIRE(plan.has_value());
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x534931U, .instance = count}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 0},
			RecordingObserver{observations});
	REQUIRE(context.has_value());

	auto submitted = nlft_graph::submit_inverse_graph(
			*context, std::move(*plan),
			qsp_tools::polynomial::Laurent<Scalar>{forward->a},
			qsp_tools::polynomial::Laurent<Scalar>{forward->b});
	REQUIRE(submitted.has_value());
	auto const ready = submitted->workspace->telemetry();
	CHECK(ready.resident_coefficients_bytes == completed_output_bytes);
	CHECK(ready.resident_coefficients_high_water_bytes == admitted_peak_bytes);
	CHECK(ready.known_resident_bytes == completed_output_bytes);
	CHECK(ready.known_high_water_bytes == admitted_peak_bytes);
	CHECK(ready.active_coefficient_leases == 2);
	auto completed = nlft_graph::project_inverse_root(
			*context, std::move(submitted->root),
			std::move(submitted->reflection_coefficients));
	REQUIRE(completed.get().has_value());

	CHECK(submitted->plan.requested_workspace_bytes() == planned_bytes);
	auto const telemetry = submitted->workspace->telemetry();
	CHECK(telemetry.resident_coefficients_bytes == 0);
	CHECK(telemetry.resident_coefficients_high_water_bytes ==
	      admitted_peak_bytes);
	CHECK(telemetry.known_resident_bytes == 0);
	CHECK(telemetry.known_high_water_bytes == admitted_peak_bytes);
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
}
