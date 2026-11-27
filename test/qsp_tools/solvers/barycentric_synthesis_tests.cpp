#include <qsp_approximation_barycentric.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <cmath>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;
namespace solvers = qsp_tools::solvers;

namespace {
template <typename Executor>
void check_synthesis(Executor const& executor) {
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 1, .required_contractivity_margin = 0.0625});
	REQUIRE(request);
	auto method = app::BarycentricRemez<double>{};
	auto target = [](double x) { return 0.25*x; };
	auto source = app::approximate(executor, method, target, *request);
	REQUIRE(source);
	auto phase_request = solvers::make_approximation_phase_request(*source);
	REQUIRE(phase_request);
	CHECK(&phase_request->polynomial() == &source->polynomial());
	auto admitted = solvers::admit_qsp(executor, std::move(*phase_request));
	REQUIRE(admitted);
	auto reuse_options = solvers::PipelineOptions<double>{};
	reuse_options.required_contractivity_margin = 0.0625;
	reuse_options.norm.max_workspace_bytes = 1;
	reuse_options.norm.max_work = 1;
	auto reuse = solvers::make_admitted_phase_request(*admitted, reuse_options);
	REQUIRE(reuse);
	auto synthesized = solvers::run_qsp(executor, std::move(*reuse));
	REQUIRE(synthesized);
	REQUIRE(synthesized->numerical);
	CHECK_FALSE(synthesized->numerical->phases.values().empty());
	auto direct = solvers::run_function_qsp(executor, method, target, *request);
	REQUIRE(direct.synthesis);
	REQUIRE(direct.approximation);
	CHECK_FALSE(direct.approximation->error().uniform_upper_bound);
	CHECK_FALSE(direct.synthesis->analysis.phase_certificate);

	auto analysis_options = solvers::ApproximationSynthesisOptions<double>{};
	analysis_options.pipeline.analysis.phase_certificate = true;
	analysis_options.pipeline.analysis.max_owned_bytes = 0;
	auto analysis_limited = solvers::run_approximation_qsp(executor, *source, analysis_options);
	REQUIRE(analysis_limited.synthesis);
	REQUIRE(analysis_limited.synthesis->numerical);
	REQUIRE(analysis_limited.approximation);
	REQUIRE(analysis_limited.synthesis->analysis.phase_certificate);
	CHECK_FALSE(analysis_limited.synthesis->analysis.phase_certificate->has_value());

	auto options = solvers::ApproximationSynthesisOptions<double>{};
	options.retain_approximation_on_failure = true;
	options.pipeline.nlft.max_resident_bytes = 1;
	auto later_failure = solvers::run_approximation_qsp(executor, *source, options);
	REQUIRE_FALSE(later_failure.synthesis);
	REQUIRE(later_failure.approximation);
	CHECK(&later_failure.approximation->polynomial() == &source->polynomial());
	auto const* failure = std::get_if<solvers::PipelineFailure<double>>(&later_failure.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->location().stage == solvers::PipelineStage::inverse_nlft);

	// Construction has no authority to admit a noncontractive actual target.
	auto noncontractive = app::approximate(executor, method,
	    [](double x) { return 2*x; }, *request);
	REQUIRE(noncontractive);
	options.pipeline.nlft.max_resident_bytes = std::size_t{1} << 30U;
	auto denied = solvers::run_approximation_qsp(executor, *noncontractive, options);
	REQUIRE_FALSE(denied.synthesis);
	REQUIRE(denied.approximation);
	failure = std::get_if<solvers::PipelineFailure<double>>(&denied.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->code() == solvers::PipelineFailureCode::non_contractive_target);

	// Unrestricted fitting also supports mixed parity. The control route uses
	// the documented analytic interpretation of these Chebyshev coefficients.
	auto mixed = app::approximate(executor, method,
	    [](double x) { return 0.125 + 0.125*x; }, *request);
	REQUIRE(mixed);
	auto controls = solvers::make_polynomial_control_request(mixed->polynomial());
	REQUIRE(controls);
	auto generalized = solvers::run_qsp(executor, std::move(*controls));
	REQUIRE(generalized);
	REQUIRE(generalized->numerical);

	auto limited = method;
	limited.options.max_iterations = 1;
	limited.options.initial_references = {-1, 0, 1};
	auto sine = [](double x) { return 0.46875*std::sin(x); };
	auto incomplete = solvers::run_function_qsp(executor, limited, sine, *request, options);
	REQUIRE_FALSE(incomplete.synthesis);
	REQUIRE(incomplete.approximation);
	auto const* construction_failure = std::get_if<app::Failure>(&incomplete.synthesis.error());
	REQUIRE(construction_failure);
	CHECK(construction_failure->code == app::FailureCode::nonconvergence);
	REQUIRE(incomplete.approximation->completion_failure());
	// Explicit reuse admits the actual saved polynomial normally; the failed
	// residual-spread stopping test is not a contractivity veto or a proof.
	auto resubmitted = solvers::run_approximation_qsp(executor, *incomplete.approximation);
	REQUIRE(resubmitted.synthesis);
	REQUIRE(resubmitted.approximation);
	CHECK(&resubmitted.approximation->polynomial() == &incomplete.approximation->polynomial());
	options.retain_approximation_on_failure = false;
	auto omitted = solvers::run_function_qsp(executor, limited, sine, *request, options);
	REQUIRE_FALSE(omitted.synthesis);
	CHECK_FALSE(omitted.approximation);
	options.retain_approximation_on_failure = true;
	options.max_retained_approximation_bytes = 1;
	auto calls = std::size_t{};
	auto preflight = solvers::run_function_qsp(executor, limited,
	    [&](double x) { ++calls; return sine(x); }, *request, options);
	REQUIRE_FALSE(preflight.synthesis);
	CHECK_FALSE(preflight.approximation);
	CHECK(calls == 0);
}
}  // namespace

TEST_CASE("Barycentric composition admits actual targets and preserves completed artifacts",
          "[unit][barycentric][installed_barycentric][barycentric_synthesis]") {
	check_synthesis(execution::SequencedExecutor{});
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
	check_synthesis(executor);
}
