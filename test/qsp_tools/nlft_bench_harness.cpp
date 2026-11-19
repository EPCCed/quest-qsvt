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

#include <fmt/format.h>
#include <CLI/CLI.hpp>

#include "nlft_bench_campaign.hpp"
#include "nlft_bench_exchange.hpp"
#include "nlft_bench_executor.hpp"
#include "nlft_bench_input_bundle.hpp"
#include "nlft_bench_measurement.hpp"
#include "nlft_bench_process.hpp"

namespace {

using test::nlft_bench::BenchMetrics;
using test::nlft_bench::CanonicalTarget;
using test::nlft_bench::CompletionResourceEvidence;
using test::nlft_bench::CompletionState;
using test::nlft_bench::ControlReport;
using test::nlft_bench::Corpus;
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
	std::filesystem::path input_root;
	std::string corpus_record_path;
	std::optional<std::string> case_id;
	std::optional<std::string> scope;
	std::optional<std::filesystem::path> output;
	std::string run_id;
	std::string implementation_id;
	std::string build_id;
	std::string implementation_commit;
	std::string binary_sha256;
	std::string provenance_sha256;
	std::string build_stamp_sha256;
	std::string expected_corpus_sha256;
	std::string expected_generator_implementation_id;
	std::string expected_generator_commit;
	std::string expected_generator_tree;
	std::string expected_generator_source_inventory_sha256;
	std::string expected_generator_build_identity_sha256;
	std::string expected_generator_dependency_identity_sha256;
	std::string expected_generator_binary_sha256;
	std::string expected_generator_build_stamp_sha256;
	std::string expected_inventory_sha256;
	std::string executor_kind;
	std::optional<std::uint32_t> requested_workers;
	std::uint32_t effective_workers = 1;
	std::optional<std::string> scheduler;
	std::optional<std::string> pool;
	std::optional<std::uint32_t> warmup_count;
	std::optional<std::uint32_t> sample_count;
	std::string mode = "canonical";
	std::string measurement_kind;
	std::optional<std::string> observation_role;
	std::optional<std::filesystem::path> child_evidence_output;
	std::optional<std::string> environment_sha256;
	bool dry_run = false;
};

void configure_cli(CLI::App& app, CliArgs& args) {
	app.description("Reproducible schema-0.4 NLFT timing harness.");
	app.add_option("--corpus", args.corpus, "Path to the canonical corpus JSON")
			->required()
			->check(CLI::ExistingFile);
	app.add_option("--input-root", args.input_root,
	               "Root of the canonical common-input bundle")
			->required();
	app.add_option("--corpus-record-path", args.corpus_record_path,
	               "Exact manifest corpus.path value")
			->required();
	app.add_option("--case-id", args.case_id, "Optional single corpus case");
	app.add_option("--scope", args.scope, "Optional single scope contract")
			->check(
					CLI::IsMember({"inverse_only", "forward_only", "completion_inverse",
					               "validated_roundtrip", "full_pipeline_numerical"}));
	app.add_option("--output", args.output, "Single timing-result JSONL path");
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
	app.add_option("--input-generator-implementation-id",
	               args.expected_generator_implementation_id,
	               "Closed common-input generator implementation ID");
	app.add_option("--input-generator-commit", args.expected_generator_commit,
	               "Attested common-input generator commit");
	app.add_option("--input-generator-tree", args.expected_generator_tree,
	               "Attested common-input generator tree");
	app.add_option("--input-generator-source-inventory-sha256",
	               args.expected_generator_source_inventory_sha256,
	               "Attested common-input generator source inventory");
	app.add_option("--input-generator-build-identity-sha256",
	               args.expected_generator_build_identity_sha256,
	               "Attested common-input generator build identity");
	app.add_option("--input-generator-dependency-identity-sha256",
	               args.expected_generator_dependency_identity_sha256,
	               "Attested common-input generator dependency identity");
	app.add_option("--input-generator-binary-sha256",
	               args.expected_generator_binary_sha256,
	               "Attested common-input generator binary SHA-256");
	app.add_option("--input-generator-build-stamp-sha256",
	               args.expected_generator_build_stamp_sha256,
	               "Attested common-input generator build-stamp SHA-256");
	app.add_option("--input-inventory-sha256", args.expected_inventory_sha256,
	               "Attested complete common-input inventory SHA-256");
	app.add_option("--executor-kind", args.executor_kind,
	               "Caller-owned executor policy")
			->required()
			->check(CLI::IsMember({
#if defined(QUEST_QSVT_BENCH_API_0_3)
					"sequenced"
#else
					"sequenced", "hpx"
#endif
			}));
	app.add_option("--requested-workers", args.requested_workers,
	               "Requested executor workers");
	app.add_option("--effective-workers", args.effective_workers,
	               "Observed effective executor workers")
			->required();
	app.add_option("--scheduler", args.scheduler, "Executor scheduler identity");
	app.add_option("--pool", args.pool, "Executor pool identity");
	app.add_option("--warmup-count", args.warmup_count);
	app.add_option("--sample-count", args.sample_count);
	app.add_option("--mode", args.mode)
			->required()
			->check(CLI::IsMember({"canonical"}));
	app.add_option("--measurement-kind", args.measurement_kind,
	               "timing or one-shot RSS child mode")
			->required()
			->check(CLI::IsMember({"timing", "rss"}));
	app.add_option("--observation-role", args.observation_role,
	               "RSS observation role")
			->check(CLI::IsMember({"control", "case"}));
	app.add_option("--child-evidence-output", args.child_evidence_output,
	               "RSS child-evidence output path");
	app.add_option("--environment-sha256", args.environment_sha256,
	               "Attested sanitized child-environment identity");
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
			"\"cplusplus\":{},\"cutoffs\":{},\"fft_backend\":\"{}\","
			"\"instrumentation_kind\":\"{}\","
			"\"instrumentation_identity_sha256\":\"{}\","
			"\"allocator_identity_sha256\":\"{}\","
			"\"hpx_version\":{},"
			"\"project_version\":\"{}\",\"schema_version\":\"{}\","
			"\"executor_runtime\":\"{}\"}}\n",
			description.api_generation, description.build_identity_sha256,
			description.cplusplus, cutoffs, description.fft_backend,
			description.instrumentation_kind,
			description.instrumentation_identity_sha256,
			description.allocator_identity_sha256,
			description.hpx_version ? fmt::format("\"{}\"", *description.hpx_version)
			                        : std::string{"null"},
			description.project_version, description.schema_version,
			description.hpx_version ? "hpx" : "sequenced");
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

