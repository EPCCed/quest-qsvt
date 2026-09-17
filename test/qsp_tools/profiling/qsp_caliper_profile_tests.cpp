#include "qsp_caliper_profile.hpp"
#include "test_helpers.hpp"

#include <boost/scope/scope_exit.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cfenv>
#include <concepts>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <type_traits>
#include <utility>

namespace {

namespace graph = qsp_tools::detail::graph_execution;
namespace profiling = qsvt::cli_driver::profiling;
using RestoreAction = profiling::FloatingEnvironmentRestoreFailureAction;
using RestoreContext = profiling::FloatingEnvironmentRestoreContext;
using SequencedExecutor = hpx::execution::sequenced_executor;
using NoopGraph = graph::GraphContext<SequencedExecutor, graph::NoopObserver>;
using CaliperGraph =
		graph::GraphContext<SequencedExecutor, profiling::CaliperObserver>;

consteval auto noop_observation_is_constant_evaluable() -> bool {
	graph::NoopObserver{}(graph::GraphEvent{});
	return true;
}

static_assert(graph::GraphObserver<profiling::CaliperObserver>);
static_assert(!std::is_polymorphic_v<profiling::CaliperObserver>);
static_assert(std::is_nothrow_invocable_r_v<void,
                                            profiling::CaliperObserver const&,
                                            graph::GraphEvent>);
static_assert(noop_observation_is_constant_evaluable());
static_assert(std::is_empty_v<graph::NoopObserver>);
static_assert(!std::same_as<NoopGraph, CaliperGraph>);
static_assert(!std::is_polymorphic_v<NoopGraph>);
static_assert(!std::is_polymorphic_v<CaliperGraph>);
static_assert(
		std::same_as<decltype(graph::make_graph_context(
										 std::declval<SequencedExecutor>(),
										 std::declval<graph::GraphDescriptor>(),
										 std::declval<graph::GraphOptions>(),
										 std::declval<profiling::CaliperObserver>())),
		             std::expected<CaliperGraph, graph::InfrastructureFailure>>);
static_assert(profiling::floating_environment_restore_failure_action(
									RestoreContext::observer) == RestoreAction::fail_stop);
static_assert(profiling::floating_environment_restore_failure_action(
									RestoreContext::session) == RestoreAction::return_error);
static_assert(profiling::floating_environment_restore_failure_action(
									RestoreContext::cleanup) == RestoreAction::fail_stop);

TEST_CASE("Caliper profile paths are rank-distinct and deterministic",
          "[unit][qsp][profiling][caliper][mpi]") {
	auto serial = profiling::ranked_output_path("trace.cali", 0, 1);
	REQUIRE(serial.has_value());
	CHECK(*serial == std::filesystem::path{"trace.cali"});

	auto rank = profiling::ranked_output_path("profiles/trace.cali", 2, 4);
	REQUIRE(rank.has_value());
	CHECK(*rank == std::filesystem::path{"profiles/trace.rank-2-of-4.cali"});
	CHECK_FALSE(profiling::ranked_output_path({}, 0, 1).has_value());
	CHECK_FALSE(profiling::ranked_output_path("trace.cali", 4, 4).has_value());
}

TEST_CASE("Sequenced profile scheduler counters remain explicitly unavailable",
          "[unit][qsp][profiling][caliper][counters]") {
	auto const before = profiling::capture_scheduler_totals(false);
	auto const window = profiling::close_scheduler_window(before, false);
	CHECK_FALSE(before.available());
	CHECK_FALSE(window.after.available());
	CHECK_FALSE(window.delta.available());
}

TEST_CASE("Inactive Caliper observer is floating-environment neutral",
          "[unit][qsp][profiling][caliper][fenv]") {
	auto observer = profiling::CaliperObserver{};
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	observer(graph::GraphEvent{
			.kind = graph::GraphEventKind::task_start,
			.graph_id = graph::GraphId{7},
			.subject = graph::NodeId{.stage = graph::StageId::norm, .index = 2},
			.semantic = graph::SemanticNode::norm_batch,
			.correlation_id = 11,
	});
	CHECK(std::fegetround() == FE_DOWNWARD);
	REQUIRE(std::fesetround(FE_TONEAREST) == 0);
}

TEST_CASE("Caliper configuration is admitted before replacing its output",
          "[unit][qsp][profiling][caliper][artifact]") {
	auto temporary =
			test::support::TempDirectory::create("qsp-caliper-admission");
	REQUIRE(temporary.has_value());
	auto output = temporary->child("profile.cali");
	REQUIRE(output.has_value());
	{
		auto sentinel = std::ofstream{*output, std::ios::binary};
		REQUIRE(sentinel.is_open());
		sentinel << "existing-profile";
	}

	auto session = profiling::ProfileSession::start(profiling::ProfileRequest{
			.configuration = "not-a-caliper-configuration",
			.output = *output,
			.build_id = "test-build",
			.run_id = "test-run",
			.case_id = "invalid-configuration",
			.scope = "qsp",
			.backend = "sequenced",
			.attempt = "initial",
			.requested_workers = std::size_t{1},
			.effective_workers = 1,
			.scheduler_policy = "inline-deferred",
			.scheduler_pool = "inline",
	});
	CHECK_FALSE(session.has_value());

	auto existing = std::ifstream{*output, std::ios::binary};
	REQUIRE(existing.is_open());
	auto const content =
			std::string{std::istreambuf_iterator<char>{existing}, {}};
	CHECK(content == "existing-profile");
}

TEST_CASE("Configuration-provided Caliper output is ranked after resolution",
          "[unit][qsp][profiling][caliper][artifact][mpi]") {
	auto temporary =
			test::support::TempDirectory::create("qsp-caliper-ranked-configuration");
	REQUIRE(temporary.has_value());
	auto fallback = temporary->child("fallback.cali");
	auto configured = temporary->child("configured.cali");
	REQUIRE(fallback.has_value());
	REQUIRE(configured.has_value());
	auto expected = profiling::ranked_output_path(*configured, 2, 4);
	REQUIRE(expected.has_value());

	auto started = profiling::ProfileSession::start(profiling::ProfileRequest{
			.configuration = "event-trace(outdir=" + temporary->root().string() +
			                 ",output=configured.cali)",
			.output = *fallback,
			.build_id = "test-build",
			.run_id = "test-run",
			.case_id = "ranked-configured-output",
			.scope = "qsp",
			.backend = "sequenced",
			.attempt = "initial",
			.requested_workers = std::size_t{1},
			.effective_workers = 1,
			.mpi_rank = 2,
			.mpi_size = 4,
			.scheduler_policy = "inline-deferred",
			.scheduler_pool = "inline",
	});
	REQUIRE(started.has_value());
	auto session = std::move(*started);
	CHECK(session.output_path() == *expected);

	auto artifact = session.finish(profiling::close_scheduler_window({}, false));
	REQUIRE(artifact.has_value());
	CHECK(artifact->path == *expected);
	CHECK_FALSE(std::filesystem::exists(*configured));
}

TEST_CASE("Caliper point events produce a reproducible neutral artifact",
          "[unit][qsp][profiling][caliper][artifact][fenv]") {
	auto temporary = test::support::TempDirectory::create("qsp-caliper-artifact");
	REQUIRE(temporary.has_value());
	auto output = temporary->child("profile.cali");
	REQUIRE(output.has_value());

	auto const original_rounding = std::fegetround();
	auto restore_rounding = boost::scope::scope_exit{[original_rounding] {
		static_cast<void>(std::fesetround(original_rounding));
	}};
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	auto started = profiling::ProfileSession::start(profiling::ProfileRequest{
			.configuration = "event-trace",
			.output = *output,
			.build_id = "test-build",
			.run_id = "test-run",
			.case_id = "point-event",
			.scope = "qsp",
			.backend = "sequenced",
			.attempt = "initial",
			.requested_workers = std::size_t{1},
			.effective_workers = 1,
			.scheduler_policy = "inline-deferred",
			.scheduler_pool = "inline",
	});
	REQUIRE(started.has_value());
	CHECK(std::fegetround() == FE_DOWNWARD);

	auto session = std::move(*started);
	auto observer = session.observer();
	observer(graph::GraphEvent{
			.kind = graph::GraphEventKind::task_finish,
			.graph_id = graph::GraphId{7},
			.subject = graph::NodeId{.stage = graph::StageId::norm, .index = 2},
			.semantic = graph::SemanticNode::norm_batch,
			.outcome = graph::GraphEventOutcome::success,
			.correlation_id = 11,
			.root = graph::RootDescriptor{.domain = 3, .instance = 5, .attempt = 1},
			.requested_workers = 1,
			.effective_workers = 1,
			.executor_kind = graph::ExecutorKind::sequenced,
			.scheduler_kind = graph::SchedulerKind::inline_deferred,
			.logical_work = 17,
			.resource_bytes = 64,
			.has_logical_work = true,
			.has_resource_bytes = true,
	});
	CHECK(std::fegetround() == FE_DOWNWARD);

	auto const scheduler = profiling::SchedulerWindow{
			.before =
					{
							.executed_threads = 101,
							.executed_thread_phases = 202,
							.stolen_from_pending = 3,
							.stolen_from_staged = 4,
							.stolen_to_pending = 5,
							.stolen_to_staged = 6,
					},
			.after =
					{
							.executed_threads = 111,
							.executed_thread_phases = 222,
							.stolen_from_pending = 6,
							.stolen_from_staged = 8,
							.stolen_to_pending = 10,
							.stolen_to_staged = 12,
					},
			.delta =
					{
							.executed_threads = 10,
							.executed_thread_phases = 20,
							.stolen_from_pending = 3,
							.stolen_from_staged = 4,
							.stolen_to_pending = 5,
							.stolen_to_staged = 6,
					},
	};
	auto artifact = session.finish(scheduler);
	REQUIRE(artifact.has_value());
	CHECK(std::fegetround() == FE_DOWNWARD);
	CHECK(artifact->path == *output);
	CHECK(artifact->bytes > 0);
	CHECK(artifact->sha256.size() == 64);
	CHECK(artifact->request.case_id == "point-event");
	CHECK(artifact->request.effective_workers == 1);
	CHECK(artifact->scheduler == scheduler);
	CHECK(artifact->scheduler_counter_source ==
	      "hpx.node_local_thread_manager.cumulative_totals");
	CHECK(artifact->scheduler_counter_window ==
	      "complete_joined_qsp_graph_or_retry_body");
	CHECK_FALSE(artifact->hpx_version.empty());
	CHECK_FALSE(artifact->caliper_version.empty());
}

}  // namespace
