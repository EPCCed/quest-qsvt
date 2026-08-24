#include <algorithm>
#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#if defined(_OPENMP)
#include <omp.h>
#endif

#include <fmt/format.h>
#include <CLI/CLI.hpp>

#include "nlft_bench_campaign.hpp"

namespace {

using test::nlft_bench::BenchMetrics;
using test::nlft_bench::CanonicalTarget;
using test::nlft_bench::CompletionResourceEvidence;
using test::nlft_bench::CompletionState;
using test::nlft_bench::ControlReport;
using test::nlft_bench::CorpusCase;
using test::nlft_bench::InverseState;
using test::nlft_bench::PhaseReport;
using test::nlft_bench::poly_variant;
using test::nlft_bench::ResultRow;
using test::nlft_bench::RowContext;
using test::nlft_bench::scalar_type;
using test::nlft_bench::ScatteringState;
using test::nlft_bench::Scope;
using test::nlft_bench::SolverRoute;
using test::nlft_bench::StageError;

struct CliArgs {
	std::filesystem::path corpus;
	std::string corpus_record_path;
	std::optional<std::string> case_id;
	std::optional<std::string> scope;
	std::filesystem::path output{"results.jsonl"};
	std::string run_id;
	std::string implementation_id;
	std::string build_id;
	std::string implementation_commit;
	std::string binary_sha256;
	std::string provenance_sha256;
	std::string build_stamp_sha256;
	std::string expected_corpus_sha256;
	std::string executor_kind;
	std::optional<std::uint32_t> requested_workers;
	std::uint32_t effective_workers = 1;
	std::optional<std::string> scheduler;
	std::optional<std::string> pool;
	std::uint32_t warmup_count = 1;
	std::uint32_t sample_count = 5;
	std::string mode = "canonical";
	bool dry_run = false;
};

void configure_cli(CLI::App& app, CliArgs& args) {
	app.description("Reproducible schema-0.4 NLFT timing harness.");
	app.add_option("--corpus", args.corpus, "Path to the canonical corpus JSON")
			->required()
			->check(CLI::ExistingFile);
	app.add_option("--corpus-record-path", args.corpus_record_path,
	               "Exact manifest corpus.path value")
			->required();
	app.add_option("--case-id", args.case_id, "Optional single corpus case");
	app.add_option("--scope", args.scope, "Optional single scope contract")
			->check(
					CLI::IsMember({"inverse_only", "forward_only", "completion_inverse",
	                       "validated_roundtrip", "full_pipeline"}));
	app.add_option("--output", args.output, "Single timing-result JSONL path")
			->capture_default_str();
	app.add_option("--run-id", args.run_id, "Manifest run ID")->required();
	app.add_option("--implementation-id", args.implementation_id,
	               "Manifest implementation ID")
			->required();
	app.add_option("--build-id", args.build_id, "Manifest build ID")->required();
	app.add_option("--implementation-commit", args.implementation_commit,
	               "Exact clean implementation commit")
			->required();
	app.add_option("--binary-sha256", args.binary_sha256,
	               "Externally attested harness SHA-256")
			->required();
	app.add_option("--provenance-sha256", args.provenance_sha256,
	               "Canonical implementation/build/run SHA-256")
			->required();
	app.add_option("--build-stamp-sha256", args.build_stamp_sha256,
	               "Externally attested build-stamp SHA-256")
			->required();
	app.add_option("--corpus-sha256", args.expected_corpus_sha256,
	               "Expected corpus SHA-256")
			->required();
	app.add_option("--executor-kind", args.executor_kind,
	               "sequenced, openmp, or hpx executor")
			->required()
			->check(CLI::IsMember({"sequenced", "openmp", "hpx"}));
	app.add_option("--requested-workers", args.requested_workers,
	               "Requested executor workers");
	app.add_option("--effective-workers", args.effective_workers,
	               "Observed effective executor workers")
			->required();
	app.add_option("--scheduler", args.scheduler, "Executor scheduler identity");
	app.add_option("--pool", args.pool, "Executor pool identity");
	app.add_option("--warmup-count", args.warmup_count)->required();
	app.add_option("--sample-count", args.sample_count)->required();
	app.add_option("--mode", args.mode)
			->required()
			->check(CLI::IsMember({"canonical"}));
	app.add_flag("--dry-run", args.dry_run,
	             "Print selected work without producing timing rows");
}

void print_build_description() {
	auto const description = test::nlft_bench::current_build_description();
	auto const cutoffs =
			description.cutoffs
					? fmt::format(
								"{{\"nlft_coefficients\":{},\"weiss_pointwise\":{},"
								"\"weiss_residual_pairs\":{}}}",
								description.cutoffs->nlft_coefficients,
								description.cutoffs->weiss_pointwise,
								description.cutoffs->weiss_residual_pairs)
					: std::string{"null"};
	fmt::print(
			"{{\"api_generation\":\"{}\",\"build_identity_sha256\":\"{}\","
			"\"cplusplus\":{},\"cutoffs\":{},\"openmp_compiled\":{},"
			"\"project_version\":\"{}\",\"schema_version\":\"{}\","
			"\"uses_openmp\":{}}}\n",
			description.api_generation, description.build_identity_sha256,
			description.cplusplus, cutoffs,
			description.openmp_compiled ? "true" : "false",
			description.project_version, description.schema_version,
			description.uses_openmp ? "true" : "false");
}

[[nodiscard]] auto valid_hash(std::string_view value) noexcept -> bool {
	return value.size() == 64 && std::ranges::all_of(value, [](char ch) {
					 return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
				 });
}

[[nodiscard]] auto valid_commit(std::string_view value) noexcept -> bool {
	return value.size() >= 40 && value.size() <= 64 &&
	       std::ranges::all_of(value, [](char ch) {
					 return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
				 });
}

[[nodiscard]] auto openmp_available() noexcept -> bool {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return false;
#else
	return qsp_tools::detail::task_runtime::uses_openmp();
#endif
}

[[nodiscard]] auto effective_openmp_workers() noexcept -> std::uint32_t {
#if defined(_OPENMP) && !defined(QUEST_QSVT_BENCH_API_0_3)
	return static_cast<std::uint32_t>(std::max(omp_get_max_threads(), 1));
#else
	return 1;
#endif
}

[[nodiscard]] auto dynamic_openmp_enabled() noexcept -> bool {
#if defined(_OPENMP) && !defined(QUEST_QSVT_BENCH_API_0_3)
	return omp_get_dynamic() != 0;
#else
	return false;
#endif
}

[[nodiscard]] auto executor_error(CliArgs const& cli)
		-> std::optional<std::string> {
	if (cli.sample_count == 0 || cli.sample_count % 2 == 0) {
		return "sample-count must be positive and odd";
	}
	if (cli.executor_kind == "sequenced") {
		if (cli.requested_workers || cli.effective_workers != 1 || cli.scheduler ||
		    cli.pool) {
			return "sequenced executor evidence is inconsistent";
		}
		if (openmp_available()) {
			return "sequenced run cannot use an OpenMP-routed build";
		}
		return std::nullopt;
	}
	if (!cli.requested_workers ||
	    cli.effective_workers > *cli.requested_workers) {
		return "parallel executor worker evidence is inconsistent";
	}
	if (cli.executor_kind == "openmp") {
		if (!openmp_available()) {
			return "OpenMP executor requires an OpenMP-routed build";
		}
		if (dynamic_openmp_enabled()) {
			return "OMP_DYNAMIC must be FALSE";
		}
		if (effective_openmp_workers() < *cli.requested_workers) {
			return "effective OpenMP worker capacity is below the request";
		}
		if (effective_openmp_workers() != cli.effective_workers) {
			return "effective OpenMP workers disagree with run evidence";
		}
	}
	return std::nullopt;
}

struct PreparedInputs {
	std::optional<CanonicalTarget> target;
	std::optional<CompletionState> completion;
	std::vector<scalar_type> gamma;
	std::string timed_input_sha256;
};

struct Measurement {
	std::uint64_t duration_ns = 0;
	std::optional<InverseState> inverse;
	std::optional<ScatteringState> forward;
	std::variant<std::monostate, PhaseReport, ControlReport> synthesis;
	std::optional<CompletionResourceEvidence> resource_policy;
};

struct MeasurementSeries {
	std::vector<std::uint64_t> samples;
	BenchMetrics metrics;
	std::string timed_input_sha256;
	std::optional<CompletionResourceEvidence> resource_policy;
};

auto apply_resource_policy(
		ResultRow& row,
		std::optional<CompletionResourceEvidence> const& evidence) -> void {
	if (!evidence) {
		return;
	}
	row.resource_policy = {
			.policy_id = evidence->policy_id,
			.admitted = evidence->admitted,
			.logical_work = evidence->logical_work,
			.work_limit = evidence->work_limit,
			.workspace_limit_bytes = evidence->workspace_limit_bytes};
}

[[nodiscard]] auto prepare_inputs(Scope scope,
                                  poly_variant const& poly,
                                  CorpusCase const& item)
		-> std::expected<PreparedInputs, StageError> {
	auto prepared = PreparedInputs{};
	switch (scope) {
		case Scope::InverseOnly: {
			auto target = test::nlft_bench::prepare_target(poly, item.degree);
			if (!target) {
				return std::unexpected(target.error());
			}
			auto completion = test::nlft_bench::complete_target(*target);
			if (!completion) {
				return std::unexpected(completion.error());
			}
			prepared.timed_input_sha256 =
					test::nlft_bench::timed_input_identity(*completion);
			prepared.target = std::move(*target);
			prepared.completion = std::move(*completion);
			return prepared;
		}
		case Scope::ForwardOnly:
			prepared.gamma = test::nlft_bench::exact_dyadic_gamma(item.degree);
			prepared.timed_input_sha256 = test::nlft_bench::timed_input_identity(
					std::span<scalar_type const>{prepared.gamma});
			return prepared;
		case Scope::CompletionInverse:
		case Scope::ValidatedRoundtrip: {
			auto target = test::nlft_bench::prepare_target(poly, item.degree);
			if (!target) {
				return std::unexpected(target.error());
			}
			prepared.timed_input_sha256 =
					test::nlft_bench::timed_input_identity(*target);
			prepared.target = std::move(*target);
			return prepared;
		}
		case Scope::FullPipeline:
			prepared.timed_input_sha256 =
					test::nlft_bench::timed_input_identity(poly);
			return prepared;
	}
	return std::unexpected(
			test::nlft_bench::stage_error("setup", "unknown_scope"));
}

[[nodiscard]] auto execute_once(Scope scope,
                                SolverRoute route,
                                poly_variant const& poly,
                                CorpusCase const& item,
                                PreparedInputs const& prepared)
		-> std::expected<Measurement, StageError> {
	auto measurement = Measurement{};
	switch (scope) {
		case Scope::InverseOnly: {
			if (!prepared.completion) {
				return std::unexpected(
						test::nlft_bench::stage_error("setup", "inverse_pair_missing"));
			}
			auto inverse =
					test::nlft_bench::inverse_from_completion(*prepared.completion);
			if (!inverse) {
				return std::unexpected(inverse.error());
			}
			measurement.inverse = std::move(*inverse);
			measurement.resource_policy = prepared.completion->resource_policy;
			return measurement;
		}
		case Scope::ForwardOnly: {
			auto forward = test::nlft_bench::forward_from_gamma(prepared.gamma);
			if (!forward) {
				return std::unexpected(forward.error());
			}
			measurement.forward = std::move(*forward);
			return measurement;
		}
		case Scope::CompletionInverse:
		case Scope::ValidatedRoundtrip: {
			if (!prepared.target) {
				return std::unexpected(
						test::nlft_bench::stage_error("setup", "canonical_target_missing"));
			}
			auto inverse = test::nlft_bench::complete_and_inverse(*prepared.target);
			if (!inverse) {
				return std::unexpected(inverse.error());
			}
			if (scope == Scope::ValidatedRoundtrip) {
				auto forward = test::nlft_bench::forward_from_inverse(*inverse);
				if (!forward) {
					auto error = forward.error();
					error.resource_policy = inverse->resource_policy;
					return std::unexpected(std::move(error));
				}
				measurement.forward = std::move(*forward);
			}
			measurement.resource_policy = inverse->resource_policy;
			measurement.inverse = std::move(*inverse);
			return measurement;
		}
		case Scope::FullPipeline:
			if (route == SolverRoute::Phases) {
				auto phases =
						test::nlft_bench::run_phase_solver_once(poly, item.degree);
				if (!phases) {
					return std::unexpected(phases.error());
				}
				measurement.resource_policy =
						test::nlft_bench::api::reflection_resource_evidence(
								phases->reflection(),
								test::nlft_bench::api::solver_tolerance(*phases));
				measurement.synthesis.emplace<PhaseReport>(std::move(*phases));
			} else {
				auto controls = test::nlft_bench::run_solver_once(poly, item.degree);
				if (!controls) {
					return std::unexpected(controls.error());
				}
				measurement.resource_policy =
						test::nlft_bench::api::reflection_resource_evidence(
								controls->reflection(),
								test::nlft_bench::api::solver_tolerance(*controls));
				measurement.synthesis.emplace<ControlReport>(std::move(*controls));
			}
			return measurement;
	}
	return std::unexpected(
			test::nlft_bench::stage_error("setup", "unknown_scope"));
}

[[nodiscard]] auto measure_once(Scope scope,
                                SolverRoute route,
                                poly_variant const& poly,
                                CorpusCase const& item,
                                PreparedInputs const& prepared)
		-> std::expected<Measurement, StageError> {
	using clock = std::chrono::steady_clock;
	auto const start = clock::now();
	auto measurement = execute_once(scope, route, poly, item, prepared);
	auto const stop = clock::now();
	if (!measurement) {
		return std::unexpected(measurement.error());
	}
	auto const elapsed =
			std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start)
					.count();
	measurement->duration_ns =
			static_cast<std::uint64_t>(std::max<std::int64_t>(elapsed, 1));
	return std::move(*measurement);
}

