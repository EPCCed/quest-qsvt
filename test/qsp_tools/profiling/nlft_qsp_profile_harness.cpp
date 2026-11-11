#include <config/config.hpp>
#include <config/eigen.hpp>

#include <qsp_solver.hpp>

#include <detail/qsp_pipeline_graph.hpp>

#include "qsp_caliper_profile.hpp"

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <fmt/format.h>
#include <fmt/std.h>
#include <CLI/CLI.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace {

namespace graph = qsp_tools::detail::graph_execution;
namespace profiling = qsvt::cli_driver::profiling;
namespace solvers = qsp_tools::solvers;

using Real = double;
using Result = solvers::PipelineResult<Real>;

static_assert(graph::GraphObserver<profiling::CaliperObserver>);

struct OddDyadicPolynomialTarget final {
	int degree{};

	template <typename Value>
	[[nodiscard]] auto operator()(Value const& x) const -> Value {
		// Exact dyadic coefficients keep the fixture independent of decimal
		// pre-rounding. On [-1, 1], the geometric coefficient sum is < 1/4.
		auto value = Value{Real{0}};
		auto power = x;
		auto coefficient = Real{0x1p-3};
		for (auto exponent = 1; exponent <= degree; exponent += 2) {
			value = value + Value{coefficient} * power;
			power = power * x * x;
			coefficient *= Real{0x1p-1};
		}
		return value;
	}
};

static_assert(
		qsp_tools::remez::CertifyingRemezFunction<OddDyadicPolynomialTarget, Real>);

struct CliArgs final {
	std::string configuration{"event-trace"};
	std::filesystem::path output;
	std::size_t workers{1};
	int degree{1};
	std::string run_id{"manual"};
	std::string case_id{"odd-dyadic-polynomial"};
};

void configure_cli(CLI::App& app, CliArgs& args) {
	app.description(
			"One-shot Caliper profile of the complete certified QSP "
			"function-to-phase "
			"task graph. This is not a timing benchmark.");
	app.add_option("--caliper-config", args.configuration,
	               "Caliper ConfigManager configuration")
			->required();
	app.add_option("--profile-output", args.output,
	               "Local Caliper artifact to replace")
			->required();
	app.add_option("--workers", args.workers,
	               "Concrete caller-owned HPX worker count")
			->check(CLI::PositiveNumber);
	app.add_option("--degree", args.degree,
	               "Positive odd Remez degree for the exact dyadic fixture")
			->check(CLI::PositiveNumber);
	app.add_option("--run-id", args.run_id, "Reproducible profile run identity")
			->required();
	app.add_option("--case-id", args.case_id,
	               "Reproducible profile case identity")
			->required();
}

[[nodiscard]] auto validate_cli(CliArgs const& args)
		-> std::expected<void, std::string> {
	if (args.configuration.empty()) {
		return std::unexpected("Caliper configuration must not be empty");
	}
	if (args.output.empty()) {
		return std::unexpected("profile output path must not be empty");
	}
	if (args.workers == 0) {
		return std::unexpected("worker count must be positive");
	}
	if (args.degree <= 0 || args.degree % 2 == 0) {
		return std::unexpected("Remez degree must be positive and odd");
	}
	if (args.run_id.empty() || args.case_id.empty()) {
		return std::unexpected("run and case identities must not be empty");
	}
	return {};
}

[[nodiscard]] auto pipeline_options() -> solvers::PipelineOptions<Real> {
	return solvers::PipelineOptions<Real>{};
}

