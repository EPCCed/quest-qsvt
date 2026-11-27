#include <qsp_approximation_barycentric.hpp>
#include <qsp_executor.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <cmath>
#include <cfenv>
#include <limits>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;

namespace {
template <typename Executor>
void check_mapping_admission(Executor const& executor) {
	auto const epsilon = std::numeric_limits<double>::epsilon();
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 1, .physical_domain = {1, 1 + 3 * epsilon}});
	REQUIRE(request);
	// These are exact binary64 values. Endpoint interpolation and the recorded
	// affine map disagree: the upper endpoint has standard coordinate 1/2.
	CHECK(request->domain_map().center() == 1 + 2 * epsilon);
	CHECK(request->domain_map().scale() == 2 * epsilon);
	CHECK(request->domain_map().standard_argument(1 + 3 * epsilon) == 0.5);
	auto method = app::BarycentricRemez<double>{};
	method.options.initial_references = {-1, -1.0 / 3, 1};
	method.options.sampling_nodes = 3;
	method.options.optimizer_tolerance = 0.26;
	struct RestoreRounding final {
		int incoming{std::fegetround()};
		~RestoreRounding() { static_cast<void>(std::fesetround(incoming)); }
	} restore;
	for (auto mode : {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD}) {
		REQUIRE(std::fesetround(mode) == 0);
		auto calls = std::size_t{};
		auto result = app::approximate(executor, method, [&](double x) {
			++calls;
			return (x - (1 + 2 * epsilon)) / (2 * epsilon);
		}, *request);
		// Admission must stop before sampling a target with a different map from
		// the immutable polynomial eventually evaluated by callers.
		CHECK_FALSE(result);
		if (!result)
			CHECK(result.error().code == app::FailureCode::unsupported_request);
		CHECK(calls == 0);
		CHECK(std::fegetround() == mode);
	}
	REQUIRE(std::fesetround(FE_TONEAREST) == 0);

	auto regular = app::FixedDegreeRequest<double>::create(
			{.degree = 1, .physical_domain = {2, 6}});
	REQUIRE(regular);
	auto accepted = app::approximate(executor, method,
			[](double x) { return (x - 4) / 2; }, *regular);
	REQUIRE(accepted);
	REQUIRE(accepted->error().sampled_maximum);
	CHECK(std::abs(accepted->coefficients()[0]) < 1e-14);
	CHECK(std::abs(accepted->coefficients()[1] - 1) < 1e-14);
	for (double physical : {2.0, 4.0, 6.0}) {
		auto const residual = std::abs(accepted->evaluate(physical) - (physical - 4) / 2);
		CHECK(residual < 1e-14);
		CHECK(residual <= accepted->error().sampled_maximum->value + 1e-14);
	}
}
}  // namespace

TEST_CASE("Barycentric rejects endpoints incompatible with its recorded affine map",
          "[unit][barycentric][barycentric_mapping][approximation_review]") {
	check_mapping_admission(execution::SequencedExecutor{});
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
	check_mapping_admission(executor);
}