[[nodiscard]] auto validate_full_pipeline(Measurement const& measurement,
                                          poly_variant const& poly)
		-> std::expected<BenchMetrics, StageError> {
	return std::visit(
			[&](auto const& report) -> std::expected<BenchMetrics, StageError> {
				using Report = std::remove_cvref_t<decltype(report)>;
				if constexpr (std::is_same_v<Report, std::monostate>) {
					return std::unexpected(test::nlft_bench::stage_error(
							"validation", "missing_solver_report"));
				} else {
					auto response = [&]() -> std::expected<double, StageError> {
						if constexpr (std::is_same_v<Report, PhaseReport>) {
							return test::nlft_bench::validate_phase_report(report, poly);
						} else {
							return test::nlft_bench::validate_control_report(report, poly);
						}
					}();
					if (!response) {
						return std::unexpected(response.error());
					}
					auto metrics = test::nlft_bench::validate_roundtrip(
							test::nlft_bench::reflection_state(report));
					if (metrics) {
						metrics->solver_response_linf = *response;
					}
					return metrics;
				}
			},
			measurement.synthesis);
}

[[nodiscard]] auto validate_measurement(Scope scope,
                                        Measurement const& measurement,
                                        PreparedInputs const& prepared,
                                        poly_variant const& poly)
		-> std::expected<BenchMetrics, StageError> {
	switch (scope) {
		case Scope::InverseOnly:
		case Scope::CompletionInverse:
			if (!measurement.inverse) {
				return std::unexpected(test::nlft_bench::stage_error(
						"validation", "inverse_result_missing"));
			}
			return test::nlft_bench::validate_roundtrip(*measurement.inverse);
		case Scope::ForwardOnly: {
			if (!measurement.forward) {
				return std::unexpected(test::nlft_bench::stage_error(
						"validation", "forward_result_missing"));
			}
			auto reference = test::nlft_bench::forward_from_gamma(prepared.gamma);
			if (!reference) {
				return std::unexpected(reference.error());
			}
			return test::nlft_bench::validate_forward_fixture(
					*reference, *measurement.forward, prepared.gamma.size());
		}
		case Scope::ValidatedRoundtrip:
			if (!measurement.inverse || !measurement.forward) {
				return std::unexpected(test::nlft_bench::stage_error(
						"validation", "validated_roundtrip_result_missing"));
			}
			return test::nlft_bench::validate_roundtrip(*measurement.inverse,
			                                            *measurement.forward);
		case Scope::FullPipeline:
			return validate_full_pipeline(measurement, poly);
	}
	return std::unexpected(
			test::nlft_bench::stage_error("validation", "unknown_scope"));
}

