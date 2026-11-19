#include "../remez/strategy_test_support.hpp"

#include <qsp_approximation_synthesis.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <array>
#include <tuple>
#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;

namespace {
template <execution::QSPExecutor Executor>
auto check_strategy_and_submission(Executor executor)
		-> std::array<std::size_t, 4> {
	auto calls = std::array<std::size_t, 3>{};
	auto strategy = std::tuple{
			strategy_test::Constant<float, 0>{.calls = &calls, .offset = 0.125F},
			strategy_test::Constant<double, 1>{.calls = &calls, .offset = 0.25},
			strategy_test::Constant<double, 2>{.calls = &calls}};
	auto options = strategy_test::options<float>();
	options.retain_history = true;
	auto request = approximation::ToleranceRequest<float>::create(options);
	REQUIRE(request);
	auto accepted = approximation::approximate_tolerance(
			executor, strategy, strategy_test::Quarter{}, *request);
	REQUIRE(accepted.result);
	CHECK_FALSE(accepted.failure);
	CHECK(calls == std::array<std::size_t, 3>{1, 1, 1});
	CHECK(accepted.stage_count == 3);
	REQUIRE(accepted.accepted_error);
	CHECK(
			std::get<approximation::SampledMaximum<double>>(*accepted.accepted_error)
					.value == 0.0);
	auto const& stored =
			std::get<approximation::ChebyshevApproximation<double>>(*accepted.result);
	CHECK(stored.coefficients()[0] == 0.25);
	CHECK(stored.method() == "constant_third");
	CHECK(stored.producing_precision() ==
	      approximation::ScalarPrecision::of<double>());
	CHECK(stored.stored_precision() ==
	      approximation::ScalarPrecision::of<double>());
	CHECK_FALSE(stored.error().uniform_upper_bound);
	REQUIRE(accepted.history.size() == 3);
	CHECK(std::get<approximation::AttemptRecord<double>>(accepted.history[2])
	          .method == "constant_third");
	CHECK(std::get<approximation::AttemptRecord<double>>(accepted.history[2])
	          .status == approximation::AttemptStatus::accepted);

	options.limits.max_work = accepted.charged_work - 1U;
	request = approximation::ToleranceRequest<float>::create(options);
	REQUIRE(request);
	calls.fill(0);
	auto failed = approximation::approximate_tolerance(
			executor, strategy, strategy_test::Quarter{}, *request);
	CHECK_FALSE(failed.result);
	CHECK_FALSE(failed.accepted_error);
	REQUIRE(failed.failure);
	REQUIRE(failed.failure->exhausted);
	CHECK(failed.failure->exhausted->resource ==
	      approximation::Resource::logical_work);
	CHECK(failed.failure->exhausted->requested == accepted.charged_work);
	CHECK(failed.failure->exhausted->available == accepted.charged_work - 1U);
	CHECK(calls == std::array<std::size_t, 3>{1, 1, 0});
	CHECK(failed.stage_count == 3);
	CHECK(failed.attempts == 2);
	CHECK(failed.outcomes[0].method == "constant_first");
	CHECK(failed.outcomes[0].precision ==
	      approximation::ScalarPrecision::of<float>());
	CHECK(failed.outcomes[1].method == "constant_second");
	CHECK(failed.outcomes[1].precision ==
	      approximation::ScalarPrecision::of<double>());
	CHECK(failed.outcomes[2].producer_attempts == 0);
	REQUIRE(failed.last);
	REQUIRE(failed.best);
	auto const& last =
			std::get<approximation::ChebyshevApproximation<double>>(*failed.last);
	auto const& best =
			std::get<approximation::ChebyshevApproximation<float>>(*failed.best);
	CHECK(last.coefficients()[0] == 0.5);
	CHECK(last.method() == "constant_second");
	CHECK(last.stored_precision() ==
	      approximation::ScalarPrecision::of<double>());
	CHECK(best.coefficients()[0] == 0.375F);
	CHECK(best.method() == "constant_first");
	CHECK(best.stored_precision() == approximation::ScalarPrecision::of<float>());
	REQUIRE(failed.last_error);
	REQUIRE(failed.best_error);
	CHECK(std::get<approximation::SampledMaximum<double>>(*failed.last_error)
	          .value == 0.25);
	CHECK(std::get<approximation::SampledMaximum<float>>(*failed.best_error)
	          .value == 0.125F);
	REQUIRE(failed.history.size() == 2);
	CHECK(
			std::get<approximation::AttemptRecord<float>>(failed.history[0]).method ==
			"constant_first");
	CHECK(std::get<approximation::AttemptRecord<double>>(failed.history[1])
	          .method == "constant_second");

	auto synthesis = make_approximation_phase_request(last);
	REQUIRE(synthesis);
	CHECK(&synthesis->polynomial() == &last.polynomial());
	CHECK(&synthesis->source_approximation().polynomial() == &last.polynomial());
	CHECK(synthesis->options().required_contractivity_margin == 0.0625);
	auto result = run_qsp(executor, std::move(*synthesis));
	REQUIRE(result);
	auto const* phase =
			std::get_if<PhasePipelineOutcome<double>>(&result->outcome());
	REQUIRE(phase);
	CHECK_FALSE(phase->phases.values().empty());
	// Explicit synthesis cannot change the earlier fitting or budget outcome.
	CHECK_FALSE(failed.result);
	REQUIRE(failed.failure);
	CHECK(last.coefficients()[0] == 0.5);

	std::get<1>(strategy).offset = 1.75;
	auto noncontractive = approximation::approximate_tolerance(
			executor, strategy, strategy_test::Quarter{}, *request);
	CHECK_FALSE(noncontractive.result);
	REQUIRE(noncontractive.last);
	auto const& rejected_source =
			std::get<approximation::ChebyshevApproximation<double>>(
					*noncontractive.last);
	CHECK(rejected_source.coefficients()[0] == 2.0);
	auto rejected_request = make_approximation_phase_request(rejected_source);
	REQUIRE(rejected_request);
	CHECK(&rejected_request->polynomial() == &rejected_source.polynomial());
	auto rejected = run_qsp(executor, std::move(*rejected_request));
	REQUIRE_FALSE(rejected);
	CHECK(rejected.error().code() == PipelineFailureCode::non_contractive_target);
	CHECK_FALSE(noncontractive.result);
	REQUIRE(noncontractive.failure);
	return {accepted.charged_work, accepted.planned_peak_bytes,
	        failed.charged_work, failed.planned_peak_bytes};
}
}  // namespace

TEST_CASE(
		"Both executors preserve native retry decisions and retained source "
		"admission",
		"[unit][qsp_solver][approximation_strategy][strategy_retained_"
		"submission]") {
	auto const sequenced =
			check_strategy_and_submission(execution::SequencedExecutor{});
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
	auto const scheduled = check_strategy_and_submission(executor);
	CHECK(scheduled == sequenced);
}