[[nodiscard]] auto executor_error(
		CliArgs const& cli,
		test::nlft_bench::process::MeasurementKind measurement_kind)
		-> std::optional<std::string> {
	if (measurement_kind == test::nlft_bench::process::MeasurementKind::Timing &&
	    (*cli.sample_count == 0 || *cli.sample_count % 2 == 0)) {
		return "sample-count must be positive and odd";
	}
	auto const evidence = test::nlft_bench::ExecutorEvidence{
			.kind = cli.executor_kind,
			.hpx_version =
					cli.executor_kind == "hpx"
			        ? std::optional<std::string>{QUEST_QSVT_BENCH_HPX_VERSION}
			        : std::nullopt,
			.requested_workers = cli.requested_workers,
			.effective_workers = cli.effective_workers,
			.scheduler = cli.scheduler,
			.pool = cli.pool};
	auto const validated = test::nlft_bench::validate_executor(
			evidence, {.hpx =
#if defined(QUEST_QSVT_BENCH_API_0_3)
			               false,
#else
			               true,
#endif
			           .worker_capacity = cli.effective_workers});
	return validated ? std::nullopt : std::optional{validated.error()};
}

[[nodiscard]] auto child_correctness(BenchMetrics const& metrics)
		-> test::nlft_bench::process::ChildCorrectness {
	return {.passed = true,
	        .error_stage = std::nullopt,
	        .error_code = std::nullopt,
	        .evidence = {
							.completion_error_l2 = metrics.completion_error_l2,
							.inlft_error_l2 = metrics.inlft_error_l2,
							.inlft_error_linf = metrics.inlft_error_linf,
							.forward_error_linf = metrics.forward_error_linf,
							.forward_reference_role = metrics.forward_reference_role,
							.gamma_count = static_cast<std::uint64_t>(metrics.gamma_count),
							.solver_response_linf = metrics.solver_response_linf}};
}

struct PreparedInputs {
	std::optional<CanonicalTarget> target;
	std::optional<CompletionState> completion;
	std::optional<poly_variant> solver_target;
	std::vector<scalar_type> gamma;
	std::optional<ScatteringState> forward_reference;
	std::optional<StageError> expected_failure;
	std::optional<test::nlft_bench::ForwardReferenceRole> forward_reference_role;
	std::string timed_input_sha256;
};