[[nodiscard]] auto run_measurements(Scope scope,
                                    SolverRoute route,
                                    poly_variant const& poly,
                                    CorpusCase const& item,
                                    std::uint32_t warmups,
                                    std::uint32_t sample_count)
		-> std::expected<MeasurementSeries, StageError> {
	auto prepared = prepare_inputs(scope, poly, item);
	if (!prepared) {
		return std::unexpected(prepared.error());
	}
	for ([[maybe_unused]] auto index = std::uint32_t{0}; index < warmups;
	     ++index) {
		auto warmup = measure_once(scope, route, poly, item, *prepared);
		if (!warmup) {
			return std::unexpected(warmup.error());
		}
		auto checked = validate_measurement(scope, *warmup, *prepared, poly);
		if (!checked) {
			auto error = checked.error();
			error.resource_policy = error.resource_policy ? error.resource_policy
			                                              : warmup->resource_policy;
			return std::unexpected(std::move(error));
		}
	}
	auto samples = std::vector<std::uint64_t>{};
	samples.reserve(sample_count);
	auto last_metrics = std::optional<BenchMetrics>{};
	auto last_resource_policy = std::optional<CompletionResourceEvidence>{};
	for (auto index = std::uint32_t{0}; index < sample_count; ++index) {
		auto measured = measure_once(scope, route, poly, item, *prepared);
		if (!measured) {
			return std::unexpected(measured.error());
		}
		auto checked = validate_measurement(scope, *measured, *prepared, poly);
		if (!checked) {
			auto error = checked.error();
			error.resource_policy = error.resource_policy ? error.resource_policy
			                                              : measured->resource_policy;
			return std::unexpected(std::move(error));
		}
		samples.push_back(measured->duration_ns);
		last_metrics = std::move(*checked);
		last_resource_policy = measured->resource_policy;
	}
	return MeasurementSeries{
			.samples = std::move(samples),
			.metrics = std::move(*last_metrics),
			.timed_input_sha256 = std::move(prepared->timed_input_sha256),
			.resource_policy = std::move(last_resource_policy)};
}