[[nodiscard]] auto validate_result(Result const& result)
		-> std::expected<void, std::string> {
	if (!result) {
		auto detail = std::string{};
		if (auto const* approximation =
		        std::get_if<solvers::PipelineApproximationFailure<Real>>(
								&result.error().cause())) {
			detail = fmt::format(
					"; remez_cause={} termination={}",
					approximation->cause ? static_cast<int>(*approximation->cause) : -1,
					approximation->report
			        ? static_cast<int>(approximation->report->termination())
			        : -1);
		}
		return std::unexpected(
				fmt::format("QSP graph failed at stage {} node {} with code {}{}",
				            static_cast<unsigned>(result.error().location().stage),
				            result.error().location().index,
				            static_cast<unsigned>(result.error().code()), detail));
	}

	auto const* source =
			std::get_if<solvers::FunctionSourceEvidence<Real>>(&result->source());
	if (source == nullptr || source->approximation.termination() !=
	                             qsp_tools::remez::RemezTermination::Certified) {
		return std::unexpected("Remez approximation lacks certified evidence");
	}

	auto const& options = result->options();
	auto const& reflection = result->reflection();
	auto const completion = reflection.completion.termination();
	if (completion != qsp_tools::weiss::Termination::CertifiedResidual &&
	    completion != qsp_tools::weiss::Termination::ExactConstant) {
		return std::unexpected("Weiss completion lacks certified termination");
	}
	if (reflection.completion.residual().upper_bound() >
	    options.completion_tolerance) {
		return std::unexpected("Weiss residual exceeds the pipeline tolerance");
	}
	auto const& completion_resources = reflection.completion.resources();
	if (completion_resources.peak_grid_size() >
	        options.completion.max_grid_size ||
	    completion_resources.peak_workspace_bytes() >
	        options.completion.max_workspace_bytes ||
	    completion_resources.work() > options.completion.max_work) {
		return std::unexpected("Weiss evidence exceeds an admitted resource cap");
	}
	if (reflection.nlft.logical_work > options.nlft.max_work ||
	    reflection.nlft.known_resident_bytes > options.nlft.max_resident_bytes ||
	    !reflection.nlft.final_telemetry ||
	    reflection.nlft.final_telemetry->resident_coefficients_bytes != 0 ||
	    reflection.nlft.final_telemetry->leased_physical_bytes != 0 ||
	    reflection.nlft.final_telemetry->active_coefficient_leases != 0 ||
	    reflection.nlft.final_telemetry->active_leases != 0) {
		return std::unexpected("NLFT evidence violates its resource contract");
	}
	if (reflection.direct_certificate.reconstruction_upper_bound().value_or(
					std::numeric_limits<Real>::infinity()) >
	        options.gamma_reconstruction_tolerance ||
	    reflection.direct_certificate.response_upper_bound() >
	        options.gamma_response_tolerance) {
		return std::unexpected("reflection certificate exceeds its tolerance");
	}

	auto const* phase =
			std::get_if<solvers::PhasePipelineOutcome<Real>>(&result->outcome());
	if (phase == nullptr || phase->phases.values().empty()) {
		return std::unexpected("phase lowering did not produce a phase outcome");
	}
	if (phase->evidence.projection_upper_bound > options.projection_tolerance ||
	    phase->evidence.exported_phase_certificate.response_upper_bound() >
	        options.phase_response_tolerance ||
	    !phase->evidence.outward_total_upper_bound.has_value() ||
	    !std::isfinite(*phase->evidence.outward_total_upper_bound)) {
		return std::unexpected("phase outcome lacks bounded certified evidence");
	}
	return {};
}

template <graph::GraphExecutor Executor>
[[nodiscard]] auto run_profile(Executor executor,
                               CliArgs const& args,
                               std::string_view scheduler_policy,
                               std::string_view scheduler_pool,
                               bool scheduled)
		-> std::expected<profiling::ProfileArtifact, std::string> {
	auto options = pipeline_options();
	auto request = solvers::make_function_phase_request<Real>(
			OddDyadicPolynomialTarget{args.degree}, args.degree,
			qsp_tools::critical_point::interval_t<Real>{Real{-1}, Real{1}}, options);
	if (!request) {
		return std::unexpected(
				fmt::format("QSP request admission failed with code {}",
				            static_cast<unsigned>(request.error().code())));
	}

	auto session = profiling::ProfileSession::start(profiling::ProfileRequest{
			.configuration = args.configuration,
			.output = args.output,
			.build_id = fmt::format("{}@{}", quest_qsvt::cmake::project_version,
			                        quest_qsvt::cmake::git_sha),
			.run_id = args.run_id,
			.case_id = fmt::format("{}-degree{}", args.case_id, args.degree),
			.scope = "function-to-phase-full-pipeline",
			.backend = QUEST_QSVT_EIGEN_FFT_BACKEND_NAME,
			.attempt = "0",
			.requested_workers = args.workers,
			.effective_workers = args.workers,
			.mpi_rank = 0,
			.mpi_size = 1,
			.scheduler_policy = std::string{scheduler_policy},
			.scheduler_pool = std::string{scheduler_pool},
	});
	if (!session) {
		return std::unexpected(std::move(session.error()));
	}

	auto const scheduler_before = profiling::capture_scheduler_totals(scheduled);
	auto result = solvers::detail::submit_qsp_observed(
										executor, std::move(*request),
										graph::RootDescriptor{
												.domain = std::uint64_t{0x51535050524f46ULL},
												.attempt = 0,
										},
										args.workers, args.workers, session->observer())
	                  .get();
	auto scheduler =
			profiling::close_scheduler_window(std::move(scheduler_before), scheduled);
	auto correctness = validate_result(result);
	auto artifact = session->finish(std::move(scheduler));
	if (!artifact) {
		return std::unexpected(std::move(artifact.error()));
	}
	if (!correctness) {
		return std::unexpected(std::move(correctness.error()));
	}
	return std::move(*artifact);
}

