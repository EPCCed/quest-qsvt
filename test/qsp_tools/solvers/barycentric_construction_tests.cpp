#include <qsp_approximation_barycentric.hpp>
#include <qsp_executor.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <cmath>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;

namespace {
template <typename Executor>
void check_linear_sine(Executor const& executor) {
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 1, .normalization = 2, .strict_slack = 0.0625});
	REQUIRE(request);
	auto method = app::BarycentricRemez<double>{};
	method.options.initial_references = {-1, 0, 1};
	auto result = app::approximate(
			executor, method, [](double x) { return std::sin(x); }, *request);
	REQUIRE(result);
	REQUIRE(result->coefficients().size() == 2);
	CHECK(std::abs(result->coefficients()[0]) < 1e-10);
	// Independent equioscillation solution: cos(a)=c and
	// sin(a)-a*c=c-sin(1), 0<a<1. See barycentric-output-oracles.wl.
	CHECK(std::abs(result->coefficients()[1] -
	               0.46875 * 0.88060405438812856099111530564484889) < 1e-10);
	CHECK(result->method() == "barycentric_remez");
	CHECK(result->producing_precision() == app::ScalarPrecision::of<double>());
	CHECK(result->output_scale() == 0.46875);
	REQUIRE(result->error().sampled_maximum);
	CHECK(result->error().sampled_maximum->samples > 0);
	CHECK(std::abs(result->error().sampled_maximum->value -
	               0.46875 * 0.03913306958023205433861298401454989) < 1e-7);
	CHECK_FALSE(result->error().uniform_upper_bound);
	CHECK_FALSE(result->error().minimax_gap);
	CHECK_FALSE(result->minimax_proof_kind());
}
}  // namespace

TEST_CASE("Installed barycentric exchange constructs the linear sine minimax candidate",
          "[unit][barycentric][installed_barycentric][barycentric_first]") {
	check_linear_sine(execution::SequencedExecutor{});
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
	check_linear_sine(executor);
}
