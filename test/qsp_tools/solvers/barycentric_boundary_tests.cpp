#include <qsp_approximation_barycentric.hpp>
#include <qsp_executor.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <cfenv>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;

namespace {
template <typename Executor>
void check_boundaries(Executor const& executor) {
	auto calls = std::size_t{};
	auto target = [&](double x) { ++calls; return std::cos(x); };
	auto method = app::BarycentricRemez<double>{};
	auto request = app::FixedDegreeRequest<double>::create({.degree = 1});
	REQUIRE(request);
	auto plan = method.resource_plan(*request, 1);
	REQUIRE(plan);
	for (auto resource : {app::Resource::logical_work, app::Resource::modeled_bytes}) {
		auto limited = method;
		if (resource == app::Resource::logical_work) limited.options.max_work = plan->work_units - 1;
		else limited.options.max_workspace_bytes = plan->peak_bytes - 1;
		auto denied = app::approximate(executor, limited, target, *request);
		REQUIRE_FALSE(denied);
		CHECK(denied.error().code == app::FailureCode::resource_limit);
		REQUIRE(denied.error().exhausted);
		CHECK(denied.error().exhausted->resource == resource);
		CHECK(calls == 0);
	}
	for (auto parity : {app::ParityRequirement::even, app::ParityRequirement::odd}) {
		auto unsupported = app::FixedDegreeRequest<double>::create({.degree = 1, .parity = parity});
		REQUIRE(unsupported);
		auto denied = app::approximate(executor, method, target, *unsupported);
		REQUIRE_FALSE(denied);
		CHECK(denied.error().code == app::FailureCode::unsupported_request);
		CHECK(calls == 0);
	}
	for (auto intervals : {std::vector{qsp_tools::critical_point::interval_t<double>{-1, -0.5},
	                                 qsp_tools::critical_point::interval_t<double>{0.5, 1}},
	                       std::vector{qsp_tools::critical_point::interval_t<double>{-0.5, 0.5}}}) {
		auto unsupported = app::FixedDegreeRequest<double>::create({.degree = 1, .fitting_set = intervals});
		REQUIRE(unsupported);
		auto denied = app::approximate(executor, method, target, *unsupported);
		REQUIRE_FALSE(denied);
		CHECK(denied.error().code == app::FailureCode::unsupported_request);
		CHECK(calls == 0);
	}
	auto invalid = method;
	invalid.options.initial_references = {-1, 0.5, 0.5, 1};
	auto degree_two = app::FixedDegreeRequest<double>::create({.degree = 2});
	REQUIRE(degree_two);
	auto denied = app::approximate(executor, invalid, target, *degree_two);
	REQUIRE_FALSE(denied);
	CHECK(denied.error().code == app::FailureCode::invalid_request);
	CHECK(calls == 0);
	invalid = method;
	invalid.options.sampling_nodes = 2;
	denied = app::approximate(executor, invalid, target, *request);
	REQUIRE_FALSE(denied);
	CHECK(denied.error().code == app::FailureCode::nonconvergence);
	CHECK(calls == 0);
	invalid.options.sampling_nodes = std::numeric_limits<std::size_t>::max();
	denied = app::approximate(executor, invalid, target, *request);
	REQUIRE_FALSE(denied);
	CHECK(denied.error().code == app::FailureCode::resource_overflow);
	CHECK(calls == 0);
	for (auto references : {std::vector{-1.0, 0.0, 1e-200, 2e-200, 1.0},
	                        std::vector{-1.0, 0.0, 1e-40, 1.0}}) {
		auto ill_conditioned = method;
		ill_conditioned.options.initial_references = references;
		auto fixed = app::FixedDegreeRequest<double>::create({.degree = static_cast<int>(references.size()) - 2});
		REQUIRE(fixed);
		denied = app::approximate(executor, ill_conditioned, target, *fixed);
		REQUIRE_FALSE(denied);
		CHECK(denied.error().code == app::FailureCode::construction_failure);
	}
	auto baseline = app::approximate(executor, method, target, *request);
	REQUIRE(baseline);
	struct RestoreRounding { int mode{std::fegetround()}; ~RestoreRounding() { std::fesetround(mode); } } restore;
	// Capture after runtime startup. This executor uses the sole HPX worker,
	// or the calling thread for sequenced execution.
	struct RestoreWorkerRounding final {
		Executor executor;
		int original;
		~RestoreWorkerRounding() {
			hpx::dataflow(executor, [mode = original] {
				static_cast<void>(std::fesetround(mode));
			}).get();
		}
	} restore_worker{executor,
	    hpx::dataflow(executor, [] { return std::fegetround(); }).get()};
	for (int mode : {FE_UPWARD, FE_DOWNWARD}) {
		REQUIRE(std::fesetround(mode) == 0);
		REQUIRE(hpx::dataflow(executor, [mode] { return std::fesetround(mode); }).get() == 0);
		// Establish that the scheduler preserves the requested worker mode
		// before attributing later restoration failures to construction.
		REQUIRE(hpx::dataflow(executor, [] { return std::fegetround(); }).get() == mode);
		auto observed_calls = std::size_t{};
		auto all_nearest = true;
		auto observe_rounding = [&] {
			++observed_calls;
			all_nearest = all_nearest && std::fegetround() == FE_TONEAREST;
		};
		auto check_restored = [&] {
			CHECK(std::fegetround() == mode);
			CHECK(hpx::dataflow(executor, [] { return std::fegetround(); }).get() == mode);
			CHECK(observed_calls > 0);
			CHECK(all_nearest);
			observed_calls = 0;
			all_nearest = true;
		};
		auto changed = app::approximate(executor, method, [&](double x) {
			observe_rounding();
			return target(x);
		}, *request);
		check_restored();
		REQUIRE(changed);
		CHECK((changed->coefficients().array() == baseline->coefficients().array()).all());

		auto nonfinite = app::approximate(executor, method, [&](double) {
			observe_rounding();
			return std::numeric_limits<double>::infinity();
		}, *request);
		check_restored();
		REQUIRE_FALSE(nonfinite);
		CHECK(nonfinite.error().code == app::FailureCode::construction_failure);
		auto throwing = app::approximate(executor, method, [&](double) -> double {
			observe_rounding();
			throw std::runtime_error("test target");
		}, *request);
		check_restored();
		REQUIRE_FALSE(throwing);
		CHECK(throwing.error().code == app::FailureCode::construction_failure);
	}
}

template <typename Executor>
void check_search(Executor const& executor) {
	auto method = app::BarycentricRemez<double>{};
	auto options = app::ToleranceOptions<double>{};
	options.construction = {.degree = 0, .normalization = 2};
	options.criterion = {.tolerance = 1e-12, .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 17};
	options.limits.max_degree = 2;
	options.degree_step = 2;
	options.retention = app::CandidateRetention::last_and_best;
	options.retain_history = true;
	auto request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto result = app::approximate_tolerance(executor, std::tuple{method},
	    [](double x) { return x*x; }, *request);
	REQUIRE(result.result);
	CHECK_FALSE(result.failure);
	CHECK(result.attempts == 2);
	CHECK(result.history.size() == 2);
	auto const& accepted = std::get<app::ChebyshevApproximation<double>>(*result.result);
	CHECK(std::abs(accepted.coefficients()[0] - 0.25) < 1e-12);
	CHECK(std::abs(accepted.coefficients()[2] - 0.25) < 1e-12);
	options.limits.max_resident_bytes = result.planned_peak_bytes - 1;
	request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto capped = app::approximate_tolerance(executor, std::tuple{method},
	    [](double x) { return x*x; }, *request);
	REQUIRE(capped.failure);
	CHECK(capped.failure->code == app::FailureCode::resource_limit);
	CHECK(capped.attempts == 1);
	REQUIRE(capped.last);
	REQUIRE(capped.best);
	CHECK(std::get<app::ChebyshevApproximation<double>>(*capped.last).requested_degree() == 0);
	CHECK(capped.history.size() == 1);

	auto limited = method;
	limited.options.max_iterations = 1;
	limited.options.initial_references = {-1, 0, 1};
	options.construction = {.degree = 1, .normalization = 2, .strict_slack = 0.0625};
	options.criterion.tolerance = 0.03;
	options.limits = {.max_degree = 1};
	request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto retry = app::approximate_tolerance(executor, std::tuple{limited, method},
	    [](double x) { return std::sin(x); }, *request);
	REQUIRE(retry.result);
	CHECK_FALSE(retry.failure);
	CHECK(retry.stage_count == 2);
	CHECK(retry.attempts == 2);
	REQUIRE(retry.outcomes[0].failure);
	CHECK(retry.outcomes[0].failure->code == app::FailureCode::nonconvergence);
	CHECK(retry.outcomes[1].accepted);
	CHECK(retry.history.size() == 1);
	options.limits.max_work = retry.charged_work - 1;
	request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto denied = app::approximate_tolerance(executor, std::tuple{limited, method},
	    [](double x) { return std::sin(x); }, *request);
	REQUIRE(denied.failure);
	CHECK(denied.failure->code == app::FailureCode::resource_limit);
	CHECK(denied.attempts == 1);
	REQUIRE(denied.last);
	CHECK_FALSE(denied.best);
	CHECK(denied.history.empty());
}
}  // namespace

TEST_CASE("Barycentric public boundaries preserve resource and numerical classifications",
          "[unit][barycentric][installed_barycentric][barycentric_boundaries]") {
	check_boundaries(execution::SequencedExecutor{});
	check_search(execution::SequencedExecutor{});
	auto runtime = hpx::manage_runtime{};
	auto parameters = hpx::init_params{};
	parameters.mode = hpx::runtime_mode::local;
	parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
	parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
	REQUIRE(runtime.start(0, nullptr, parameters));
	struct StopRuntime { hpx::manage_runtime& runtime; ~StopRuntime() { static_cast<void>(runtime.stop()); } } stop{runtime};
	auto executor = hpx::run_as_hpx_thread([] {
		return execution::make_scheduled_executor(hpx::resource::get_thread_pool("default"));
	});
	check_boundaries(executor);
	check_search(executor);
}
