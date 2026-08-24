#include <algorithm>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <CLI/CLI.hpp>

#include "nlft_bench_campaign.hpp"
#include "nlft_bench_exchange.hpp"
#include "nlft_bench_input_bundle.hpp"
#include "nlft_bench_oracle.hpp"

#ifndef QUEST_QSVT_BENCH_GENERATOR_COMMIT
#error "nlft_bench_input_generator requires its exact Git commit"
#endif
#ifndef QUEST_QSVT_BENCH_GENERATOR_TREE
#error "nlft_bench_input_generator requires its exact Git tree"
#endif
#ifndef QUEST_QSVT_BENCH_GENERATOR_SOURCE_INVENTORY_SHA256
#error "nlft_bench_input_generator requires its tracked source inventory"
#endif
#ifndef QUEST_QSVT_BENCH_GENERATOR_BUILD_IDENTITY_SHA256
#error "nlft_bench_input_generator requires its build identity"
#endif
#ifndef QUEST_QSVT_BENCH_GENERATOR_DEPENDENCY_IDENTITY_SHA256
#error "nlft_bench_input_generator requires its dependency identity"
#endif
#ifndef QUEST_QSVT_BENCH_GENERATOR_ATTESTED_BUILD
#error "nlft_bench_input_generator requires its attestation mode"
#endif

