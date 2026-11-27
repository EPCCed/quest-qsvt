#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <CLI/CLI.hpp>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <glaze/glaze.hpp>
#include <iterator>
#include <stdexcept>
#include "native_dispatch.hpp"
#include "native_normalization.hpp"

namespace bench = test::approximation_bench;
namespace {
struct BuildDescription {
	std::string schema_version{"1.0.0"}, compiler{__VERSION__};
	std::string source_commit{QUEST_QSVT_APPROXIMATION_SOURCE_COMMIT},
			source_tree{QUEST_QSVT_APPROXIMATION_SOURCE_TREE},
			source_directory{QUEST_QSVT_APPROXIMATION_SOURCE_DIRECTORY},
			build_directory{QUEST_QSVT_APPROXIMATION_BUILD_DIRECTORY};
	std::string identity_scope{"configure_time_source_identity"};
	bool source_clean_at_configure{QUEST_QSVT_APPROXIMATION_SOURCE_CLEAN};
	std::string hpx{QUEST_QSVT_BENCH_HPX_VERSION},
			fft_backend{QUEST_QSVT_BENCH_FFT_BACKEND};
	std::string numerical_scope{
			"normalized_materialization_admission_reused_solve"};
	bool independent_accuracy_in_process{false};
};
auto write_result(std::filesystem::path const& path, bench::Row const& row)
		-> void {
	auto text = glz::write<glz::opts{.skip_null_members = false}>(row);
	if (!text)
		throw std::runtime_error{"cannot serialize numerical record"};
	auto out = std::ofstream{path};
	out << *text << '\n';
	if (!out)
		throw std::runtime_error{"cannot write numerical record"};
}
auto validate(bench::Request const& input) -> void {
	if (input.schema_version != "1.0.0" || input.case_id.empty() ||
	    input.request_sha256.size() != 64 ||
	    (input.route != "phases" && input.route != "controls") ||
	    (input.method != "frozen_chebyshev_fixture" &&
	     input.method != "certified_remez" &&
	     input.method != "rule_gaussian_sign" &&
	     input.method != "rule_gaussian_window" && input.method != "erf_sign" &&
	     input.method != "erf_window" && input.method != "lin_tong_isolated" &&
	     input.method != "jacobi_anger_fixed" &&
	     input.method != "jacobi_anger_factorial" &&
	     input.method != "jacobi_anger_kapteyn" &&
	     input.method != "interpolation_extrema_fft" &&
	     input.method != "interpolation_roots_fft" &&
	     input.method != "constrained_lp" &&
	     input.method != "sunderhauf_reciprocal" && input.method != "windowed_inverse" &&
	     input.method != "constrained_exchange" &&
	     input.method != "barycentric_remez") ||
	    (input.mode != "timing" && input.mode != "rss_case" &&
	     input.mode != "rss_control" && input.mode != "profile") ||
	    input.samples == 0 || input.samples > 1000 || input.warmups > 1000 ||
	    !bench::normalization_consistent(input) || input.degree < 0 ||
	    input.max_coefficients == 0 || input.max_workspace_bytes == 0 ||
	    (input.method == "frozen_chebyshev_fixture" &&
	     input.raw_coefficients.empty()) ||
	    (input.mode != "timing" && (input.samples != 1 || input.warmups != 0)))
		throw std::invalid_argument{"invalid numerical child request"};
	auto const& target = input.target_parameters;
	auto const& constructor = input.constructor_parameters;
	for (double number :
	     {target.effective_time, target.map_center, target.map_radius,
	      target.center, target.half_width, target.transition_width, target.gap,
	      constructor.smoothing, constructor.approximation_tolerance,
	      constructor.coefficient_tolerance, constructor.optimizer_tolerance,
	      constructor.conversion_tolerance, constructor.max_evaluation_condition})
		if (!std::isfinite(number))
			throw std::invalid_argument{"nonfinite constructor parameter"};
	if (target.map_radius <= 0 || target.half_width < 0 ||
	    target.transition_width < 0 || target.gap < 0 ||
	    constructor.smoothing < 0 || constructor.approximation_tolerance <= 0 ||
	    constructor.coefficient_tolerance < 0 || constructor.max_degree < 0 ||
	    constructor.degree_step <= 0 || constructor.window_degree < 0 || constructor.optimizer_tolerance <= 0 ||
	    constructor.separation_nodes < 2 ||
	    constructor.max_optimizer_iterations == 0 ||
	    constructor.conversion_tolerance <= 0 ||
	    constructor.max_evaluation_condition < 1 ||
	    (constructor.global_bound &&
	     (!std::isfinite(*constructor.global_bound) ||
	      *constructor.global_bound <= 0 || *constructor.global_bound >= 1)) ||
	    (constructor.degree_mode != "fixed" &&
	     constructor.degree_mode != "tolerance") ||
	    (constructor.resolution_policy != "sampled" &&
	     constructor.resolution_policy != "coefficient_envelope") ||
	    (constructor.degree_schedule != "additive" &&
	     constructor.degree_schedule != "doubling"))
		throw std::invalid_argument{"invalid constructor parameters"};
	auto previous_reference = std::optional<double>{};
	for (auto point : constructor.initial_references) {
		if (!std::isfinite(point) || std::abs(point) > 1 ||
		    (previous_reference && point <= *previous_reference))
			throw std::invalid_argument{"invalid reference points"};
		previous_reference = point;
	}
	for (auto const& value : input.raw_coefficients)
		static_cast<void>(bench::parse_scalar(value));
}
}  // namespace
int main(int argc, char** argv) {
	auto app = CLI::App{
			"Opt-in approximation numerical child; performs no response analysis"};
	auto input_path = std::filesystem::path{},
			 output_path = std::filesystem::path{};
	bool describe{};
	app.add_option("--input", input_path);
	app.add_option("--output", output_path);
	app.add_flag("--describe-build", describe);
	CLI11_PARSE(app, argc, argv);
	try {
		if (describe) {
			auto description = glz::write_json(BuildDescription{});
			if (!description)
				return 2;
			fmt::print("{}\n", *description);
			return 0;
		}
		if (input_path.empty() || output_path.empty())
			throw std::invalid_argument{"--input and --output required"};
		auto stream = std::ifstream{input_path};
		if (!stream)
			throw std::runtime_error{"cannot read numerical input"};
		auto text = std::string{std::istreambuf_iterator<char>{stream},
		                        std::istreambuf_iterator<char>{}};
		auto input = bench::Request{};
		if (auto error = glz::read_json(input, text); error)
			throw std::invalid_argument{glz::format_error(error, text)};
		validate(input);
		spdlog::set_level(spdlog::level::off);
		auto evidence = test::nlft_bench::ExecutorEvidence{};
		evidence.kind = input.executor;
		evidence.effective_workers = input.workers;
		if (input.executor == "hpx") {
			evidence.requested_workers = input.workers;
			evidence.hpx_version = QUEST_QSVT_BENCH_HPX_VERSION;
			evidence.scheduler = "local-priority-fifo";
			evidence.pool = "default";
		}
		auto owner = test::nlft_bench::ExecutorOwner::create(evidence);
		if (!owner)
			throw std::runtime_error{owner.error()};
		auto row = bench::metadata(input);
		if (input.mode == "rss_control") {
			row.status = "control_completed";
		} else {
			auto invoke = [&] {
				return (*owner)->visit([&](auto const& executor) {
					if (input.mode == "profile")
						return input.route == "phases"
											 ? bench::profile_phase(input, executor)
											 : bench::profile_control(input, executor);
					return input.route == "phases" ? bench::run_phase(input, executor)
					                               : bench::run_control(input, executor);
				});
			};
			std::vector<std::string> warmups, statuses;
			std::vector<std::int64_t> durations, materializations, constructions,
					admissions, solves;
			std::vector<std::string> previous_phases;
			std::vector<bench::GateText> previous_controls;
			bool identical = true;
			for (std::size_t i = 0; i < input.warmups + input.samples; ++i) {
				row = invoke();
				if (i < input.warmups)
					warmups.push_back(row.status);
				else {
					statuses.push_back(row.status);
					durations.insert(durations.end(), row.duration_samples_ns.begin(),
					                 row.duration_samples_ns.end());
					materializations.insert(
							materializations.end(),
							row.materialization_duration_samples_ns.begin(),
							row.materialization_duration_samples_ns.end());
					admissions.insert(admissions.end(),
					                  row.admission_duration_samples_ns.begin(),
					                  row.admission_duration_samples_ns.end());
					solves.insert(solves.end(), row.synthesis_duration_samples_ns.begin(),
					              row.synthesis_duration_samples_ns.end());
					if (row.construction_duration_samples_ns)
						constructions.insert(constructions.end(),
						                     row.construction_duration_samples_ns->begin(),
						                     row.construction_duration_samples_ns->end());
				}
				if (i > 0)
					identical = identical && previous_phases == row.phases &&
					            previous_controls == row.controls;
				previous_phases = row.phases;
				previous_controls = row.controls;
				if (row.status != "completed")
					break;
			}
			row.duration_samples_ns = std::move(durations);
			row.materialization_duration_samples_ns = std::move(materializations);
			row.admission_duration_samples_ns = std::move(admissions);
			row.synthesis_duration_samples_ns = std::move(solves);
			if (!constructions.empty())
				row.construction_duration_samples_ns = std::move(constructions);
			row.sample_statuses = std::move(statuses);
			row.warmup_statuses = std::move(warmups);
			row.repeated_artifacts_identical = identical;
		}
		auto stopped = (*owner)->finish();
		if (!stopped) {
			row.execution_failure =
					bench::Failure{"runtime", "executor_failure", 0, {}};
			row.status = "execution_failure";
		}
		write_result(output_path, row);
		return 0;
	} catch (std::exception const& error) {
		fmt::print(stderr, "approximation child: {}\n", error.what());
		return 2;
	}
}
