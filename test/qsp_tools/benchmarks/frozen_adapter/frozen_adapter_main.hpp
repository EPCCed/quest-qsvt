#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_OPENMP)
#include <omp.h>
#endif

#include <fmt/format.h>
#include <CLI/CLI.hpp>

#include "frozen_adapter_math.hpp"
#include "nlft_bench_hash.hpp"
#include "nlft_bench_input_bundle.hpp"
#include "nlft_bench_measurement.hpp"
#include "nlft_bench_process.hpp"
#include "nlft_bench_schema_io.hpp"

#ifndef QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256
#error "QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256 must be supplied"
#endif

namespace test::nlft_bench::frozen_adapter {

struct CliArgs {
	std::filesystem::path corpus;
	std::filesystem::path input_root;
	std::string corpus_record_path;
	std::string case_id;
	std::string scope;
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

inline auto configure_cli(CLI::App& app, CliArgs& args) -> void {
	app.description("Exact installed-package schema-0.4 frozen NLFT adapter.");
	app.add_option("--corpus", args.corpus)->required()->check(CLI::ExistingFile);
	app.add_option("--input-root", args.input_root)->required();
	app.add_option("--corpus-record-path", args.corpus_record_path)->required();
	app.add_option("--case-id", args.case_id)->required();
	app.add_option("--scope", args.scope)
			->required()
			->check(
					CLI::IsMember({"inverse_only", "forward_only", "completion_inverse",
					               "validated_roundtrip", "full_pipeline"}));
	app.add_option("--output", args.output);
	app.add_option("--run-id", args.run_id)->required();
	app.add_option("--implementation-id", args.implementation_id)->required();
	app.add_option("--build-id", args.build_id)->required();
	app.add_option("--implementation-commit", args.implementation_commit)
			->required();
	app.add_option("--binary-sha256", args.binary_sha256)->required();
	app.add_option("--provenance-sha256", args.provenance_sha256)->required();
	app.add_option("--build-stamp-sha256", args.build_stamp_sha256)->required();
	app.add_option("--corpus-sha256", args.expected_corpus_sha256)->required();
	app.add_option("--input-generator-implementation-id",
	               args.expected_generator_implementation_id);
	app.add_option("--input-generator-commit", args.expected_generator_commit);
	app.add_option("--input-generator-tree", args.expected_generator_tree);
	app.add_option("--input-generator-source-inventory-sha256",
	               args.expected_generator_source_inventory_sha256);
	app.add_option("--input-generator-build-identity-sha256",
	               args.expected_generator_build_identity_sha256);
	app.add_option("--input-generator-dependency-identity-sha256",
	               args.expected_generator_dependency_identity_sha256);
	app.add_option("--input-generator-binary-sha256",
	               args.expected_generator_binary_sha256);
	app.add_option("--input-generator-build-stamp-sha256",
	               args.expected_generator_build_stamp_sha256);
	app.add_option("--input-inventory-sha256", args.expected_inventory_sha256);
	app.add_option("--executor-kind", args.executor_kind)
			->required()
			->check(CLI::IsMember({"sequenced", "openmp"}));
	app.add_option("--requested-workers", args.requested_workers);
	app.add_option("--effective-workers", args.effective_workers)->required();
	app.add_option("--scheduler", args.scheduler);
	app.add_option("--pool", args.pool);
	app.add_option("--warmup-count", args.warmup_count);
	app.add_option("--sample-count", args.sample_count);
	app.add_option("--mode", args.mode)
			->required()
			->check(CLI::IsMember({"canonical"}));
	app.add_option("--measurement-kind", args.measurement_kind)
			->required()
			->check(CLI::IsMember({"timing", "rss"}));
	app.add_option("--observation-role", args.observation_role)
			->check(CLI::IsMember({"control", "case"}));
	app.add_option("--child-evidence-output", args.child_evidence_output);
	app.add_option("--environment-sha256", args.environment_sha256);
	app.add_flag("--dry-run", args.dry_run);
}

[[nodiscard]] inline auto valid_hash(std::string_view value) noexcept -> bool {
	return value.size() == 64 && std::ranges::all_of(value, [](char character) {
					 return (character >= '0' && character <= '9') ||
					        (character >= 'a' && character <= 'f');
				 });
}

[[nodiscard]] inline auto sha256_file(std::filesystem::path const& path)
		-> std::expected<std::string, std::string> {
	auto input = std::ifstream{path, std::ios::binary};
	if (!input.is_open()) {
		return std::unexpected("failed to open file for SHA-256");
	}
	auto state = hash::Sha256{};
	auto buffer = std::array<char, 64 * 1024>{};
	while (input) {
		input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
		auto const count = input.gcount();
		if (count > 0) {
			state.update(std::as_bytes(
					std::span{buffer.data(), static_cast<std::size_t>(count)}));
		}
	}
	if (!input.eof()) {
		return std::unexpected("failed to read file for SHA-256");
	}
	return hash::hex(state.finish());
}

enum class Scope : std::uint8_t {
	InverseOnly,
	ForwardOnly,
	CompletionInverse,
	ValidatedRoundtrip,
	FullPipeline,
};

inline constexpr auto all_scopes =
		std::array{Scope::InverseOnly, Scope::ForwardOnly, Scope::CompletionInverse,
		           Scope::ValidatedRoundtrip, Scope::FullPipeline};

[[nodiscard]] inline constexpr auto scope_name(Scope scope) noexcept
		-> std::string_view {
	switch (scope) {
		case Scope::InverseOnly:
			return "inverse_only";
		case Scope::ForwardOnly:
			return "forward_only";
		case Scope::CompletionInverse:
			return "completion_inverse";
		case Scope::ValidatedRoundtrip:
			return "validated_roundtrip";
		case Scope::FullPipeline:
			return "full_pipeline";
	}
	return {};
}

[[nodiscard]] inline auto parse_scope(std::string_view value)
		-> std::optional<Scope> {
	auto const found = std::ranges::find(all_scopes, value, scope_name);
	return found == all_scopes.end() ? std::nullopt
	                                 : std::optional<Scope>{*found};
}

template <typename Api>
[[nodiscard]] inline constexpr auto supports(Scope scope) noexcept -> bool {
	if (scope == Scope::FullPipeline) {
		return false;
	}
	if constexpr (!Api::has_completion) {
		return scope == Scope::InverseOnly || scope == Scope::ForwardOnly;
	}
	return true;
}

template <typename Api>
inline auto print_build_description() -> void {
	auto const cutoffs = Api::uses_openmp
	                       ? std::string{
								 "{\"nlft_coefficients\":2048,"
								 "\"weiss_pointwise\":16384,"
								 "\"weiss_residual_pairs\":65536}"}
	                       : std::string{"null"};
#if defined(_OPENMP)
	constexpr auto openmp_compiled = true;
#else
	constexpr auto openmp_compiled = false;
#endif
	fmt::print(
			"{{\"api_generation\":\"{}\","
			"\"build_identity_sha256\":\"{}\",\"cplusplus\":{},"
			"\"cutoffs\":{},\"fft_backend\":\"pocketfft\","
			"\"instrumentation_kind\":\"none\","
			"\"allocator_identity_sha256\":"
			"\"86b451d5c2a3d791713792da3960e528a565007597d61e2fedc964bebcd7dd75\","
			"\"openmp_compiled\":{},\"project_version\":\"{}\","
			"\"schema_version\":\"0.4.0\",\"uses_openmp\":{}}}\n",
			Api::api_generation, QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256, __cplusplus,
			cutoffs, openmp_compiled && Api::uses_openmp ? "true" : "false",
			Api::project_version, Api::runtime_uses_openmp() ? "true" : "false");
}

template <typename Api>
[[nodiscard]] auto executor_error(CliArgs const& cli,
                                  process::MeasurementKind measurement_kind)
		-> std::optional<std::string> {
	if (measurement_kind == process::MeasurementKind::Timing &&
	    (*cli.sample_count == 0 || *cli.sample_count % 2 == 0)) {
		return "sample-count must be positive and odd";
	}
	if constexpr (!Api::uses_openmp) {
		if (cli.executor_kind != "sequenced" || cli.requested_workers ||
		    cli.effective_workers != 1 || cli.scheduler || cli.pool ||
		    Api::runtime_uses_openmp()) {
			return "sequenced executor evidence is inconsistent";
		}
		return std::nullopt;
	}
	if (cli.executor_kind != "openmp" || !cli.requested_workers ||
	    cli.effective_workers != *cli.requested_workers || !cli.scheduler ||
	    !cli.pool || !Api::runtime_uses_openmp()) {
		return "OpenMP executor evidence is inconsistent";
	}
#if defined(_OPENMP)
	if (omp_get_dynamic() != 0) {
		return "OMP_DYNAMIC must be FALSE";
	}
	if (omp_get_max_threads() != static_cast<int>(cli.effective_workers)) {
		return "effective OpenMP workers disagree with run evidence";
	}
#else
	return "OpenMP adapter was compiled without OpenMP";
#endif
	return std::nullopt;
}

struct RowContext {
	std::string run_id;
	std::string implementation_id;
	std::string build_id;
	CorpusEvidence corpus;
	std::string provenance_sha256;
	std::string build_stamp_sha256;
	ExecutorEvidence executor;
	std::uint32_t warmup_count = 1;
	std::uint32_t sample_count = 5;
};

template <typename Range>
[[nodiscard]] auto sample_statistics(Range const& samples) -> SampleStatistics {
	auto sorted = std::vector<std::uint64_t>{samples.begin(), samples.end()};
	std::ranges::sort(sorted);
	if (sorted.empty()) {
		return {};
	}
	auto const median = sorted[sorted.size() / 2];
	auto deviations = std::vector<std::uint64_t>{};
	deviations.reserve(sorted.size());
	std::ranges::transform(
			sorted, std::back_inserter(deviations), [median](auto value) {
				return value >= median ? value - median : median - value;
			});
	std::ranges::sort(deviations);
	return {.median_ns = median, .mad_ns = deviations[deviations.size() / 2]};
}

inline auto refresh_unavailable(ResultRow& row) -> void {
	auto missing = std::vector<std::string>{};
	auto add = [&](std::string_view name, auto const& value) {
		if (!value) {
			missing.emplace_back(name);
		}
	};
	add("timed_input_sha256", row.timed_input_sha256);
	add("executor.requested_workers", row.executor.requested_workers);
	add("executor.scheduler", row.executor.scheduler);
	add("executor.pool", row.executor.pool);
	add("task_policy.coefficient_cutoff", row.task_policy.coefficient_cutoff);
	add("task_policy.weiss_pointwise_cutoff",
	    row.task_policy.weiss_pointwise_cutoff);
	add("task_policy.weiss_residual_pair_cutoff",
	    row.task_policy.weiss_residual_pair_cutoff);
	add("task_policy.workspace_limit_bytes",
	    row.task_policy.workspace_limit_bytes);
	add("task_policy.submitted_tasks", row.task_policy.submitted_tasks);
	add("resource_policy.policy_id", row.resource_policy.policy_id);
	add("resource_policy.admitted", row.resource_policy.admitted);
	add("resource_policy.logical_work", row.resource_policy.logical_work);
	add("resource_policy.work_limit", row.resource_policy.work_limit);
	add("resource_policy.workspace_limit_bytes",
	    row.resource_policy.workspace_limit_bytes);
	add("correctness.completion_error_l2", row.correctness.completion_error_l2);
	add("correctness.inlft_error_l2", row.correctness.inlft_error_l2);
	add("correctness.inlft_error_linf", row.correctness.inlft_error_linf);
	add("correctness.forward_error_linf", row.correctness.forward_error_linf);
	add("correctness.forward_reference_role",
	    row.correctness.forward_reference_role);
	add("correctness.gamma_count", row.correctness.gamma_count);
	add("correctness.solver_response_linf", row.correctness.solver_response_linf);
	std::ranges::sort(missing);
	row.unavailable_evidence = std::move(missing);
}

template <typename Api>
[[nodiscard]] auto make_row(RowContext const& context,
                            CorpusCase const& item,
                            Scope scope) -> ResultRow {
	auto const cutoffs =
			Api::uses_openmp
	        ? std::optional{BuildCutoffs{.nlft_coefficients = 2048,
	                                     .weiss_pointwise = 16384,
	                                     .weiss_residual_pairs = 65536}}
	        : std::nullopt;
	auto row = ResultRow{
			.implementation_id = context.implementation_id,
			.build_id = context.build_id,
			.run_id = context.run_id,
			.corpus = context.corpus,
			.case_id = item.case_id,
			.family = item.family,
			.source_basis = item.source_basis,
			.degree = item.degree,
			.scope = std::string{scope_name(scope)},
			.scope_contract_id = std::string{scope_name(scope)},
			.warmup_count = context.warmup_count,
			.sample_count = context.sample_count,
			.executor = context.executor,
			.task_policy = {.coefficient_cutoff = cutoffs.transform(
													[](auto value) { return value.nlft_coefficients; }),
			                .weiss_pointwise_cutoff = cutoffs.transform(
													[](auto value) { return value.weiss_pointwise; }),
			                .weiss_residual_pair_cutoff =
			                    cutoffs.transform([](auto value) {
														return value.weiss_residual_pairs;
													})},
			.provenance_sha256 = context.provenance_sha256,
			.build_stamp_sha256 = context.build_stamp_sha256,
			.timestamp_utc = now_utc()};
	refresh_unavailable(row);
	return row;
}

inline auto apply_resource(
		ResultRow& row,
		std::optional<CompletionResourceEvidence> const& value) -> void {
	if (!value) {
		return;
	}
	row.resource_policy = {.policy_id = value->policy_id,
	                       .admitted = value->admitted,
	                       .logical_work = value->logical_work,
	                       .work_limit = value->work_limit,
	                       .workspace_limit_bytes = value->workspace_limit_bytes};
}

inline auto finish_success(ResultRow& row,
                           std::vector<std::uint64_t> samples,
                           BenchMetrics const& metrics) -> void {
	auto const statistics = sample_statistics(samples);
	row.status = "ok";
	row.duration_ns = statistics.median_ns;
	row.median_ns = statistics.median_ns;
	row.mad_ns = statistics.mad_ns;
	row.duration_samples_ns = std::move(samples);
	row.correctness = {
			.completion_error_l2 = metrics.completion_error_l2,
			.inlft_error_l2 = metrics.inlft_error_l2,
			.inlft_error_linf = metrics.inlft_error_linf,
			.forward_error_linf = metrics.forward_error_linf,
			.forward_reference_role = metrics.forward_reference_role,
			.gamma_count = static_cast<std::uint64_t>(metrics.gamma_count),
			.solver_response_linf = std::nullopt};
	refresh_unavailable(row);
}

inline auto finish_error(ResultRow& row, StageError const& error) -> void {
	row.status = "error";
	row.error_stage = error.stage;
	row.error_code = error.code;
	apply_resource(row, error.resource_policy);
	refresh_unavailable(row);
}

inline auto finish_unsupported(ResultRow& row, std::string code) -> void {
	row.status = "unsupported";
	row.error_stage = "environment";
	row.error_code = std::move(code);
	refresh_unavailable(row);
}

template <typename Api>
struct TypedPair {
	typename Api::Laurent a;
	typename Api::Laurent b;
};

template <typename Api>
struct Prepared {
	std::optional<TypedPair<Api>> pair;
	std::optional<typename Api::Laurent> target;
	std::vector<scalar_type> gamma;
	std::optional<NeutralPair> forward_reference;
	std::optional<ForwardReferenceRole> forward_reference_role;
	std::optional<StageError> expected_failure;
	std::optional<CompletionResourceEvidence> resource_policy;
	std::string input_sha256;
};

template <typename Api>
struct Operation {
	std::optional<TypedPair<Api>> completed_pair;
	std::optional<TypedPair<Api>> forward_pair;
	std::vector<scalar_type> reflection_coefficients;
	std::optional<CompletionResourceEvidence> resource_policy;
};

template <typename Api>
[[nodiscard]] auto make_pair(exchange::ScatteringPair const& encoded)
		-> std::expected<TypedPair<Api>, StageError> {
	auto a = Api::construct(encoded.a);
	auto b = Api::construct(encoded.b);
	if (!a || !b) {
		return std::unexpected(stage_error("input", a ? b.error() : a.error()));
	}
	return TypedPair<Api>{.a = std::move(*a), .b = std::move(*b)};
}

template <typename Api>
[[nodiscard]] auto make_target(exchange::Target const& encoded)
		-> std::expected<typename Api::Laurent, StageError> {
	auto result = Api::construct(
			{.offset = encoded.offset, .coefficients = encoded.coefficients});
	return result ? std::expected<typename Api::Laurent, StageError>{std::move(
											*result)}
	              : std::expected<typename Api::Laurent, StageError>{
											std::unexpected(stage_error("input", result.error()))};
}

template <typename Api>
[[nodiscard]] auto prepare(Scope scope,
                           CorpusCase const& item,
                           std::filesystem::path const& root,
                           std::string const& corpus_sha256,
                           input_bundle::GeneratorIdentity const& generator)
		-> std::expected<Prepared<Api>, StageError> {
	auto const identity =
			exchange::Identity{.corpus_sha256 = corpus_sha256,
			                   .case_id = item.case_id,
			                   .scope_id = std::string{scope_name(scope)},
			                   .degree = item.degree};
	auto loaded = input_bundle::load(root, identity, generator);
	if (!loaded) {
		return std::unexpected(
				stage_error("input", "InputBundle:" + loaded.error()));
	}
	auto result = Prepared<Api>{.input_sha256 = loaded->evidence.input_sha256};
	if (loaded->evidence.expected_failure) {
		result.expected_failure =
				stage_error(loaded->evidence.expected_failure->stage,
				            loaded->evidence.expected_failure->code,
				            loaded->evidence.expected_failure->admission,
				            loaded->evidence.resource_policy);
	}
	if constexpr (Api::has_completion) {
		result.resource_policy = loaded->evidence.resource_policy;
	}
	switch (scope) {
		case Scope::InverseOnly:
			if (auto const* pair =
			        std::get_if<exchange::ScatteringPair>(&loaded->input)) {
				auto converted = make_pair<Api>(*pair);
				if (!converted) {
					return std::unexpected(converted.error());
				}
				result.pair = std::move(*converted);
				return result;
			}
			if (auto const* target = std::get_if<exchange::Target>(&loaded->input);
			    target && result.expected_failure) {
				auto converted = make_target<Api>(*target);
				if (!converted) {
					return std::unexpected(converted.error());
				}
				result.target = std::move(*converted);
				return result;
			}
			break;
		case Scope::ForwardOnly: {
			auto const* gamma = std::get_if<exchange::Gamma>(&loaded->input);
			if (!gamma || gamma->logical_offset != 0 || !loaded->reference ||
			    !loaded->evidence.reference_authority) {
				break;
			}
			auto const* reference =
					std::get_if<exchange::ScatteringPair>(&*loaded->reference);
			if (!reference) {
				break;
			}
			result.gamma = gamma->coefficients;
			result.forward_reference = encoded_pair(*reference);
			result.forward_reference_role =
					*loaded->evidence.reference_authority ==
									input_bundle::independent_reference_authority
			        ? ForwardReferenceRole::MathematicalOracle
			        : ForwardReferenceRole::RegressionReference;
			return result;
		}
		case Scope::CompletionInverse:
		case Scope::ValidatedRoundtrip:
			if (auto const* target = std::get_if<exchange::Target>(&loaded->input)) {
				auto converted = make_target<Api>(*target);
				if (!converted) {
					return std::unexpected(converted.error());
				}
				result.target = std::move(*converted);
				return result;
			}
			break;
		case Scope::FullPipeline:
			break;
	}
	return std::unexpected(stage_error("input", "FrozenInputShape"));
}

template <typename Api, typename ForwardResult>
[[nodiscard]] auto result_pair(ForwardResult const& result) -> TypedPair<Api> {
	return TypedPair<Api>{.a = Api::scattering_a(result),
	                      .b = Api::scattering_b(result)};
}

template <typename Api>
[[nodiscard]] auto execute_once(Scope scope,
                                int degree,
                                Prepared<Api> const& prepared)
		-> std::expected<Operation<Api>, StageError> {
	auto operation = Operation<Api>{};
	if (scope == Scope::InverseOnly) {
		if (!prepared.pair) {
			return std::unexpected(stage_error("setup", "InversePairMissing"));
		}
		auto inverse = Api::inverse(prepared.pair->a, prepared.pair->b);
		if (!inverse) {
			return std::unexpected(stage_error("inverse",
			                                   Api::nlft_error_name(inverse.error()),
			                                   false, prepared.resource_policy));
		}
		operation.reflection_coefficients = Api::reflection_coefficients(*inverse);
		operation.resource_policy = prepared.resource_policy;
		return operation;
	}
	if (scope == Scope::ForwardOnly) {
		auto forward = Api::forward(prepared.gamma);
		if (!forward) {
			return std::unexpected(
					stage_error("forward", Api::nlft_error_name(forward.error())));
		}
		operation.forward_pair = result_pair<Api>(*forward);
		return operation;
	}
	if constexpr (!Api::has_completion) {
		return std::unexpected(stage_error("environment", "UnsupportedScope"));
	} else {
		if (!prepared.target) {
			return std::unexpected(stage_error("setup", "TargetMissing"));
		}
		auto const tolerance = recommended_tolerance(degree);
		auto completion = Api::complete(*prepared.target, tolerance);
		if (!completion) {
			auto const admission = Api::is_admission_error(completion.error());
			return std::unexpected(stage_error(
					admission ? "admission" : "completion",
					Api::weiss_error_name(completion.error()), admission,
					admission
							? std::optional{failed_admission_resource_evidence(tolerance)}
							: std::nullopt));
		}
		auto factor = Api::factor(*completion);
		auto resource =
				resource_evidence(tolerance, Api::completion_work(*completion));
		auto inverse = Api::inverse(factor, *prepared.target);
		if (!inverse) {
			return std::unexpected(stage_error(
					"inverse", Api::nlft_error_name(inverse.error()), false, resource));
		}
		operation.reflection_coefficients = Api::reflection_coefficients(*inverse);
		operation.completed_pair =
				TypedPair<Api>{.a = std::move(factor), .b = *prepared.target};
		operation.resource_policy = resource;
		if (scope == Scope::ValidatedRoundtrip) {
			auto forward = Api::forward(operation.reflection_coefficients);
			if (!forward) {
				return std::unexpected(stage_error(
						"forward", Api::nlft_error_name(forward.error()), false, resource));
			}
			operation.forward_pair = result_pair<Api>(*forward);
		}
		return operation;
	}
}

template <typename Api>
[[nodiscard]] auto validate(Scope scope,
                            Prepared<Api> const& prepared,
                            Operation<Api> const& operation)
		-> std::expected<BenchMetrics, StageError> {
	if (scope == Scope::ForwardOnly) {
		if (!prepared.forward_reference || !prepared.forward_reference_role ||
		    !operation.forward_pair) {
			return std::unexpected(stage_error("validation", "ForwardResultMissing"));
		}
		auto actual = NeutralPair{};
		auto a = extract(operation.forward_pair->a);
		auto b = extract(operation.forward_pair->b);
		if (!a || !b) {
			return std::unexpected(
					stage_error("validation", "ForwardExtractionFailed"));
		}
		actual = {.a = std::move(*a), .b = std::move(*b)};
		auto metrics = forward_metrics(*prepared.forward_reference, actual,
		                               prepared.gamma.size(),
		                               *prepared.forward_reference_role);
		return metrics ? std::expected<BenchMetrics, StageError>{*metrics}
		               : std::expected<BenchMetrics, StageError>{std::unexpected(
												 stage_error("validation", metrics.error()))};
	}
	auto input = NeutralPair{};
	if (scope == Scope::InverseOnly) {
		if (!prepared.pair) {
			return std::unexpected(stage_error("validation", "InversePairMissing"));
		}
		auto a = extract(prepared.pair->a);
		auto b = extract(prepared.pair->b);
		if (!a || !b) {
			return std::unexpected(
					stage_error("validation", "InverseExtractionFailed"));
		}
		input = {.a = std::move(*a), .b = std::move(*b)};
	} else {
		if (!operation.completed_pair) {
			return std::unexpected(
					stage_error("validation", "CompletionResultMissing"));
		}
		auto a = extract(operation.completed_pair->a);
		auto b = extract(operation.completed_pair->b);
		if (!a || !b) {
			return std::unexpected(
					stage_error("validation", "CompletionExtractionFailed"));
		}
		input = {.a = std::move(*a), .b = std::move(*b)};
	}
	auto reconstructed = std::optional<TypedPair<Api>>{};
	if (operation.forward_pair) {
		reconstructed = operation.forward_pair;
	} else {
		auto forward = Api::forward(operation.reflection_coefficients);
		if (!forward) {
			return std::unexpected(stage_error(
					"validation", "PostForward:" + Api::nlft_error_name(forward.error()),
					false, operation.resource_policy));
		}
		reconstructed = result_pair<Api>(*forward);
	}
	auto a = extract(reconstructed->a);
	auto b = extract(reconstructed->b);
	if (!a || !b) {
		return std::unexpected(
				stage_error("validation", "RoundtripExtractionFailed"));
	}
	auto metrics =
			roundtrip_metrics(input, {.a = std::move(*a), .b = std::move(*b)},
			                  operation.reflection_coefficients.size());
	return metrics ? std::expected<BenchMetrics, StageError>{*metrics}
	               : std::expected<BenchMetrics, StageError>{std::unexpected(
											 stage_error("validation", metrics.error(), false,
											             operation.resource_policy))};
}

[[nodiscard]] inline auto child_correctness(BenchMetrics const& metrics)
		-> process::ChildCorrectness {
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

template <typename Api>
[[nodiscard]] auto publish_rss_observation(
		CliArgs const& cli,
		CorpusCase const& item,
		Scope scope,
		Prepared<Api> const& prepared,
		process::ChildExecutorEvidence executor,
		process::AffinityEvidence affinity,
		std::uint32_t execution_count,
		std::uint32_t validation_count,
		process::ChildCorrectness correctness) -> std::expected<void, std::string> {
	auto child = process::ChildEvidence{
			.observation_role = *cli.observation_role,
			.implementation_id = cli.implementation_id,
			.build_id = cli.build_id,
			.run_id = cli.run_id,
			.case_id = item.case_id,
			.scope_id = std::string{scope_name(scope)},
			.timed_input_sha256 = prepared.input_sha256,
			.input_inventory_sha256 = cli.expected_inventory_sha256,
			.environment_sha256 = *cli.environment_sha256,
			.executor = std::move(executor),
			.affinity = std::move(affinity),
			.setup_status = "ok",
			.execution_count = execution_count,
			.validation_count = validation_count,
			.correctness = std::move(correctness),
			.unavailable_evidence = {}};
	process::refresh_unavailable_evidence(child);
	return process::publish_child_evidence(*cli.child_evidence_output,
	                                       std::move(child));
}

struct MeasurementSeries {
	std::vector<std::uint64_t> samples;
	BenchMetrics metrics;
	std::optional<CompletionResourceEvidence> resource_policy;
};

template <typename Api>
[[nodiscard]] auto measure(Scope scope,
                           int degree,
                           Prepared<Api> const& prepared,
                           std::uint32_t warmups,
                           std::uint32_t samples)
		-> std::expected<MeasurementSeries, StageError> {
	auto execute = [&] { return execute_once<Api>(scope, degree, prepared); };
	auto expected_resource =
			std::optional<std::optional<CompletionResourceEvidence>>{};
	auto post_validate = [&](Operation<Api> const& value) {
		if (!expected_resource) {
			expected_resource.emplace(value.resource_policy);
		} else if (*expected_resource != value.resource_policy) {
			return std::expected<BenchMetrics, StageError>{
					std::unexpected(stage_error("validation", "ResourceEvidenceDrift",
					                            false, value.resource_policy))};
		}
		return validate(scope, prepared, value);
	};
	auto result = measure_operation(warmups, samples, execute, post_validate);
	if (!result) {
		return std::unexpected(result.error());
	}
	return MeasurementSeries{
			.samples = std::move(result->duration_samples_ns),
			.metrics = std::move(result->metrics),
			.resource_policy = std::move(result->last_result.resource_policy)};
}

template <typename Api>
[[nodiscard]] auto reproduce_expected_failure(int degree,
                                              Prepared<Api> const& prepared)
		-> std::expected<StageError, StageError> {
	if constexpr (!Api::has_completion) {
		return std::unexpected(
				stage_error("environment", "InputCapabilityUnavailable"));
	} else {
		if (!prepared.target) {
			return std::unexpected(stage_error("setup", "TargetMissing"));
		}
		auto const tolerance = recommended_tolerance(degree);
		auto completion = Api::complete(*prepared.target, tolerance);
		if (completion) {
			return std::unexpected(
					stage_error("validation", "ExpectedAdmissionErrorMissing"));
		}
		auto const admission = Api::is_admission_error(completion.error());
		return stage_error(
				admission ? "admission" : "completion",
				Api::weiss_error_name(completion.error()), admission,
				admission ? std::optional{failed_admission_resource_evidence(tolerance)}
				          : std::nullopt);
	}
}

[[nodiscard]] inline auto inventory_case_ids(Corpus const& corpus)
		-> std::vector<std::string> {
	auto result = std::vector<std::string>{};
	std::ranges::transform(corpus.cases, std::back_inserter(result),
	                       &CorpusCase::case_id);
	return result;
}

[[nodiscard]] inline auto inventory_entry_ids(Corpus const& corpus)
		-> std::vector<std::string> {
	auto result = std::vector<std::string>{};
	result.reserve(corpus.cases.size() * all_scopes.size());
	for (auto const& item : corpus.cases) {
		for (auto const scope : all_scopes) {
			result.push_back(fmt::format("{}|{}|{}", item.case_id, item.degree,
			                             scope_name(scope)));
		}
	}
	return result;
}

template <typename Api>
auto run(int argc, char* argv[]) -> int {
	if (argc == 2 && std::string_view{argv[1]} == "--describe-build") {
		print_build_description<Api>();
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
			.case_selected = !cli.case_id.empty(),
			.scope_selected = !cli.scope.empty(),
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
	if (cli.implementation_id != Api::implementation_id ||
	    cli.implementation_commit != Api::implementation_commit ||
	    !valid_hash(cli.binary_sha256) || !valid_hash(cli.provenance_sha256) ||
	    !valid_hash(cli.build_stamp_sha256) ||
	    !valid_hash(cli.expected_corpus_sha256)) {
		fmt::print(stderr, "frozen implementation or SHA-256 identity mismatch\n");
		return 2;
	}
	if (auto error = executor_error<Api>(cli, *measurement_kind)) {
		fmt::print(stderr, "{}\n", *error);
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
	auto item = find_case(*corpus, cli.case_id);
	auto scope = parse_scope(cli.scope);
	if (!item || !scope) {
		fmt::print(stderr, "selected case or scope does not exist\n");
		return 2;
	}
	if (cli.dry_run) {
		fmt::print("case_id\tscope\tsolver_route\n{}\t{}\tnlft\n", cli.case_id,
		           cli.scope);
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
	auto const inventory =
			input_bundle::inventory_path(cli.input_root, *corpus_hash);
	auto const inventory_hash = sha256_file(inventory);
	if (!inventory_hash || *inventory_hash != cli.expected_inventory_sha256 ||
	    !input_bundle::read_inventory(cli.input_root, *corpus_hash, generator,
	                                  inventory_case_ids(*corpus),
	                                  inventory_entry_ids(*corpus))) {
		fmt::print(stderr, "common-input inventory attestation is invalid\n");
		return 2;
	}
	auto size_error = std::error_code{};
	auto const corpus_bytes = std::filesystem::file_size(cli.corpus, size_error);
	if (size_error) {
		fmt::print(stderr, "failed to inspect corpus\n");
		return 2;
	}
	auto const context =
			RowContext{.run_id = cli.run_id,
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
			           .warmup_count = cli.warmup_count.value_or(0),
			           .sample_count = cli.sample_count.value_or(0)};
	if (!supports<Api>(*scope)) {
		if (*measurement_kind == process::MeasurementKind::Rss) {
			fmt::print(stderr, "RSS child selected an unsupported frozen scope\n");
			return 2;
		}
		auto row = make_row<Api>(context, **item, *scope);
		finish_unsupported(row, "UnsupportedScope");
		if (auto written = append_jsonl(*cli.output, row); !written) {
			fmt::print(stderr, "{}\n", written.error());
			return 2;
		}
		return 0;
	}
	auto prepared =
			prepare<Api>(*scope, **item, cli.input_root, *corpus_hash, generator);
	if (*measurement_kind == process::MeasurementKind::Rss) {
		if (!prepared || prepared->expected_failure) {
			fmt::print(stderr, "RSS child input setup failed\n");
			return 2;
		}
		auto const requested_executor =
				ExecutorEvidence{.kind = cli.executor_kind,
				                 .requested_workers = cli.requested_workers,
				                 .effective_workers = cli.effective_workers,
				                 .scheduler = cli.scheduler,
				                 .pool = cli.pool};
		auto observed_executor = process::initialize_executor(requested_executor);
		if (!observed_executor) {
			fmt::print(stderr, "{}\n", observed_executor.error());
			return 2;
		}
		auto affinity = process::observed_affinity();
		if (!affinity) {
			fmt::print(stderr, "{}\n", affinity.error());
			return 2;
		}
		if (*observation_role == process::ObservationRole::Control) {
			auto published = publish_rss_observation<Api>(
					cli, **item, *scope, *prepared, std::move(*observed_executor),
					std::move(*affinity), 0, 0, {});
			if (!published) {
				fmt::print(stderr, "{}\n", published.error());
				return 2;
			}
			return 0;
		}
		auto operation = execute_once<Api>(*scope, (**item).degree, *prepared);
		if (!operation) {
			fmt::print(stderr, "RSS child execution failed: {}:{}\n",
			           operation.error().stage, operation.error().code);
			return 1;
		}
		auto metrics = validate<Api>(*scope, *prepared, *operation);
		auto correctness = metrics ? child_correctness(*metrics)
		                           : process::ChildCorrectness{
																		 .passed = false,
																		 .error_stage = metrics.error().stage,
																		 .error_code = metrics.error().code,
																		 .evidence = {}};
		auto published = publish_rss_observation<Api>(
				cli, **item, *scope, *prepared, std::move(*observed_executor),
				std::move(*affinity), 1, 1, std::move(correctness));
		if (!published) {
			fmt::print(stderr, "{}\n", published.error());
			return 2;
		}
		return metrics ? 0 : 1;
	}
	auto row = make_row<Api>(context, **item, *scope);
	if (!prepared) {
		finish_error(row, prepared.error());
	} else {
		row.timed_input_sha256 = prepared->input_sha256;
		if (prepared->expected_failure) {
			if constexpr (!Api::has_completion) {
				finish_unsupported(row, "InputCapabilityUnavailable");
			} else {
				auto actual =
						reproduce_expected_failure<Api>((**item).degree, *prepared);
				if (!actual || *actual != *prepared->expected_failure) {
					finish_error(
							row,
							stage_error("validation", "ExpectedFailureEvidenceDrift", false,
							            actual ? actual->resource_policy : std::nullopt));
				} else {
					finish_error(row, *actual);
				}
			}
		} else {
			auto measured = measure<Api>(*scope, (**item).degree, *prepared,
			                             *cli.warmup_count, *cli.sample_count);
			if (!measured) {
				finish_error(row, measured.error());
			} else {
				apply_resource(row, measured->resource_policy);
				finish_success(row, std::move(measured->samples), measured->metrics);
			}
		}
	}
	auto written = append_jsonl(*cli.output, row);
	if (!written) {
		fmt::print(stderr, "{}\n", written.error());
		return 2;
	}
	if (auto encoded = encode_result_row(row)) {
		fmt::print("{}\n", *encoded);
	}
	auto const expected_error =
			prepared && prepared->expected_failure && row.error_stage &&
			row.error_code && *row.error_stage == prepared->expected_failure->stage &&
			*row.error_code == prepared->expected_failure->code;
	return row.status == "error" && !expected_error ? 1 : 0;
}

}  // namespace test::nlft_bench::frozen_adapter