[[nodiscard]] auto publish_rss_observation(
		CliArgs const& cli,
		CorpusCase const& item,
		Scope scope,
		PreparedInputs const& prepared,
		test::nlft_bench::process::ChildExecutorEvidence executor,
		test::nlft_bench::process::AffinityEvidence affinity,
		std::uint32_t execution_count,
		std::uint32_t validation_count,
		test::nlft_bench::process::ChildCorrectness correctness)
		-> std::expected<void, std::string> {
	auto child = test::nlft_bench::process::ChildEvidence{
			.observation_role = *cli.observation_role,
			.implementation_id = cli.implementation_id,
			.build_id = cli.build_id,
			.run_id = cli.run_id,
			.case_id = item.case_id,
			.scope_id = std::string{test::nlft_bench::scope_name(scope)},
			.timed_input_sha256 = prepared.timed_input_sha256,
			.input_inventory_sha256 = cli.expected_inventory_sha256,
			.environment_sha256 = *cli.environment_sha256,
			.executor = std::move(executor),
			.affinity = std::move(affinity),
			.setup_status = "ok",
			.execution_count = execution_count,
			.validation_count = validation_count,
			.correctness = std::move(correctness),
			.unavailable_evidence = {}};
	test::nlft_bench::process::refresh_unavailable_evidence(child);
	return test::nlft_bench::process::publish_child_evidence(
			*cli.child_evidence_output, std::move(child));
}

