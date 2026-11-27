#include <qsp_approximation_barycentric.hpp>
#include <qsp_executor.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <cmath>
#include <tuple>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;

namespace {
template <typename Executor>
void check_iteration_retention(Executor const& executor) {
	auto method = app::BarycentricRemez<double>{};
	method.options.initial_references = {-1, 0, 1};
	method.options.max_iterations = 1;
	auto options = app::ToleranceOptions<double>{};
	options.construction = {.degree = 1, .normalization = 2, .strict_slack = 0.0625};
	// One exchange leaves a nonzero residual spread above optimizer_tolerance.
	// A loose fitting threshold cannot satisfy that numerical stopping condition.
	options.criterion = {.tolerance = 1,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 17};
	options.limits.max_degree = 1;
	options.retention = app::CandidateRetention::last_and_best;
	options.retain_history = true;
	auto request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto target = [](double x) { return std::sin(x); };
	auto fixed = app::approximate(executor, method, target, request->construction());
	REQUIRE_FALSE(fixed);
	CHECK(fixed.error().code == app::FailureCode::nonconvergence);
	auto result = app::approximate_tolerance(executor, std::tuple{method}, target, *request);
	REQUIRE(result.failure);
	CHECK(result.failure->code == app::FailureCode::nonconvergence);
	CHECK(result.attempts == 1);
	CHECK_FALSE(result.result);
	CHECK_FALSE(result.best);
	CHECK_FALSE(result.last_error);
	CHECK(result.history.empty());
	REQUIRE(result.last);
	auto const& retained = std::get<app::ChebyshevApproximation<double>>(*result.last);
	REQUIRE(retained.coefficients().size() == 2);
	CHECK(std::abs(retained.coefficients()[0]) < 1e-14);
	CHECK(std::abs(retained.coefficients()[1] - 0.46875 * std::sin(1.0)) < 1e-14);
	REQUIRE(retained.error().sampled_maximum);
	CHECK_FALSE(retained.error().uniform_upper_bound);
	CHECK_FALSE(retained.error().minimax_gap);

	options.retention = app::CandidateRetention::none;
	request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto omitted = app::approximate_tolerance(executor, std::tuple{method}, target, *request);
	REQUIRE(omitted.failure);
	CHECK_FALSE(omitted.last);
	CHECK_FALSE(omitted.best);
}
}  // namespace

TEST_CASE("Barycentric iteration exhaustion retains the complete requested candidate",
          "[unit][barycentric][installed_barycentric][barycentric_retention]") {
	check_iteration_retention(execution::SequencedExecutor{});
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
		return execution::make_scheduled_executor(hpx::resource::get_thread_pool("default"));
	});
	check_iteration_retention(executor);
}
