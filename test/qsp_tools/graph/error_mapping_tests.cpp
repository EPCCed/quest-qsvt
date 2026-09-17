#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <exception>
#include <expected>
#include <memory>
#include <stdexcept>
#include <utility>

namespace graph = qsp_tools::detail::graph_execution;

using qsp_graph_test::TestFailure;
using qsp_graph_test::node;

namespace {

enum class AdaptedFailure : std::uint8_t { mapped_low, mapped_high };

class MoveOnlyFailure final {
 public:
	explicit MoveOnlyFailure(int value) : value_{std::make_unique<int>(value)} {}
	MoveOnlyFailure(MoveOnlyFailure const&) = delete;
	auto operator=(MoveOnlyFailure const&) -> MoveOnlyFailure& = delete;
	MoveOnlyFailure(MoveOnlyFailure&&) noexcept = default;
	auto operator=(MoveOnlyFailure&&) noexcept -> MoveOnlyFailure& = default;

	[[nodiscard]] auto value() const noexcept -> int { return *value_; }

 private:
	std::unique_ptr<int> value_;
};

}  // namespace

TEST_CASE(
		"Body error mapping preserves values, source nodes, and infrastructure",
		"[unit][qsp][graph][errors]") {
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xE4404U}});
	REQUIRE(context.has_value());
	auto const source_id = node(graph::StageId::norm, 4);
	auto mapper = [](TestFailure error) noexcept {
		return error == TestFailure::low ? AdaptedFailure::mapped_low
		                                 : AdaptedFailure::mapped_high;
	};

	auto success =
			hpx::promise<graph::NodeResult<std::unique_ptr<int>, TestFailure>>{};
	auto mapped_success = graph::map_indexed_error(
			*context,
			graph::IndexedNodeTask<std::unique_ptr<int>, TestFailure>{
					source_id, success.get_future()},
			mapper);
	success.set_value(std::make_unique<int>(42));
	auto success_result = mapped_success.task.get();
	REQUIRE(success_result.has_value());
	CHECK(**success_result == 42);

	auto failure = hpx::promise<graph::NodeResult<int, TestFailure>>{};
	auto mapped_failure = graph::map_indexed_error(
			*context,
			graph::IndexedNodeTask<int, TestFailure>{source_id, failure.get_future()},
			mapper);
	failure.set_value(std::unexpected(
			graph::IndexedFailure<TestFailure>{source_id, TestFailure::high}));
	auto failure_result = mapped_failure.task.get();
	REQUIRE_FALSE(failure_result.has_value());
	CHECK(failure_result.error().node == source_id);
	REQUIRE(failure_result.error().body_error() != nullptr);
	CHECK(*failure_result.error().body_error() == AdaptedFailure::mapped_high);

	auto infrastructure = hpx::promise<graph::NodeResult<int, TestFailure>>{};
	auto mapped_infrastructure =
			graph::map_indexed_error(*context,
	                             graph::IndexedNodeTask<int, TestFailure>{
												 source_id, infrastructure.get_future()},
	                             mapper);
	infrastructure.set_value(std::unexpected(graph::IndexedFailure<TestFailure>{
			source_id,
			graph::InfrastructureFailure{
					.kind = graph::InfrastructureFailureKind::allocation_failure}}));
	auto infrastructure_result = mapped_infrastructure.task.get();
	REQUIRE_FALSE(infrastructure_result.has_value());
	CHECK(infrastructure_result.error().node == source_id);
	REQUIRE(infrastructure_result.error().infrastructure_error() != nullptr);
	CHECK(infrastructure_result.error().infrastructure_error()->kind ==
	      graph::InfrastructureFailureKind::allocation_failure);

	auto move_only = hpx::promise<graph::NodeResult<int, MoveOnlyFailure>>{};
	auto mapped_move_only = graph::map_indexed_error(
			*context,
			graph::IndexedNodeTask<int, MoveOnlyFailure>{source_id,
	                                                 move_only.get_future()},
			[](MoveOnlyFailure&& error) noexcept {
				return error.value() == 7 ? AdaptedFailure::mapped_low
		                              : AdaptedFailure::mapped_high;
			});
	move_only.set_value(std::unexpected(
			graph::IndexedFailure<MoveOnlyFailure>{source_id, MoveOnlyFailure{7}}));
	auto move_only_result = mapped_move_only.task.get();
	REQUIRE_FALSE(move_only_result.has_value());
	REQUIRE(move_only_result.error().body_error() != nullptr);
	CHECK(*move_only_result.error().body_error() == AdaptedFailure::mapped_low);

	auto exceptional = hpx::promise<graph::NodeResult<int, TestFailure>>{};
	auto mapped_exceptional =
			graph::map_indexed_error(*context,
	                             graph::IndexedNodeTask<int, TestFailure>{
												 source_id, exceptional.get_future()},
	                             mapper);
	exceptional.set_exception(
			std::make_exception_ptr(std::runtime_error{"source failure"}));
	auto exceptional_result = mapped_exceptional.task.get();
	REQUIRE_FALSE(exceptional_result.has_value());
	CHECK(exceptional_result.error().node == source_id);
	REQUIRE(exceptional_result.error().infrastructure_error() != nullptr);
	CHECK(exceptional_result.error().infrastructure_error()->kind ==
	      graph::InfrastructureFailureKind::unexpected_exception);

	auto mapper_failure = hpx::make_ready_future(
			graph::NodeResult<int, TestFailure>{std::unexpected(
					graph::IndexedFailure<TestFailure>{source_id, TestFailure::low})});
	auto mapped_mapper_failure =
			graph::map_indexed_error(*context,
	                             graph::IndexedNodeTask<int, TestFailure>{
												 source_id, std::move(mapper_failure)},
	                             [](TestFailure) -> AdaptedFailure {
												 throw std::runtime_error{"mapper failure"};
											 });
	auto mapper_failure_result = mapped_mapper_failure.task.get();
	REQUIRE_FALSE(mapper_failure_result.has_value());
	CHECK(mapper_failure_result.error().node == source_id);
	REQUIRE(mapper_failure_result.error().infrastructure_error() != nullptr);
	CHECK(mapper_failure_result.error().infrastructure_error()->kind ==
	      graph::InfrastructureFailureKind::unexpected_exception);
}