namespace {

using test::nlft_bench::CompletionState;
using test::nlft_bench::CorpusCase;
using test::nlft_bench::ScatteringState;
using test::nlft_bench::exchange::Identity;
using test::nlft_bench::exchange::Polynomial;

struct CliArgs {
	std::filesystem::path corpus;
	std::filesystem::path output_root;
	std::string corpus_sha256;
	std::string generator_implementation_id;
	std::string generator_commit;
	std::string generator_tree;
	std::string generator_source_inventory_sha256;
	std::string generator_build_identity_sha256;
	std::string generator_dependency_identity_sha256;
	std::string generator_binary_sha256;
	std::string generator_build_stamp_sha256;
};

void configure_cli(CLI::App& app, CliArgs& args) {
	app.description("Materialize immutable schema-0.4 NLFT timed inputs.");
	app.add_option("--corpus", args.corpus)->required()->check(CLI::ExistingFile);
	app.add_option("--output-root", args.output_root)->required();
	app.add_option("--corpus-sha256", args.corpus_sha256)->required();
	app.add_option("--generator-implementation-id",
	               args.generator_implementation_id)
			->required();
	app.add_option("--generator-commit", args.generator_commit)->required();
	app.add_option("--generator-tree", args.generator_tree)->required();
	app.add_option("--generator-source-inventory-sha256",
	               args.generator_source_inventory_sha256)
			->required();
	app.add_option("--generator-build-identity-sha256",
	               args.generator_build_identity_sha256)
			->required();
	app.add_option("--generator-dependency-identity-sha256",
	               args.generator_dependency_identity_sha256)
			->required();
	app.add_option("--generator-binary-sha256", args.generator_binary_sha256)
			->required();
	app.add_option("--generator-build-stamp-sha256",
	               args.generator_build_stamp_sha256)
			->required();
}

[[nodiscard]] auto generator_identity(CliArgs const& cli)
		-> test::nlft_bench::input_bundle::GeneratorIdentity {
	return {
			.implementation_id = cli.generator_implementation_id,
			.commit = cli.generator_commit,
			.tree = cli.generator_tree,
			.source_inventory_sha256 = cli.generator_source_inventory_sha256,
			.build_identity_sha256 = cli.generator_build_identity_sha256,
			.dependency_identity_sha256 = cli.generator_dependency_identity_sha256,
			.binary_sha256 = cli.generator_binary_sha256,
			.stamp_sha256 = cli.generator_build_stamp_sha256};
}

template <typename Laurent>
[[nodiscard]] auto canonical_polynomial(Laurent const& value,
                                        std::int64_t offset,
                                        int degree)
		-> std::expected<Polynomial, std::string> {
	if (degree < 0 || value.size() < 0) {
		return std::unexpected("invalid polynomial shape");
	}
	auto const end = offset + degree;
	auto const value_end = static_cast<std::int64_t>(value.offset()) +
	                       static_cast<std::int64_t>(value.size()) - 1;
	if (value.size() > 0 &&
	    (static_cast<std::int64_t>(value.offset()) < offset || value_end > end)) {
		return std::unexpected("polynomial support exceeds the exchange shape");
	}
	auto result = Polynomial{.offset = offset,
	                         .coefficients = std::vector<std::complex<double>>(
															 static_cast<std::size_t>(degree) + 1)};
	for (auto exponent = offset; exponent <= end; ++exponent) {
		if (exponent >= value.offset() && exponent <= value_end) {
			result.coefficients[static_cast<std::size_t>(exponent - offset)] =
					value.at(static_cast<int>(exponent));
		}
	}
	return result;
}

template <typename Poly>
[[nodiscard]] auto exact_polynomial(Poly const& value)
		-> std::expected<Polynomial, std::string> {
	if (value.size() <= 0) {
		return std::unexpected("invalid solver polynomial support");
	}
	auto coefficients =
			std::vector<std::complex<double>>(static_cast<std::size_t>(value.size()));
	std::ranges::copy(value.coeffs_dense(), coefficients.begin());
	if (!std::ranges::all_of(coefficients, [](auto coefficient) {
				return std::isfinite(coefficient.real()) &&
		           std::isfinite(coefficient.imag());
			})) {
		return std::unexpected("non-finite solver polynomial");
	}
	return Polynomial{.offset = value.offset(),
	                  .coefficients = std::move(coefficients)};
}

[[nodiscard]] auto scattering_pair(Identity identity,
                                   ScatteringState const& state)
		-> std::expected<test::nlft_bench::exchange::ScatteringPair, std::string> {
	if (identity.degree > std::numeric_limits<int>::max()) {
		return std::unexpected("scattering degree exceeds the generation API");
	}
	auto a = canonical_polynomial(state.factor, -identity.degree,
	                              static_cast<int>(identity.degree));
	auto b =
			canonical_polynomial(state.target, 0, static_cast<int>(identity.degree));
	if (!a) {
		return std::unexpected(a.error());
	}
	if (!b) {
		return std::unexpected(b.error());
	}
	return test::nlft_bench::exchange::ScatteringPair{
			.identity = std::move(identity), .a = std::move(*a), .b = std::move(*b)};
}

[[nodiscard]] auto completed_pair(Identity identity,
                                  CompletionState const& completion)
		-> std::expected<test::nlft_bench::exchange::ScatteringPair, std::string> {
	return scattering_pair(std::move(identity),
	                       ScatteringState{.factor = completion.factor,
	                                       .target = completion.target});
}

[[nodiscard]] auto expected_failure(test::nlft_bench::StageError const& error)
		-> test::nlft_bench::input_bundle::ExpectedFailure {
	return {.stage = error.stage,
	        .code = error.code,
	        .admission = error.is_admission};
}

[[nodiscard]] auto publish_input(std::filesystem::path const& root,
                                 Identity const& identity,
                                 test::nlft_bench::exchange::Input input)
		-> std::expected<std::string, std::string> {
	auto hash = test::nlft_bench::exchange::write_file(
			test::nlft_bench::exchange::input_path(root, identity), input);
	if (!hash) {
		return std::unexpected("failed to publish canonical input");
	}
	return *hash;
}

[[nodiscard]] auto write_evidence(
		std::filesystem::path const& root,
		Identity const& identity,
		std::string input_sha256,
		std::optional<std::string> reference_sha256,
		std::optional<std::string> reference_authority,
		std::optional<test::nlft_bench::CompletionResourceEvidence> resource,
		std::optional<test::nlft_bench::input_bundle::ExpectedFailure> failure,
		CliArgs const& cli) -> std::expected<void, std::string> {
	auto const generator = generator_identity(cli);
	return test::nlft_bench::input_bundle::write(
			root,
			{.identity = identity,
	     .input_sha256 = std::move(input_sha256),
	     .reference_sha256 = std::move(reference_sha256),
	     .reference_authority = std::move(reference_authority),
	     .resource_policy = std::move(resource),
	     .expected_failure = std::move(failure),
	     .generator = generator},
			generator);
}

[[nodiscard]] auto materialize_case(std::filesystem::path const& root,
                                    CorpusCase const& item,
                                    CliArgs const& cli)
		-> std::expected<void, std::string> {
	auto poly = test::nlft_bench::build_case_polynomial(item, "canonical");
	if (!poly) {
		return std::unexpected(poly.error());
	}
	auto target = test::nlft_bench::prepare_target(*poly, item.degree);
	if (!target) {
		return std::unexpected(target.error().code);
	}
	auto completion = test::nlft_bench::complete_target(*target);
	auto const route = test::nlft_bench::solver_route(item);
	auto const completion_should_fail = test::nlft_bench::expects_admission_error(
			item, test::nlft_bench::Scope::InverseOnly, route);
	if (completion_should_fail == completion.has_value()) {
		return std::unexpected(
				"completion outcome disagrees with the corpus admission contract");
	}
	if (!completion && !completion.error().is_admission) {
		return std::unexpected(
				"expected-invalid completion did not produce an admission failure");
	}

	auto const make_identity = [&](std::string scope) {
		return Identity{.corpus_sha256 = cli.corpus_sha256,
		                .case_id = item.case_id,
		                .scope_id = std::move(scope),
		                .degree = item.degree};
	};
	auto const target_input = [&](Identity const& identity)
			-> std::expected<test::nlft_bench::exchange::Input, std::string> {
		auto encoded = canonical_polynomial(target->target, 0, item.degree);
		if (!encoded) {
			return std::unexpected(encoded.error());
		}
		return test::nlft_bench::exchange::Input{test::nlft_bench::exchange::Target{
				.identity = identity,
				.offset = 0,
				.coefficients = std::move(encoded->coefficients)}};
	};

	auto const inverse_identity = make_identity("inverse_only");
	auto inverse_input =
			std::expected<test::nlft_bench::exchange::Input, std::string>{
					std::unexpected("inverse input unavailable")};
	if (completion) {
		auto inverse = completed_pair(inverse_identity, *completion);
		if (!inverse) {
			return std::unexpected(inverse.error());
		}
		inverse_input = test::nlft_bench::exchange::Input{std::move(*inverse)};
	} else {
		inverse_input = target_input(inverse_identity);
	}
	if (!inverse_input) {
		return std::unexpected(inverse_input.error());
	}
	auto inverse_hash =
			publish_input(root, inverse_identity, std::move(*inverse_input));
	if (!inverse_hash) {
		return std::unexpected(inverse_hash.error());
	}
	auto inverse_evidence = write_evidence(
			root, inverse_identity, *inverse_hash, std::nullopt, std::nullopt,
			completion ? std::optional{completion->resource_policy}
								 : completion.error().resource_policy,
			completion ? std::nullopt
								 : std::optional{expected_failure(completion.error())},
			cli);
	if (!inverse_evidence) {
		return inverse_evidence;
	}

	auto const forward_identity = make_identity("forward_only");
	auto gamma = test::nlft_bench::exact_dyadic_gamma(item.degree);
	auto gamma_hash = publish_input(
			root, forward_identity,
			test::nlft_bench::exchange::Input{
					test::nlft_bench::exchange::Gamma{.identity = forward_identity,
	                                          .logical_offset = 0,
	                                          .coefficients = gamma}});
	if (!gamma_hash) {
		return std::unexpected(gamma_hash.error());
	}
	auto reference_authority = std::string{};
	auto reference =
			std::expected<test::nlft_bench::exchange::ScatteringPair, std::string>{
					std::unexpected("reference unavailable")};
	if (gamma.size() <= test::nlft_bench::oracle::direct_fixture_limit) {
		auto direct = test::nlft_bench::oracle::direct_forward(gamma);
		if (!direct) {
			return std::unexpected(direct.error());
		}
		reference = test::nlft_bench::exchange::ScatteringPair{
				.identity = forward_identity,
				.a = std::move(direct->first),
				.b = std::move(direct->second)};
		reference_authority =
				test::nlft_bench::input_bundle::independent_reference_authority;
	} else {
		auto forward = test::nlft_bench::forward_from_gamma(gamma);
		if (!forward) {
			return std::unexpected(forward.error().code);
		}
		reference = scattering_pair(forward_identity, *forward);
		reference_authority =
				test::nlft_bench::input_bundle::attested_reference_authority;
	}
	if (!reference) {
		return std::unexpected(reference.error());
	}
	auto reference_hash = test::nlft_bench::exchange::write_file(
			test::nlft_bench::exchange::input_path(root, forward_identity,
	                                           "reference"),
			test::nlft_bench::exchange::Input{*reference});
	if (!reference_hash) {
		return std::unexpected("failed to publish forward reference");
	}
	auto forward_evidence = write_evidence(
			root, forward_identity, *gamma_hash, *reference_hash,
			std::move(reference_authority), std::nullopt, std::nullopt, cli);
	if (!forward_evidence) {
		return forward_evidence;
	}

	for (auto const& scope : {std::string{"completion_inverse"},
	                          std::string{"validated_roundtrip"}}) {
		auto const identity = make_identity(scope);
		auto input = target_input(identity);
		if (!input) {
			return std::unexpected(input.error());
		}
		auto input_hash = publish_input(root, identity, std::move(*input));
		if (!input_hash) {
			return std::unexpected(input_hash.error());
		}
		auto evidence = write_evidence(
				root, identity, *input_hash, std::nullopt, std::nullopt,
				completion ? std::nullopt : completion.error().resource_policy,
				completion ? std::nullopt
									 : std::optional{expected_failure(completion.error())},
				cli);
		if (!evidence) {
			return evidence;
		}
	}

	auto solver_poly = test::nlft_bench::build_solver_polynomial(item, route);
	if (!solver_poly) {
		return std::unexpected(solver_poly.error());
	}
	auto const full_identity = make_identity("full_pipeline");
	auto solver_input = std::visit(
			[&](auto const& value)
					-> std::expected<test::nlft_bench::exchange::Input, std::string> {
				auto encoded = exact_polynomial(value);
				if (!encoded) {
					return std::unexpected(encoded.error());
				}
				using Poly = std::remove_cvref_t<decltype(value)>;
				auto constexpr basis =
						std::same_as<Poly, test::nlft_bench::monomial_poly>
								? test::nlft_bench::exchange::SolverBasis::Monomial
								: test::nlft_bench::exchange::SolverBasis::Laurent;
				return test::nlft_bench::exchange::Input{
						test::nlft_bench::exchange::SolverTarget{
								.identity = full_identity,
								.basis = basis,
								.offset = encoded->offset,
								.coefficients = std::move(encoded->coefficients)}};
			},
			*solver_poly);
	if (!solver_input) {
		return std::unexpected(solver_input.error());
	}
	auto full_hash = publish_input(root, full_identity, std::move(*solver_input));
	if (!full_hash) {
		return std::unexpected(full_hash.error());
	}
	auto full_failure = std::optional<test::nlft_bench::StageError>{};
	if (test::nlft_bench::expects_admission_error(
					item, test::nlft_bench::Scope::FullPipeline, route)) {
		if (route == test::nlft_bench::SolverRoute::Phases) {
			auto result =
					test::nlft_bench::run_phase_solver_once(*solver_poly, item.degree);
			if (result) {
				return std::unexpected(
						"expected-invalid phase solver unexpectedly succeeded");
			}
			full_failure = result.error();
		} else {
			auto result =
					test::nlft_bench::run_solver_once(*solver_poly, item.degree);
			if (result) {
				return std::unexpected(
						"expected-invalid control solver unexpectedly succeeded");
			}
			full_failure = result.error();
		}
	}
	if (full_failure &&
	    (!full_failure->is_admission || !full_failure->resource_policy ||
	     full_failure->resource_policy->admitted != false)) {
		return std::unexpected(
				"expected-invalid full pipeline did not preserve rejected admission "
				"evidence");
	}
	auto full_evidence = write_evidence(
			root, full_identity, *full_hash, std::nullopt, std::nullopt,
			full_failure ? full_failure->resource_policy : std::nullopt,
			full_failure ? std::optional{expected_failure(*full_failure)}
									 : std::nullopt,
			cli);
	if (!full_evidence) {
		return full_evidence;
	}
	return {};
}

struct StagingCleanup {
	std::filesystem::path path;
	~StagingCleanup() {
		auto ignored = std::error_code{};
		std::filesystem::remove_all(path, ignored);
	}
};

[[nodiscard]] auto inventory_tokens(std::span<CorpusCase const> cases)
		-> std::vector<std::string> {
	auto result = std::vector<std::string>{};
	result.reserve(cases.size() * test::nlft_bench::all_scopes().size());
	for (auto const& item : cases) {
		for (auto const scope : test::nlft_bench::all_scopes()) {
			result.push_back(fmt::format("{}|{}|{}", item.case_id, item.degree,
			                             test::nlft_bench::scope_name(scope)));
		}
	}
	return result;
}

[[nodiscard]] auto inventory_files(std::filesystem::path const& root,
                                   std::string_view corpus_sha256)
		-> std::expected<std::vector<test::nlft_bench::input_bundle::FileRecord>,
                     std::string> {
	auto const bundle_root = root / std::string{corpus_sha256};
	auto paths = std::vector<std::filesystem::path>{};
	auto filesystem_error = std::error_code{};
	for (auto iterator =
	         std::filesystem::recursive_directory_iterator{bundle_root,
	                                                       filesystem_error};
	     !filesystem_error &&
	     iterator != std::filesystem::recursive_directory_iterator{};
	     iterator.increment(filesystem_error)) {
		if (iterator->is_regular_file(filesystem_error) && !filesystem_error &&
		    iterator->path().filename() != "bundle.json") {
			paths.push_back(iterator->path());
		}
	}
	if (filesystem_error || paths.empty()) {
		return std::unexpected("failed to enumerate input bundle files");
	}
	auto records = std::vector<test::nlft_bench::input_bundle::FileRecord>{};
	records.reserve(paths.size());
	for (auto const& path : paths) {
		auto relative =
				std::filesystem::relative(path, bundle_root, filesystem_error);
		auto const size = std::filesystem::file_size(path, filesystem_error);
		if (filesystem_error || relative.empty() || relative.is_absolute()) {
			return std::unexpected("input bundle file path is invalid");
		}
		if constexpr (std::numeric_limits<std::uintmax_t>::digits >
		              std::numeric_limits<std::size_t>::digits) {
			if (size > std::numeric_limits<std::size_t>::max()) {
				return std::unexpected("input bundle file exceeds size_t");
			}
		}
		auto bytes = test::nlft_bench::immutable_io::read_bounded(
				path, static_cast<std::size_t>(size));
		if (!bytes) {
			return std::unexpected("failed to hash input bundle file");
		}
		records.push_back(
				{.path = relative.generic_string(),
		     .sha256 = test::nlft_bench::exchange::sha256_hex(*bytes)});
	}
	std::ranges::sort(records, {},
	                  &test::nlft_bench::input_bundle::FileRecord::path);
	return records;
}

[[nodiscard]] auto validate_complete_bundle(
		std::filesystem::path const& root,
		std::span<CorpusCase const> cases,
		CliArgs const& cli,
		std::span<std::string const> case_ids,
		std::span<std::string const> entry_ids)
		-> std::expected<void, std::string> {
	auto const generator = generator_identity(cli);
	auto inventory = test::nlft_bench::input_bundle::read_inventory(
			root, cli.corpus_sha256, generator, case_ids, entry_ids);
	if (!inventory) {
		return std::unexpected(inventory.error());
	}
	auto live_files = inventory_files(root, cli.corpus_sha256);
	if (!live_files || *live_files != inventory->files) {
		return std::unexpected(
				"input inventory file hashes disagree with live bytes");
	}
	auto expected_paths = std::vector<std::string>{};
	expected_paths.reserve(cases.size() *
	                       (test::nlft_bench::all_scopes().size() * 2 + 1));
	for (auto const& item : cases) {
		for (auto const scope : test::nlft_bench::all_scopes()) {
			auto const identity =
					Identity{.corpus_sha256 = cli.corpus_sha256,
			             .case_id = item.case_id,
			             .scope_id = std::string{test::nlft_bench::scope_name(scope)},
			             .degree = item.degree};
			if (auto entry =
			        test::nlft_bench::input_bundle::load(root, identity, generator);
			    !entry) {
				return std::unexpected(fmt::format("{}:{}: {}", item.case_id,
				                                   test::nlft_bench::scope_name(scope),
				                                   entry.error()));
			}
			auto const input = test::nlft_bench::exchange::input_path(root, identity);
			auto evidence =
					test::nlft_bench::input_bundle::evidence_path(root, identity);
			expected_paths.push_back(
					std::filesystem::relative(input, root / cli.corpus_sha256)
							.generic_string());
			expected_paths.push_back(
					std::filesystem::relative(evidence, root / cli.corpus_sha256)
							.generic_string());
			if (scope == test::nlft_bench::Scope::ForwardOnly) {
				expected_paths.push_back(
						std::filesystem::relative(test::nlft_bench::exchange::input_path(
																					root, identity, "reference"),
				                              root / cli.corpus_sha256)
								.generic_string());
			}
		}
	}
	std::ranges::sort(expected_paths);
	auto actual_paths = std::vector<std::string>{};
	actual_paths.reserve(inventory->files.size());
	std::ranges::transform(inventory->files, std::back_inserter(actual_paths),
	                       &test::nlft_bench::input_bundle::FileRecord::path);
	if (actual_paths != expected_paths) {
		return std::unexpected("input inventory contains missing or extra files");
	}
	return {};
}

[[nodiscard]] auto publish_complete_bundle(
		std::filesystem::path const& staging_root,
		std::filesystem::path const& output_root,
		std::string_view corpus_sha256) -> std::expected<void, std::string> {
	auto const staged_bundle = staging_root / std::string{corpus_sha256};
	auto files = std::vector<std::filesystem::path>{};
	auto filesystem_error = std::error_code{};
	for (auto iterator =
	         std::filesystem::recursive_directory_iterator{staged_bundle,
	                                                       filesystem_error};
	     !filesystem_error &&
	     iterator != std::filesystem::recursive_directory_iterator{};
	     iterator.increment(filesystem_error)) {
		if (iterator->is_regular_file(filesystem_error) && !filesystem_error) {
			files.push_back(iterator->path());
		}
	}
	if (filesystem_error || files.empty()) {
		return std::unexpected("failed to enumerate staged input bundle");
	}
	std::ranges::sort(files);
	auto const inventory = test::nlft_bench::input_bundle::inventory_path(
			staging_root, corpus_sha256);
	auto const inventory_position = std::ranges::find(files, inventory);
	if (inventory_position == files.end()) {
		return std::unexpected("staged input inventory is missing");
	}
	files.erase(inventory_position);
	files.push_back(inventory);  // The inventory is the sole validity marker.
	for (auto const& source : files) {
		auto relative =
				std::filesystem::relative(source, staging_root, filesystem_error);
		if (filesystem_error || relative.empty() || relative.is_absolute() ||
		    std::ranges::find(relative, "..") != relative.end()) {
			return std::unexpected("staged input path escapes the bundle root");
		}
		auto const published =
				test::nlft_bench::immutable_io::publish_file_idempotent(
						source, output_root / relative);
		if (!published) {
			return std::unexpected(
					published.error() ==
									test::nlft_bench::immutable_io::Error::ExistingOutput
							? "published input bundle contains differing immutable bytes"
							: "failed to publish staged input bundle");
		}
	}
	return {};
}

}  // namespace