struct Measurement {
	std::optional<CompletionState> completion;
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

struct ExpectedInvalidEvidence {
	std::optional<StageError> stage;
	std::optional<std::string> input_sha256;
};

[[nodiscard]] auto measurement_resource_policy(Measurement const& measurement)
		-> CompletionResourceEvidence const* {
	if (measurement.completion) {
		return &measurement.completion->resource_policy;
	}
	return measurement.resource_policy ? &*measurement.resource_policy : nullptr;
}

[[nodiscard]] auto take_measurement_resource_policy(Measurement& measurement)
		-> std::optional<CompletionResourceEvidence> {
	if (measurement.completion) {
		return std::move(measurement.completion->resource_policy);
	}
	return std::move(measurement.resource_policy);
}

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

[[nodiscard]] auto prepare_inputs(
		Scope scope,
		CorpusCase const& item,
		std::filesystem::path const& input_root,
		std::string const& corpus_sha256,
		test::nlft_bench::input_bundle::GeneratorIdentity const& generator)
		-> std::expected<PreparedInputs, StageError> {
	auto prepared = PreparedInputs{};
	auto const identity = test::nlft_bench::exchange::Identity{
			.corpus_sha256 = corpus_sha256,
			.case_id = item.case_id,
			.scope_id = std::string{test::nlft_bench::scope_name(scope)},
			.degree = item.degree};
	auto entry =
			test::nlft_bench::input_bundle::load(input_root, identity, generator);
	if (!entry) {
		return std::unexpected(
				test::nlft_bench::stage_error("input", "InputBundle:" + entry.error()));
	}
	prepared.timed_input_sha256 = entry->evidence.input_sha256;
	if (entry->evidence.expected_failure) {
		prepared.expected_failure = test::nlft_bench::stage_error(
				entry->evidence.expected_failure->stage,
				entry->evidence.expected_failure->code,
				entry->evidence.expected_failure->admission,
				entry->evidence.resource_policy);
	}
	switch (scope) {
		case Scope::InverseOnly: {
			auto const* pair =
					std::get_if<test::nlft_bench::exchange::ScatteringPair>(
							&entry->input);
			if (pair != nullptr) {
				auto scattering = test::nlft_bench::scattering_from_exchange(*pair);
				if (!scattering || !entry->evidence.resource_policy) {
					return std::unexpected(scattering
																		 ? test::nlft_bench::stage_error(
																					 "input", "InverseResourceMissing")
																		 : scattering.error());
				}
				prepared.completion = CompletionState{
						.target = std::move(scattering->target),
						.factor = std::move(scattering->factor),
						.resource_policy = *entry->evidence.resource_policy};
				return prepared;
			}
			auto const* target =
					std::get_if<test::nlft_bench::exchange::Target>(&entry->input);
			if (target == nullptr || !prepared.expected_failure) {
				return std::unexpected(
						test::nlft_bench::stage_error("input", "InverseInputShape"));
			}
			auto converted = test::nlft_bench::laurent_from_exchange(
					{.offset = target->offset, .coefficients = target->coefficients});
			if (!converted) {
				return std::unexpected(converted.error());
			}
			prepared.target = CanonicalTarget{.target = std::move(*converted),
			                                  .degree = item.degree};
			return prepared;
		}
		case Scope::ForwardOnly: {
			auto const* gamma =
					std::get_if<test::nlft_bench::exchange::Gamma>(&entry->input);
			if (gamma == nullptr || !entry->reference ||
			    !entry->evidence.reference_authority) {
				return std::unexpected(
						test::nlft_bench::stage_error("input", "ForwardInputShape"));
			}
			prepared.gamma = gamma->coefficients;
			auto const* pair =
					std::get_if<test::nlft_bench::exchange::ScatteringPair>(
							&*entry->reference);
			if (pair == nullptr) {
				return std::unexpected(
						test::nlft_bench::stage_error("input", "ForwardReferenceShape"));
			}
			auto converted = test::nlft_bench::scattering_from_exchange(*pair);
			if (!converted) {
				return std::unexpected(converted.error());
			}
			prepared.forward_reference = std::move(*converted);
			prepared.forward_reference_role =
					*entry->evidence.reference_authority ==
									test::nlft_bench::input_bundle::
											independent_reference_authority
			        ? test::nlft_bench::ForwardReferenceRole::MathematicalOracle
			        : test::nlft_bench::ForwardReferenceRole::RegressionReference;
			return prepared;
		}
		case Scope::CompletionInverse:
		case Scope::ValidatedRoundtrip: {
			auto const* target =
					std::get_if<test::nlft_bench::exchange::Target>(&entry->input);
			if (target == nullptr) {
				return std::unexpected(
						test::nlft_bench::stage_error("input", "TargetInputShape"));
			}
			auto converted = test::nlft_bench::laurent_from_exchange(
					{.offset = target->offset, .coefficients = target->coefficients});
			if (!converted) {
				return std::unexpected(converted.error());
			}
			prepared.target = CanonicalTarget{.target = std::move(*converted),
			                                  .degree = item.degree};
			return prepared;
		}
		case Scope::FullPipeline: {
			auto const* target =
					std::get_if<test::nlft_bench::exchange::SolverTarget>(&entry->input);
			if (target == nullptr) {
				return std::unexpected(
						test::nlft_bench::stage_error("input", "SolverInputShape"));
			}
			auto converted = test::nlft_bench::solver_from_exchange(*target);
			if (!converted) {
				return std::unexpected(converted.error());
			}
			prepared.solver_target = std::move(*converted);
			return prepared;
		}
	}
	return std::unexpected(
			test::nlft_bench::stage_error("setup", "unknown_scope"));
}

template <typename Executor>
[[nodiscard]] auto complete_with_executor(Executor executor,
                                          CanonicalTarget const& target) {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	static_cast<void>(executor);
	return test::nlft_bench::complete_target(target);
#else
	return test::nlft_bench::complete_target(std::move(executor), target);
#endif
}

template <typename Executor>
[[nodiscard]] auto inverse_with_executor(Executor executor,
                                         CompletionState const& completion) {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	static_cast<void>(executor);
	return test::nlft_bench::inverse_from_completion(completion);
#else
	return test::nlft_bench::inverse_from_completion(std::move(executor),
	                                                 completion);
#endif
}

template <typename Executor>
[[nodiscard]] auto forward_with_executor(
		Executor executor,
		std::vector<scalar_type> const& gamma) {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	static_cast<void>(executor);
	return test::nlft_bench::forward_from_gamma(gamma);
#else
	return test::nlft_bench::forward_from_gamma(std::move(executor), gamma);
#endif
}

template <typename Executor>
[[nodiscard]] auto execute_once(Executor executor,
                                Scope scope,
                                SolverRoute route,
                                CorpusCase const& item,
                                PreparedInputs const& prepared)
		-> std::expected<Measurement, StageError> {
	auto measurement = Measurement{};
	switch (scope) {
		case Scope::InverseOnly: {
			if (prepared.target) {
				auto completion = complete_with_executor(executor, *prepared.target);
				if (!completion) {
					return std::unexpected(completion.error());
				}
				auto inverse = inverse_with_executor(executor, *completion);
				if (!inverse) {
					return std::unexpected(inverse.error());
				}
				measurement.inverse = std::move(*inverse);
				measurement.completion = std::move(*completion);
				return measurement;
			}
			if (!prepared.completion) {
				return std::unexpected(
						test::nlft_bench::stage_error("setup", "inverse_pair_missing"));
			}
			auto inverse = inverse_with_executor(executor, *prepared.completion);
			if (!inverse) {
				return std::unexpected(inverse.error());
			}
			measurement.inverse = std::move(*inverse);
			measurement.resource_policy = prepared.completion->resource_policy;
			return measurement;
		}
		case Scope::ForwardOnly: {
			auto forward = forward_with_executor(executor, prepared.gamma);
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
			auto completion = complete_with_executor(executor, *prepared.target);
			if (!completion) {
				return std::unexpected(completion.error());
			}
			auto inverse = inverse_with_executor(executor, *completion);
			if (!inverse) {
				return std::unexpected(inverse.error());
			}
			if (scope == Scope::ValidatedRoundtrip) {
				auto forward =
						forward_with_executor(executor, inverse->reflection_coefficients);
				if (!forward) {
					auto error = forward.error();
					error.resource_policy = completion->resource_policy;
					return std::unexpected(std::move(error));
				}
				measurement.forward = std::move(*forward);
			}
			measurement.inverse = std::move(*inverse);
			measurement.completion = std::move(*completion);
			return measurement;
		}
		case Scope::FullPipeline:
			if (!prepared.solver_target) {
				return std::unexpected(
						test::nlft_bench::stage_error("setup", "solver_target_missing"));
			}
			if (route == SolverRoute::Phases) {
#if defined(QUEST_QSVT_BENCH_API_0_3)
				auto phases = test::nlft_bench::run_phase_solver_once(
						*prepared.solver_target, item.degree);
#else
				auto phases = test::nlft_bench::run_phase_solver_once(
						executor, *prepared.solver_target, item.degree);
#endif
				if (!phases) {
					return std::unexpected(phases.error());
				}
				measurement.resource_policy =
						test::nlft_bench::api::synthesis_resource_evidence(*phases);
				measurement.synthesis.emplace<PhaseReport>(std::move(*phases));
			} else {
#if defined(QUEST_QSVT_BENCH_API_0_3)
				auto controls = test::nlft_bench::run_solver_once(
						*prepared.solver_target, item.degree);
#else
				auto controls = test::nlft_bench::run_solver_once(
						executor, *prepared.solver_target, item.degree);
#endif
				if (!controls) {
					return std::unexpected(controls.error());
				}
				measurement.resource_policy =
						test::nlft_bench::api::synthesis_resource_evidence(*controls);
				measurement.synthesis.emplace<ControlReport>(std::move(*controls));
			}
			return measurement;
	}
	return std::unexpected(
			test::nlft_bench::stage_error("setup", "unknown_scope"));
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
#if defined(QUEST_QSVT_BENCH_API_0_3)
					auto metrics = test::nlft_bench::validate_roundtrip(
							test::nlft_bench::reflection_state(report));
					if (metrics) {
						metrics->solver_response_linf = *response;
					}
					return metrics;
#else
					auto count = [&] {
						if constexpr (std::same_as<Report, PhaseReport>)
							return report.phases().values().size();
						else
							return report.controls().gates.size();
					}();
					return BenchMetrics{.gamma_count = count,
					                    .solver_response_linf = *response};
#endif
				}
			},
			measurement.synthesis);
}