class RuntimeOwner final {
 public:
	RuntimeOwner() = default;
	RuntimeOwner(RuntimeOwner const&) = delete;
	auto operator=(RuntimeOwner const&) -> RuntimeOwner& = delete;
	~RuntimeOwner() noexcept { static_cast<void>(finish()); }

	[[nodiscard]] auto start(std::size_t workers)
			-> std::expected<graph::ScheduledExecutor, std::string> {
		try {
			auto parameters = hpx::init_params{};
			parameters.mode = hpx::runtime_mode::local;
			parameters.cfg = {
					"hpx.os_threads=" + std::to_string(workers),
					"hpx.scheduler=local-priority-fifo",
			};
#if defined(__linux__)
			parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
			if (!runtime_.start(0, nullptr, parameters)) {
				return std::unexpected("HPX runtime failed to start");
			}
			started_ = true;
			using ScheduledStartResult =
					std::variant<graph::ScheduledExecutor, std::string>;
			auto scheduled = hpx::run_as_hpx_thread(
					[workers]() -> ScheduledStartResult {
						auto& pool = hpx::resource::get_thread_pool("default");
						if (pool.get_os_thread_count() != workers ||
						    hpx::resource::get_num_threads() != workers ||
						    hpx::get_num_worker_threads() != workers) {
							return ScheduledStartResult{
									std::in_place_type<std::string>,
									"HPX worker count disagrees with the profile request"};
						}
						return ScheduledStartResult{
								std::in_place_type<graph::ScheduledExecutor>,
								graph::make_scheduled_executor(pool)};
					});
			if (auto* error = std::get_if<std::string>(&scheduled);
			    error != nullptr) {
				return std::unexpected(std::move(*error));
			}
			return std::move(std::get<graph::ScheduledExecutor>(scheduled));
		} catch (...) {
			return std::unexpected("HPX runtime initialization failed");
		}
	}

	[[nodiscard]] auto finish() noexcept -> std::expected<void, std::string> {
		if (!started_) {
			return {};
		}
		started_ = false;
		try {
			return runtime_.stop() == 0
								 ? std::expected<void, std::string>{}
								 : std::unexpected("HPX runtime failed to stop");
		} catch (...) {
			return std::unexpected("HPX runtime shutdown failed");
		}
	}

 private:
	hpx::manage_runtime runtime_;
	bool started_{};
};

[[nodiscard]] auto execute(CliArgs const& args)
		-> std::expected<profiling::ProfileArtifact, std::string> {
	if (args.workers == 1) {
		return run_profile(hpx::execution::sequenced_executor{}, args,
		                   "inline-deferred", "inline", false);
	}

	auto runtime = RuntimeOwner{};
	auto artifact =
			[&]() -> std::expected<profiling::ProfileArtifact, std::string> {
		auto executor = runtime.start(args.workers);
		if (!executor) {
			return std::unexpected(std::move(executor.error()));
		}
		return run_profile(std::move(*executor), args, "local-priority-fifo",
		                   "default", true);
	}();
	auto stopped = runtime.finish();
	if (!stopped) {
		return std::unexpected(std::move(stopped.error()));
	}
	return artifact;
}

}  // namespace

auto main(int argc, char** argv) -> int {
	auto args = CliArgs{};
	auto app = CLI::App{"nlft_qsp_profile_harness"};
	configure_cli(app, args);
	CLI11_PARSE(app, argc, argv);

	auto valid = validate_cli(args);
	if (!valid) {
		fmt::print(stderr, "error: {}\n", valid.error());
		return 2;
	}
	auto artifact = execute(args);
	if (!artifact) {
		fmt::print(stderr, "error: {}\n", artifact.error());
		return 1;
	}
	fmt::print("profile={} bytes={} sha256={} workers={} scheduler={} pool={}\n",
	           artifact->path, artifact->bytes, artifact->sha256,
	           artifact->request.effective_workers,
	           artifact->request.scheduler_policy,
	           artifact->request.scheduler_pool);
	return 0;
}