int main(int argc, char* argv[]) {
	if (argc == 2 && std::string_view{argv[1]} == "--describe-generator") {
		fmt::print(
				"{{\"attested_build\":{},\"build_identity_sha256\":\"{}\","
				"\"cplusplus\":{},"
				"\"dependency_identity_sha256\":\"{}\","
				"\"generator_commit\":\"{}\",\"generator_tree\":\"{}\","
				"\"input_schema_version\":\"{}\","
				"\"schema_version\":\"nlft-input-generator-description-1\","
				"\"source_inventory_sha256\":\"{}\"}}\n",
				QUEST_QSVT_BENCH_GENERATOR_ATTESTED_BUILD != 0,
				QUEST_QSVT_BENCH_GENERATOR_BUILD_IDENTITY_SHA256, __cplusplus,
				QUEST_QSVT_BENCH_GENERATOR_DEPENDENCY_IDENTITY_SHA256,
				QUEST_QSVT_BENCH_GENERATOR_COMMIT, QUEST_QSVT_BENCH_GENERATOR_TREE,
				test::nlft_bench::input_bundle::inventory_schema_version,
				QUEST_QSVT_BENCH_GENERATOR_SOURCE_INVENTORY_SHA256);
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
	auto corpus_hash = test::nlft_bench::sha256_file(cli.corpus);
	if (!corpus_hash || *corpus_hash != cli.corpus_sha256 ||
	    cli.generator_implementation_id != "native-input-generator" ||
	    cli.generator_commit != QUEST_QSVT_BENCH_GENERATOR_COMMIT ||
	    cli.generator_tree != QUEST_QSVT_BENCH_GENERATOR_TREE ||
	    cli.generator_source_inventory_sha256 !=
	        QUEST_QSVT_BENCH_GENERATOR_SOURCE_INVENTORY_SHA256 ||
	    cli.generator_build_identity_sha256 !=
	        QUEST_QSVT_BENCH_GENERATOR_BUILD_IDENTITY_SHA256 ||
	    cli.generator_dependency_identity_sha256 !=
	        QUEST_QSVT_BENCH_GENERATOR_DEPENDENCY_IDENTITY_SHA256 ||
	    !test::nlft_bench::input_bundle::detail::lowercase_hex(
					cli.generator_commit, 40) ||
	    !test::nlft_bench::input_bundle::detail::valid_generator(
					generator_identity(cli)) ||
	    !test::nlft_bench::input_bundle::detail::lowercase_hex(
					cli.generator_binary_sha256, 64)) {
		fmt::print(stderr, "generator identity mismatch\n");
		return 2;
	}
	auto corpus = test::nlft_bench::load_corpus(cli.corpus);
	if (!corpus || corpus->cases.empty()) {
		fmt::print(stderr, "{}\n",
		           corpus ? "input corpus must not be empty" : corpus.error());
		return 2;
	}

	auto filesystem_error = std::error_code{};
	std::filesystem::create_directories(cli.output_root, filesystem_error);
	if (filesystem_error) {
		fmt::print(stderr, "failed to create input bundle root\n");
		return 2;
	}
	auto staging = test::nlft_bench::immutable_io::detail::staging_directory(
			cli.output_root / cli.corpus_sha256);
	if (!staging) {
		fmt::print(stderr, "failed to claim an input bundle staging directory\n");
		return 2;
	}
	auto cleanup = StagingCleanup{.path = *staging};
	for (auto const& item : corpus->cases) {
		auto written = materialize_case(*staging, item, cli);
		if (!written) {
			fmt::print(stderr, "{}: {}\n", item.case_id, written.error());
			return 2;
		}
	}

	auto case_ids = std::vector<std::string>{};
	case_ids.reserve(corpus->cases.size());
	std::ranges::transform(corpus->cases, std::back_inserter(case_ids),
	                       [](auto const& item) { return item.case_id; });
	auto const entries = inventory_tokens(corpus->cases);
	auto const generator = generator_identity(cli);
	auto inventory = test::nlft_bench::input_bundle::Inventory{
			.corpus_sha256 = cli.corpus_sha256,
			.ordered_case_ids_sha256 =
					test::nlft_bench::input_bundle::ordered_identity_sha256(case_ids),
			.ordered_entry_ids_sha256 =
					test::nlft_bench::input_bundle::ordered_identity_sha256(entries),
			.entry_count =
					test::nlft_bench::input_bundle::detail::count_u64(entries.size()),
			.files = {},
			.generator = generator};
	auto files = inventory_files(*staging, cli.corpus_sha256);
	if (!files) {
		fmt::print(stderr, "{}\n", files.error());
		return 2;
	}
	inventory.files = std::move(*files);
	if (auto written = test::nlft_bench::input_bundle::write_inventory(
					*staging, inventory, generator, case_ids, entries);
	    !written) {
		fmt::print(stderr, "{}\n", written.error());
		return 2;
	}

	if (auto valid = validate_complete_bundle(*staging, corpus->cases, cli,
	                                          case_ids, entries);
	    !valid) {
		fmt::print(stderr, "staged input bundle is invalid: {}\n", valid.error());
		return 2;
	}
	if (auto published =
	        publish_complete_bundle(*staging, cli.output_root, cli.corpus_sha256);
	    !published) {
		fmt::print(stderr, "{}\n", published.error());
		return 2;
	}
	if (auto valid = validate_complete_bundle(cli.output_root, corpus->cases, cli,
	                                          case_ids, entries);
	    !valid) {
		fmt::print(stderr, "published input bundle is invalid: {}\n",
		           valid.error());
		return 2;
	}
	return 0;
}