[[nodiscard]] auto validate_measurement(Scope scope,
                                        Measurement const& measurement,
                                        PreparedInputs const& prepared)
		-> std::expected<BenchMetrics, StageError> {
	switch (scope) {
		case Scope::InverseOnly: {
			if (!measurement.inverse) {
				return std::unexpected(test::nlft_bench::stage_error(
						"validation", "inverse_result_missing"));
			}
			auto const* completion = measurement.completion ? &*measurement.completion
			                         : prepared.completion  ? &*prepared.completion
			                                                : nullptr;
			if (completion == nullptr) {
				return std::unexpected(test::nlft_bench::stage_error(
						"validation", "inverse_operands_missing"));
			}
			return test::nlft_bench::validate_roundtrip(*completion,
			                                            *measurement.inverse);
		}
		case Scope::CompletionInverse:
			if (!measurement.completion || !measurement.inverse) {
				return std::unexpected(test::nlft_bench::stage_error(
						"validation", "completed_inverse_result_missing"));
			}
			return test::nlft_bench::validate_roundtrip(*measurement.completion,
			                                            *measurement.inverse);
		case Scope::ForwardOnly: {
			if (!measurement.forward) {
				return std::unexpected(test::nlft_bench::stage_error(
						"validation", "forward_result_missing"));
			}
			if (!prepared.forward_reference || !prepared.forward_reference_role) {
				return std::unexpected(test::nlft_bench::stage_error(
						"validation", "forward_reference_missing"));
			}
			return test::nlft_bench::validate_forward_fixture(
					*prepared.forward_reference, *measurement.forward,
					prepared.gamma.size(), *prepared.forward_reference_role);
		}
		case Scope::ValidatedRoundtrip:
			if (!measurement.completion || !measurement.inverse ||
			    !measurement.forward) {
				return std::unexpected(test::nlft_bench::stage_error(
						"validation", "validated_roundtrip_result_missing"));
			}
			return test::nlft_bench::validate_roundtrip(
					*measurement.completion, *measurement.inverse, *measurement.forward);
		case Scope::FullPipeline:
			if (!prepared.solver_target) {
				return std::unexpected(test::nlft_bench::stage_error(
						"validation", "solver_target_missing"));
			}
			return validate_full_pipeline(measurement, *prepared.solver_target);
	}
	return std::unexpected(
			test::nlft_bench::stage_error("validation", "unknown_scope"));
}

