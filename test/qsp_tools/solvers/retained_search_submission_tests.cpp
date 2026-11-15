#include <qsp_approximation_search.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <array>
#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;

namespace {
enum class TargetShape { linear, cubic, noncontractive };

struct SubmissionTarget final {
	TargetShape shape;
	template <typename Scalar>
	auto operator()(Scalar const& x) const -> Scalar {
		switch (shape) {
			case TargetShape::linear:
				return Scalar{x / Scalar{4}};
			case TargetShape::cubic:
				return Scalar{x * x * x / Scalar{4}};
			case TargetShape::noncontractive:
				return Scalar{Scalar{2} + x * x / Scalar{4}};
		}
		return Scalar{};
	}
};

template <execution::QSPExecutor Executor>
auto check_search_and_submission(Executor executor)
		-> std::array<std::size_t, 4> {
	auto stepped_request = approximation::ToleranceRequest<double>::create(
			{.construction = {.degree = 0},
			 .criterion = {.tolerance = 1e-10},
			 .limits = {.max_degree = 3},
			 .degree_step = 2,
			 .retain_history = true});
	REQUIRE(stepped_request);
	auto stepped = approximation::approximate_tolerance(
			executor, approximation::CertifiedRemez<double>{},
			SubmissionTarget{TargetShape::linear}, *stepped_request);
	REQUIRE(stepped.result);
	CHECK_FALSE(stepped.failure);
	CHECK(stepped.attempts == 2);
	CHECK(stepped.result->requested_degree() == 2);
	REQUIRE(stepped.history.size() == 2);
	CHECK(stepped.history[0].degree == 0);
	CHECK(stepped.history[0].status ==
	      approximation::AttemptStatus::criterion_not_met);
	CHECK(stepped.history[1].degree == 2);
	CHECK(stepped.history[1].status == approximation::AttemptStatus::accepted);

	auto isolation = critical_point::RootIsolationConfig<double>::create(
			{.max_work_items = 0});
	REQUIRE(isolation);
	auto remez_options = remez::RemezOptions<double>{};
	remez_options.max_iterations = 1;
	remez_options.root_isolation = *isolation;
	auto config = remez::RemezConfig<double>::create(remez_options);
	REQUIRE(config);
	auto method = approximation::CertifiedRemez<double>{*config};
	auto search_options = approximation::ToleranceOptions<double>{
			.construction = {.degree = 1, .required_contractivity_margin = 1e-12},
			.criterion = {.tolerance = 1e-10},
			.limits = {.max_degree = 1},
			.retention = approximation::CandidateRetention::last_complete};
	auto request =
			approximation::ToleranceRequest<double>::create(search_options);
	REQUIRE(request);
	auto search = approximation::approximate_tolerance(
			executor, method, SubmissionTarget{TargetShape::cubic}, *request);
	CHECK_FALSE(search.result);
	CHECK_FALSE(search.accepted_error);
	REQUIRE(search.failure);
	REQUIRE(search.failure->exhausted);
	CHECK(search.failure->exhausted->resource == approximation::Resource::degree);
	CHECK(search.attempts == 1);
	REQUIRE(search.last);
	CHECK(search.last->optimizer_termination() ==
	      remez::RemezTermination::StationaryIsolationIncomplete);
	CHECK_FALSE(search.last->minimax_proof_kind());
	REQUIRE(search.last->error().uniform_upper_bound);
	CHECK(search.last->error().uniform_upper_bound->value >
	      search_options.criterion.tolerance);
	auto synthesis_options = PipelineOptions<double>{};
	synthesis_options.collect_fast_diagnostic = false;
	auto synthesis =
			make_approximation_phase_request(*search.last, synthesis_options);
	REQUIRE(synthesis);
	CHECK(&synthesis->polynomial() == &search.last->polynomial());
	auto result = run_qsp(executor, std::move(*synthesis));
	REQUIRE(result);
	auto const* phase =
			std::get_if<PhasePipelineOutcome<double>>(&result->outcome());
	REQUIRE(phase);
	CHECK_FALSE(phase->phases.values().empty());
	// Explicit synthesis does not retrospectively satisfy the fitting tolerance.
	CHECK_FALSE(search.result);
	REQUIRE(search.failure);

	search_options.construction.degree = 0;
	search_options.limits.max_degree = 0;
	auto noncontractive_request =
			approximation::ToleranceRequest<double>::create(search_options);
	REQUIRE(noncontractive_request);
	auto noncontractive = approximation::approximate_tolerance(
			executor, method, SubmissionTarget{TargetShape::noncontractive},
			*noncontractive_request);
	CHECK_FALSE(noncontractive.result);
	REQUIRE(noncontractive.failure);
	REQUIRE(noncontractive.last);
	auto rejected_request =
			make_approximation_phase_request(*noncontractive.last, synthesis_options);
	REQUIRE(rejected_request);
	auto rejected = run_qsp(executor, std::move(*rejected_request));
	REQUIRE_FALSE(rejected);
	CHECK(rejected.error().code() == PipelineFailureCode::non_contractive_target);
	return {stepped.charged_work, stepped.planned_peak_bytes, search.charged_work,
	        search.planned_peak_bytes};
}
}  // namespace

TEST_CASE(
		"Both executors preserve search decisions and ordinary retained-candidate "
		"admission",
		"[unit][qsp_solver][retained_submission]") {
	auto const sequenced =
			check_search_and_submission(execution::SequencedExecutor{});
	auto runtime = hpx::manage_runtime{};
	auto parameters = hpx::init_params{};
	parameters.mode = hpx::runtime_mode::local;
	parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
	parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
	REQUIRE(runtime.start(0, nullptr, parameters));
	struct StopRuntime final {
		hpx::manage_runtime& runtime;
		~StopRuntime() { static_cast<void>(runtime.stop()); }
	} stop{runtime};
	auto executor = hpx::run_as_hpx_thread([] {
		return execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	auto const scheduled = check_search_and_submission(executor);
	CHECK(scheduled == sequenced);
}
