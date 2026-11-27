#include <catch2/catch_test_macros.hpp>

#if __has_include(<qsp_approximation_interpolation.hpp>)
#include <qsp_approximation_interpolation.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;
namespace solvers = qsp_tools::solvers;

namespace {
template <typename Executor>
void check_synthesis(Executor executor) {
	auto fixed = app::FixedDegreeRequest<double>::create(
			{.degree = 1, .required_contractivity_margin = 0.0625,
			 .parity = app::ParityRequirement::odd});
	REQUIRE(fixed);
	auto source = app::approximate(executor,
		app::FftChebyshev<app::InterpolationGrid::extrema, double>{},
		[](double x) { return 0.25 * x; }, *fixed);
	REQUIRE(source);
	auto request = solvers::make_approximation_phase_request(*source);
	REQUIRE(request);
	CHECK(&request->polynomial() == &source->polynomial());
	auto admitted = solvers::admit_qsp(executor, std::move(*request));
	REQUIRE(admitted);
	auto reuse = solvers::make_admitted_phase_request(*admitted);
	REQUIRE(reuse);
	auto synthesized = solvers::run_qsp(executor, std::move(*reuse));
	REQUIRE(synthesized);
	REQUIRE(synthesized->numerical);
	CHECK_FALSE(synthesized->numerical->phases.values().empty());
	CHECK_FALSE(source->error().uniform_upper_bound);

	auto options = solvers::ApproximationSynthesisOptions<double>{};
	options.retain_approximation_on_failure = true;
	options.pipeline.nlft.max_resident_bytes = 1;
	auto failed = solvers::run_approximation_qsp(executor, *source, options);
	REQUIRE_FALSE(failed.synthesis);
	REQUIRE(failed.approximation);
	CHECK(&failed.approximation->polynomial() == &source->polynomial());
	auto const* failure = std::get_if<solvers::PipelineFailure<double>>(
		&failed.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->location().stage == solvers::PipelineStage::inverse_nlft);

	// Construction succeeds even when its actual polynomial cannot be admitted.
	auto noncontractive = app::approximate(executor,
		app::FftChebyshev<app::InterpolationGrid::roots, double>{},
		[](double x) { return 2 * x; }, *fixed);
	REQUIRE(noncontractive);
	auto rejected = solvers::run_approximation_qsp(executor, *noncontractive,
	                                              options);
	REQUIRE_FALSE(rejected.synthesis);
	REQUIRE(rejected.approximation);
	failure = std::get_if<solvers::PipelineFailure<double>>(
		&rejected.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->code() == solvers::PipelineFailureCode::non_contractive_target);
	CHECK(&rejected.approximation->polynomial() == &noncontractive->polynomial());
}
}  // namespace

TEST_CASE("Interpolation composition admits the actual polynomial and retains completed output",
          "[unit][interpolation][installed_interpolation][interpolation_synthesis]") {
	check_synthesis(execution::SequencedExecutor{});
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
	check_synthesis(executor);
}
#else
TEST_CASE("Interpolation composition admits the actual polynomial and retains completed output",
          "[unit][interpolation][installed_interpolation][interpolation_synthesis]") {
	FAIL("The supported qsp_approximation_interpolation.hpp header is absent");
}
#endif