template <typename Executor>
[[nodiscard]] auto run_measurements(
		Executor executor,
		Scope scope,
		SolverRoute route,
		CorpusCase const& item,
		std::filesystem::path const& input_root,
		std::string const& corpus_sha256,
		test::nlft_bench::input_bundle::GeneratorIdentity const& generator,
		std::uint32_t warmups,
		std::uint32_t sample_count)
		-> std::expected<MeasurementSeries, StageError> {
	auto prepared =
			prepare_inputs(scope, item, input_root, corpus_sha256, generator);
	if (!prepared) {
		return std::unexpected(prepared.error());
	}
	if (prepared->expected_failure) {
		return std::unexpected(test::nlft_bench::stage_error(
				"validation", "ExpectedFailureEnteredTiming"));
	}
	auto execute = [&]() {
		return execute_once(executor, scope, route, item, *prepared);
	};
	auto expected_resource =
			std::optional<std::optional<CompletionResourceEvidence>>{};
	auto validate = [&](Measurement const& measurement) {
		auto const* evidence = measurement_resource_policy(measurement);
		auto const resource =
				evidence ? std::optional<CompletionResourceEvidence>{*evidence}
				         : std::nullopt;
		if (!expected_resource) {
			expected_resource.emplace(resource);
		} else if (*expected_resource != resource) {
			return std::expected<BenchMetrics, StageError>{
					std::unexpected(test::nlft_bench::stage_error(
							"validation", "ResourceEvidenceDrift", false, resource))};
		}
		auto checked = validate_measurement(scope, measurement, *prepared);
		if (!checked) {
			auto error = checked.error();
			error.resource_policy =
					error.resource_policy ? error.resource_policy : resource;
			return std::expected<BenchMetrics, StageError>{
					std::unexpected(std::move(error))};
		}
		return std::expected<BenchMetrics, StageError>{std::move(*checked)};
	};
	auto measured = test::nlft_bench::measure_operation(warmups, sample_count,
	                                                    execute, validate);
	if (!measured) {
		return std::unexpected(measured.error());
	}
	auto resource_policy =
			take_measurement_resource_policy(measured->last_result);
	return MeasurementSeries{
			.samples = std::move(measured->duration_samples_ns),
			.metrics = std::move(measured->metrics),
			.timed_input_sha256 = std::move(prepared->timed_input_sha256),
			.resource_policy = std::move(resource_policy)};
}

template <typename Executor>
[[nodiscard]] auto expected_invalid_stage(
		Executor executor,
		Scope scope,
		SolverRoute route,
		CorpusCase const& item,
		std::filesystem::path const& input_root,
		std::string const& corpus_sha256,
		test::nlft_bench::input_bundle::GeneratorIdentity const& generator)
		-> ExpectedInvalidEvidence {
	auto prepared =
			prepare_inputs(scope, item, input_root, corpus_sha256, generator);
	if (!prepared) {
		return {.stage = prepared.error(), .input_sha256 = std::nullopt};
	}
	if (!prepared->expected_failure) {
		return {.stage = test::nlft_bench::stage_error(
								"validation", "ExpectedFailureEvidenceMissing"),
		        .input_sha256 = prepared->timed_input_sha256};
	}
	auto actual = execute_once(executor, scope, route, item, *prepared);
	if (actual) {
		return {.stage = std::nullopt,
		        .input_sha256 = prepared->timed_input_sha256};
	}
	if (actual.error() != *prepared->expected_failure) {
		return {.stage = test::nlft_bench::stage_error(
								"validation", "ExpectedFailureEvidenceDrift", false,
								actual.error().resource_policy),
		        .input_sha256 = prepared->timed_input_sha256};
	}
	return {.stage = actual.error(),
	        .input_sha256 = prepared->timed_input_sha256};
}

[[nodiscard]] auto inventory_case_ids(Corpus const& corpus)
		-> std::vector<std::string> {
	auto result = std::vector<std::string>{};
	result.reserve(corpus.cases.size());
	std::ranges::transform(corpus.cases, std::back_inserter(result),
	                       [](auto const& item) { return item.case_id; });
	return result;
}