[[nodiscard]] auto expected_invalid_stage(Scope scope,
                                          SolverRoute route,
                                          poly_variant const& poly,
                                          CorpusCase const& item)
		-> std::optional<StageError> {
	auto prepared = prepare_inputs(scope, poly, item);
	if (!prepared) {
		return prepared.error();
	}
	auto actual = execute_once(scope, route, poly, item, *prepared);
	return actual ? std::nullopt : std::optional<StageError>{actual.error()};
}

}  // namespace

int main(int argc, char* argv[]) {
	using namespace test::nlft_bench;
	if (argc == 2 && std::string_view{argv[1]} == "--describe-build") {
		print_build_description();
		return 0;
	}
	auto cli = CliArgs{};
	auto app = CLI::App{};
	configure_cli(app, cli);
	try {
		app.parse(argc, argv);
	} catch (CLI::ParseError const& error) {
		return app.exit(error);
	}
	if (!valid_commit(cli.implementation_commit) ||
	    !valid_hash(cli.binary_sha256) || !valid_hash(cli.provenance_sha256) ||
	    !valid_hash(cli.build_stamp_sha256) ||
	    !valid_hash(cli.expected_corpus_sha256)) {
		fmt::print(stderr, "invalid commit or SHA-256 identity input\n");
		return 2;
	}
	if (auto environment = executor_error(cli)) {
		fmt::print(stderr, "{}\n", *environment);
		return 2;
	}
	auto corpus_hash = sha256_file(cli.corpus);
	if (!corpus_hash || *corpus_hash != cli.expected_corpus_sha256) {
		fmt::print(stderr, "corpus SHA-256 mismatch\n");
		return 2;
	}
	auto corpus = load_corpus(cli.corpus);
	if (!corpus) {
		fmt::print(stderr, "{}\n", corpus.error());
		return 2;
	}
	auto selected_scope = std::optional<Scope>{};
	if (cli.scope) {
		selected_scope = parse_scope(*cli.scope);
	}
	auto work =
			select_work(*corpus,
	                cli.case_id ? std::optional<std::string_view>{*cli.case_id}
	                            : std::nullopt,
	                selected_scope);
	if (!work) {
		fmt::print(stderr, "{}\n", work.error());
		return 2;
	}
	if (cli.dry_run) {
		fmt::print("case_id\tscope\tsolver_route\n");
		for (auto const& selection : *work) {
			auto const& item = corpus->cases[selection.case_index];
			fmt::print("{}\n", work_plan_line(item.case_id, selection.scope,
			                                  solver_route(item)));
		}
		return 0;
	}
	std::error_code size_error;
	auto const corpus_bytes = std::filesystem::file_size(cli.corpus, size_error);
	if (size_error) {
		fmt::print(stderr, "failed to inspect corpus: {}\n", size_error.message());
		return 2;
	}
	auto const build = current_build_description();
	auto const context = RowContext{
			.run_id = cli.run_id,
			.implementation_id = cli.implementation_id,
			.build_id = cli.build_id,
			.corpus = {.path = cli.corpus_record_path,
	               .sha256 = *corpus_hash,
	               .bytes = corpus_bytes,
	               .schema_version = corpus->schema_version,
	               .profile = corpus->campaign_profile,
	               .seed = corpus->seed},
			.provenance_sha256 = cli.provenance_sha256,
			.build_stamp_sha256 = cli.build_stamp_sha256,
			.executor = {.kind = cli.executor_kind,
	                 .requested_workers = cli.requested_workers,
	                 .effective_workers = cli.effective_workers,
	                 .scheduler = cli.scheduler,
	                 .pool = cli.pool},
			.cutoffs = build.cutoffs,
			.resource_policy = {},
			.warmup_count = cli.warmup_count,
			.sample_count = cli.sample_count,
	};
	auto has_error = false;
	for (auto const& selection : *work) {
		auto const& item = corpus->cases[selection.case_index];
		auto const route = solver_route(item);
		auto row = make_result_row(context, item, selection.scope, std::nullopt,
		                           now_utc());
		auto poly = selection.scope == Scope::FullPipeline
		                ? build_solver_polynomial(item, route)
		                : build_case_polynomial(item, "canonical");
		if (!poly) {
			finish_error(row, "input", poly.error());
			has_error = true;
		} else if (expects_admission_error(item, selection.scope, route)) {
			auto const stage =
					expected_invalid_stage(selection.scope, route, *poly, item);
			if (stage) {
				apply_resource_policy(row, stage->resource_policy);
			}
			if (!stage || finish_expected_invalid(row, *stage)) {
				if (stage) {
					finish_error(row, *stage);
				} else {
					finish_error(row, "validation", "ExpectedAdmissionErrorMissing");
				}
				has_error = true;
			}
		} else {
			auto measured = run_measurements(selection.scope, route, *poly, item,
			                                 cli.warmup_count, cli.sample_count);
			if (!measured) {
				apply_resource_policy(row, measured.error().resource_policy);
				finish_error(row, measured.error());
				has_error = true;
			} else {
				row.timed_input_sha256 = std::move(measured->timed_input_sha256);
				apply_resource_policy(row, measured->resource_policy);
				finish_success(row, std::move(measured->samples),
				               std::move(measured->metrics));
			}
		}
		auto written = append_jsonl(cli.output, row);
		if (!written) {
			fmt::print(stderr, "{}\n", written.error());
			return 2;
		}
		if (auto encoded = encode_result_row(row)) {
			fmt::print("{}\n", *encoded);
		}
	}
	return has_error ? 1 : 0;
}