[[nodiscard]] auto inventory_entry_ids(Corpus const& corpus)
		-> std::vector<std::string> {
	auto result = std::vector<std::string>{};
	result.reserve(corpus.cases.size() * test::nlft_bench::all_scopes().size());
	for (auto const& item : corpus.cases) {
		for (auto const scope : test::nlft_bench::all_scopes()) {
			result.push_back(fmt::format("{}|{}|{}", item.case_id, item.degree,
			                             test::nlft_bench::scope_name(scope)));
		}
	}
	return result;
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
	auto const measurement_kind =
			process::parse_measurement_kind(cli.measurement_kind);
	auto const observation_role =
			cli.observation_role
	        ? process::parse_observation_role(*cli.observation_role)
	        : std::optional<process::ObservationRole>{};
	if (!measurement_kind || (cli.observation_role && !observation_role)) {
		fmt::print(stderr, "invalid measurement kind or observation role\n");
		return 2;
	}
	auto const request = process::RequestShape{
			.kind = *measurement_kind,
			.case_selected = cli.case_id.has_value(),
			.scope_selected = cli.scope.has_value(),
			.observation_role = observation_role,
			.child_evidence_output = cli.child_evidence_output.has_value(),
			.environment_sha256 = cli.environment_sha256.has_value(),
			.timing_output = cli.output.has_value(),
			.warmup_count = cli.warmup_count.has_value(),
			.sample_count = cli.sample_count.has_value(),
			.dry_run = cli.dry_run};
	if (auto valid = process::validate_request(request); !valid) {
		fmt::print(stderr, "{}\n", valid.error());
		return 2;
	}
	if (!valid_commit(cli.implementation_commit) ||
	    !valid_hash(cli.binary_sha256) || !valid_hash(cli.provenance_sha256) ||
	    !valid_hash(cli.build_stamp_sha256) ||
	    !valid_hash(cli.expected_corpus_sha256)) {
		fmt::print(stderr, "invalid commit or SHA-256 identity input\n");
		return 2;
	}
	if (auto environment = executor_error(cli, *measurement_kind)) {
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
	auto const generator = input_bundle::GeneratorIdentity{
			.implementation_id = cli.expected_generator_implementation_id,
			.commit = cli.expected_generator_commit,
			.tree = cli.expected_generator_tree,
			.source_inventory_sha256 = cli.expected_generator_source_inventory_sha256,
			.build_identity_sha256 = cli.expected_generator_build_identity_sha256,
			.dependency_identity_sha256 =
					cli.expected_generator_dependency_identity_sha256,
			.binary_sha256 = cli.expected_generator_binary_sha256,
			.stamp_sha256 = cli.expected_generator_build_stamp_sha256};
	if (!std::filesystem::is_directory(cli.input_root) ||
	    !input_bundle::detail::valid_generator(generator) ||
	    !valid_hash(cli.expected_inventory_sha256)) {
		fmt::print(stderr, "common-input generator attestation is invalid\n");
		return 2;
	}
	auto const inventory_path =
			input_bundle::inventory_path(cli.input_root, *corpus_hash);
	auto const inventory_hash = sha256_file(inventory_path);
	auto const case_ids = inventory_case_ids(*corpus);
	auto const entry_ids = inventory_entry_ids(*corpus);
	if (!inventory_hash || *inventory_hash != cli.expected_inventory_sha256 ||
	    !input_bundle::read_inventory(cli.input_root, *corpus_hash, generator,
	                                  case_ids, entry_ids)) {
		fmt::print(stderr, "common-input inventory attestation is invalid\n");
		return 2;
	}
	std::error_code size_error;
	auto const corpus_bytes = std::filesystem::file_size(cli.corpus, size_error);
	if (size_error) {
		fmt::print(stderr, "failed to inspect corpus: {}\n", size_error.message());
		return 2;
	}
	auto const build = current_build_description();
	auto const requested_executor = ExecutorEvidence{
			.kind = cli.executor_kind,
			.hpx_version =
					cli.executor_kind == "hpx" ? build.hpx_version : std::nullopt,
			.requested_workers = cli.requested_workers,
			.effective_workers = cli.effective_workers,
			.scheduler = cli.scheduler,
			.pool = cli.pool};
	auto executor_owner = ExecutorOwner::create(requested_executor);
	if (!executor_owner) {
		fmt::print(stderr, "{}\n", executor_owner.error());
		return 2;
	}
	if (*measurement_kind == process::MeasurementKind::Rss) {
		if (work->size() != 1) {
			fmt::print(stderr, "RSS child selected more than one case or scope\n");
			return 2;
		}
		auto const& selection = work->front();
		auto const& item = corpus->cases[selection.case_index];
		auto const route = solver_route(item);
		if (expects_admission_error(item, selection.scope, route)) {
			fmt::print(stderr, "RSS child cannot measure expected-invalid work\n");
			return 2;
		}
		auto observed_executor = process::ChildExecutorEvidence{
				.kind = requested_executor.kind,
				.hpx_version = requested_executor.hpx_version,
				.requested_workers = requested_executor.requested_workers,
				.observed_workers = (*executor_owner)->observed_workers(),
				.scheduler = requested_executor.scheduler,
				.pool = requested_executor.pool};
		auto affinity = process::observed_affinity();
		if (!affinity) {
			fmt::print(stderr, "{}\n", affinity.error());
			return 2;
		}
		auto prepared = prepare_inputs(selection.scope, item, cli.input_root,
		                               *corpus_hash, generator);
		if (!prepared || prepared->expected_failure) {
			fmt::print(stderr, "RSS child input setup failed\n");
			return 2;
		}
		if (*observation_role == process::ObservationRole::Control) {
			if (auto finished = (*executor_owner)->finish(); !finished) {
				fmt::print(stderr, "{}\n", finished.error());
				return 2;
			}
			auto published = publish_rss_observation(
					cli, item, selection.scope, *prepared, std::move(observed_executor),
					std::move(*affinity), 0, 0, {});
			if (!published) {
				fmt::print(stderr, "{}\n", published.error());
				return 2;
			}
			return 0;
		}
		auto operation = (*executor_owner)->visit([&](auto executor) {
			return execute_once(executor, selection.scope, route, item, *prepared);
		});
		if (!operation) {
			fmt::print(stderr, "RSS child execution failed: {}:{}\n",
			           operation.error().stage, operation.error().code);
			return 1;
		}
		auto metrics = validate_measurement(selection.scope, *operation, *prepared);
		auto correctness = metrics ? child_correctness(*metrics)
		                           : process::ChildCorrectness{
																		 .passed = false,
																		 .error_stage = metrics.error().stage,
																		 .error_code = metrics.error().code,
																		 .evidence = {}};
		if (auto finished = (*executor_owner)->finish(); !finished) {
			fmt::print(stderr, "{}\n", finished.error());
			return 2;
		}
		auto published = publish_rss_observation(
				cli, item, selection.scope, *prepared, std::move(observed_executor),
				std::move(*affinity), 1, 1, std::move(correctness));
		if (!published) {
			fmt::print(stderr, "{}\n", published.error());
			return 2;
		}
		return metrics ? 0 : 1;
	}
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
			             .hpx_version = requested_executor.hpx_version,
			             .requested_workers = cli.requested_workers,
			             .effective_workers = cli.effective_workers,
			             .scheduler = cli.scheduler,
			             .pool = cli.pool},
			.cutoffs = build.cutoffs,
			.resource_policy = {},
			.warmup_count = *cli.warmup_count,
			.sample_count = *cli.sample_count,
	};
	auto has_error = false;
	auto publication_error = std::optional<std::string>{};
	for (auto const& selection : *work) {
		auto const& item = corpus->cases[selection.case_index];
		auto const route = solver_route(item);
		auto row = make_result_row(context, item, selection.scope, std::nullopt,
		                           now_utc());
		if (expects_admission_error(item, selection.scope, route)) {
			auto const evidence = (*executor_owner)->visit([&](auto executor) {
				return expected_invalid_stage(executor, selection.scope, route, item,
				                              cli.input_root, *corpus_hash, generator);
			});
			row.timed_input_sha256 = evidence.input_sha256;
			if (evidence.stage) {
				apply_resource_policy(row, evidence.stage->resource_policy);
			}
			if (!evidence.stage || finish_expected_invalid(row, *evidence.stage)) {
				if (evidence.stage) {
					finish_error(row, *evidence.stage);
				} else {
					finish_error(row, "validation", "ExpectedAdmissionErrorMissing");
				}
				has_error = true;
			}
		} else {
			auto measured = (*executor_owner)->visit([&](auto executor) {
				return run_measurements(executor, selection.scope, route, item,
				                        cli.input_root, *corpus_hash, generator,
				                        *cli.warmup_count, *cli.sample_count);
			});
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
		auto written = append_jsonl(*cli.output, row);
		if (!written) {
			publication_error = written.error();
			break;
		}
		if (auto encoded = encode_result_row(row)) {
			fmt::print("{}\n", *encoded);
		}
	}
	if (auto finished = (*executor_owner)->finish(); !finished) {
		fmt::print(stderr, "{}\n", finished.error());
		return 2;
	}
	if (publication_error) {
		fmt::print(stderr, "{}\n", *publication_error);
		return 2;
	}
	return has_error ? 1 : 0;
}
