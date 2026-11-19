#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glaze/glaze.hpp>

#include "nlft_bench_contract.hpp"
#include "nlft_bench_exchange.hpp"
#include "nlft_bench_file_io.hpp"

namespace test::nlft_bench::input_bundle {

inline constexpr auto schema_version = "nlft-input-1";
inline constexpr auto maximum_evidence_bytes = std::size_t{64} << 10U;
inline constexpr auto maximum_inventory_bytes = std::size_t{16} << 20U;
inline constexpr auto independent_reference_authority =
		"independent-direct-recurrence-v1";
inline constexpr auto attested_reference_authority = "attested-current-api-v1";
inline constexpr auto inventory_schema_version = "nlft-input-bundle-1";

struct GeneratorIdentity {
	std::string implementation_id;
	std::string commit;
	std::string tree;
	std::string source_inventory_sha256;
	std::string build_identity_sha256;
	std::string dependency_identity_sha256;
	std::string binary_sha256;
	std::string stamp_sha256;
	friend auto operator==(GeneratorIdentity const&, GeneratorIdentity const&)
			-> bool = default;
};

struct ExpectedFailure {
	std::string stage;
	std::string code;
	bool admission = false;
	friend auto operator==(ExpectedFailure const&, ExpectedFailure const&)
			-> bool = default;
};

struct Evidence {
	std::string schema_version = input_bundle::schema_version;
	exchange::Identity identity;
	std::string input_sha256;
	std::optional<std::string> reference_sha256;
	std::optional<std::string> reference_authority;
	std::optional<CompletionResourceEvidence> resource_policy;
	std::optional<ExpectedFailure> expected_failure;
	GeneratorIdentity generator;
	friend auto operator==(Evidence const&, Evidence const&) -> bool = default;
};

struct LoadedEntry {
	Evidence evidence;
	exchange::Input input;
	std::optional<exchange::Input> reference;
};

struct FileRecord {
	std::string path;
	std::string sha256;
	friend auto operator==(FileRecord const&, FileRecord const&)
			-> bool = default;
};

struct Inventory {
	std::string schema_version = inventory_schema_version;
	std::string corpus_sha256;
	std::string ordered_case_ids_sha256;
	std::string ordered_entry_ids_sha256;
	std::uint64_t entry_count = 0;
	std::vector<FileRecord> files;
	GeneratorIdentity generator;
	friend auto operator==(Inventory const&, Inventory const&) -> bool = default;
};

}  // namespace test::nlft_bench::input_bundle

namespace glz {

template <>
struct meta<test::nlft_bench::exchange::Identity> {
	using T = test::nlft_bench::exchange::Identity;
	static constexpr auto value = object("corpus_sha256",
	                                     &T::corpus_sha256,
	                                     "case_id",
	                                     &T::case_id,
	                                     "scope_id",
	                                     &T::scope_id,
	                                     "degree",
	                                     &T::degree);
};

template <>
struct meta<test::nlft_bench::CompletionResourceEvidence> {
	using T = test::nlft_bench::CompletionResourceEvidence;
	static constexpr auto value = object("policy_id",
	                                     &T::policy_id,
	                                     "admitted",
	                                     &T::admitted,
	                                     "logical_work",
	                                     &T::logical_work,
	                                     "work_limit",
	                                     &T::work_limit,
	                                     "workspace_limit_bytes",
	                                     &T::workspace_limit_bytes);
};

template <>
struct meta<test::nlft_bench::input_bundle::GeneratorIdentity> {
	using T = test::nlft_bench::input_bundle::GeneratorIdentity;
	static constexpr auto value = object("implementation_id",
	                                     &T::implementation_id,
	                                     "commit",
	                                     &T::commit,
	                                     "tree",
	                                     &T::tree,
	                                     "source_inventory_sha256",
	                                     &T::source_inventory_sha256,
	                                     "build_identity_sha256",
	                                     &T::build_identity_sha256,
	                                     "dependency_identity_sha256",
	                                     &T::dependency_identity_sha256,
	                                     "binary_sha256",
	                                     &T::binary_sha256,
	                                     "stamp_sha256",
	                                     &T::stamp_sha256);
};

template <>
struct meta<test::nlft_bench::input_bundle::ExpectedFailure> {
	using T = test::nlft_bench::input_bundle::ExpectedFailure;
	static constexpr auto value =
			object("stage", &T::stage, "code", &T::code, "admission", &T::admission);
};

template <>
struct meta<test::nlft_bench::input_bundle::Evidence> {
	using T = test::nlft_bench::input_bundle::Evidence;
	static constexpr auto value = object("schema_version",
	                                     &T::schema_version,
	                                     "identity",
	                                     &T::identity,
	                                     "input_sha256",
	                                     &T::input_sha256,
	                                     "reference_sha256",
	                                     &T::reference_sha256,
	                                     "reference_authority",
	                                     &T::reference_authority,
	                                     "resource_policy",
	                                     &T::resource_policy,
	                                     "expected_failure",
	                                     &T::expected_failure,
	                                     "generator",
	                                     &T::generator);
};

template <>
struct meta<test::nlft_bench::input_bundle::FileRecord> {
	using T = test::nlft_bench::input_bundle::FileRecord;
	static constexpr auto value = object("path", &T::path, "sha256", &T::sha256);
};

template <>
struct meta<test::nlft_bench::input_bundle::Inventory> {
	using T = test::nlft_bench::input_bundle::Inventory;
	static constexpr auto value = object("schema_version",
	                                     &T::schema_version,
	                                     "corpus_sha256",
	                                     &T::corpus_sha256,
	                                     "ordered_case_ids_sha256",
	                                     &T::ordered_case_ids_sha256,
	                                     "ordered_entry_ids_sha256",
	                                     &T::ordered_entry_ids_sha256,
	                                     "entry_count",
	                                     &T::entry_count,
	                                     "files",
	                                     &T::files,
	                                     "generator",
	                                     &T::generator);
};

}  // namespace glz

namespace test::nlft_bench::input_bundle {

[[nodiscard]] inline auto evidence_path(std::filesystem::path const& root,
                                        exchange::Identity const& identity)
		-> std::filesystem::path {
	auto result = exchange::input_path(root, identity);
	result.replace_extension("evidence.json");
	return result;
}

[[nodiscard]] inline auto inventory_path(std::filesystem::path const& root,
                                         std::string_view corpus_sha256)
		-> std::filesystem::path {
	return root / std::string{corpus_sha256} / "bundle.json";
}

namespace detail {

[[nodiscard]] constexpr auto count_u64(std::size_t value) noexcept
		-> std::uint64_t {
	if constexpr (sizeof(std::size_t) == sizeof(std::uint64_t)) {
		return value;
	} else {
		return static_cast<std::uint64_t>(value);
	}
}

[[nodiscard]] inline auto lowercase_hex(std::string_view value,
                                        std::size_t size) noexcept -> bool {
	return value.size() == size && std::ranges::all_of(value, [](char ch) {
					 return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
				 });
}

[[nodiscard]] inline auto printable(std::string_view value) noexcept -> bool {
	return !value.empty() && std::ranges::all_of(value, [](unsigned char ch) {
		return ch >= 0x21U && ch <= 0x7eU;
	});
}

[[nodiscard]] inline auto valid_generator(
		GeneratorIdentity const& value) noexcept -> bool {
	return value.implementation_id == "native-input-generator" &&
	       lowercase_hex(value.commit, 40) && lowercase_hex(value.tree, 40) &&
	       lowercase_hex(value.source_inventory_sha256, 64) &&
	       lowercase_hex(value.build_identity_sha256, 64) &&
	       lowercase_hex(value.dependency_identity_sha256, 64) &&
	       lowercase_hex(value.binary_sha256, 64) &&
	       lowercase_hex(value.stamp_sha256, 64);
}

[[nodiscard]] inline auto portable_relative_path(std::string_view value)
		-> bool {
	if (value.empty() || value.front() == '/' || value.back() == '/' ||
	    value.contains("//") || value.contains('\\') || value.contains('\0')) {
		return false;
	}
	if (!std::ranges::all_of(value, [](unsigned char ch) {
				return (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') ||
				       (ch >= 'a' && ch <= 'z') || ch == '_' || ch == '-' ||
				       ch == '.' || ch == '/';
			})) {
		return false;
	}
	for (auto first = value.begin(); first != value.end();) {
		auto const last = std::find(first, value.end(), '/');
		auto const component = std::string_view{first, last};
		if (component == "." || component == "..") {
			return false;
		}
		first = last == value.end() ? last : std::next(last);
	}
	return true;
}

[[nodiscard]] inline auto valid_resource_policy(
		CompletionResourceEvidence const& policy,
		exchange::Identity const& identity) -> bool {
	if (identity.degree > std::numeric_limits<int>::max() ||
	    policy.policy_id != common_weiss_policy_id(recommended_tolerance(
															static_cast<int>(identity.degree))) ||
	    policy.work_limit != common_weiss_max_work ||
	    policy.workspace_limit_bytes != common_weiss_max_workspace_bytes) {
		return false;
	}
	if (!policy.admitted.has_value()) {
		return false;
	}
	if (*policy.admitted) {
		return policy.logical_work && *policy.logical_work > 0 &&
		       *policy.logical_work <= policy.work_limit;
	}
	return !policy.logical_work;
}

[[nodiscard]] inline auto validate(Evidence const& evidence,
                                   exchange::Identity const& expected_identity,
                                   GeneratorIdentity const& expected_generator)
		-> std::expected<void, std::string> {
	auto const paired_reference = evidence.reference_sha256.has_value() ==
	                              evidence.reference_authority.has_value();
	if (evidence.schema_version != schema_version ||
	    evidence.identity != expected_identity ||
	    !lowercase_hex(evidence.input_sha256, 64) ||
	    !valid_generator(evidence.generator) ||
	    evidence.generator != expected_generator || !paired_reference ||
	    (evidence.reference_sha256 &&
	     !lowercase_hex(*evidence.reference_sha256, 64)) ||
	    (evidence.reference_authority &&
	     *evidence.reference_authority != independent_reference_authority &&
	     *evidence.reference_authority != attested_reference_authority) ||
	    (evidence.resource_policy &&
	     !valid_resource_policy(*evidence.resource_policy, evidence.identity)) ||
	    (evidence.expected_failure &&
	     (!evidence.expected_failure->admission ||
	      !printable(evidence.expected_failure->stage) ||
	      !printable(evidence.expected_failure->code)))) {
		return std::unexpected("input evidence identity or policy is invalid");
	}
	return {};
}

[[nodiscard]] inline auto validate_shape(
		Evidence const& evidence,
		exchange::Input const& input,
		std::optional<exchange::Input> const& reference)
		-> std::expected<void, std::string> {
	auto const scope = std::string_view{evidence.identity.scope_id};
	if (evidence.expected_failure) {
		auto const expected_input =
				((scope == "full_pipeline" || scope == "full_pipeline_numerical") &&
				 std::holds_alternative<exchange::SolverTarget>(input)) ||
				(scope != "forward_only" && scope != "full_pipeline" &&
				 scope != "full_pipeline_numerical" &&
				 std::holds_alternative<exchange::Target>(input));
		if (!expected_input || reference || evidence.reference_sha256 ||
		    !evidence.resource_policy ||
		    evidence.resource_policy->admitted != false) {
			return std::unexpected(
					"expected-failure evidence disagrees with the input shape");
		}
		return {};
	}
	if (scope == "inverse_only") {
		if (!std::holds_alternative<exchange::ScatteringPair>(input) || reference ||
		    !evidence.resource_policy ||
		    evidence.resource_policy->admitted != true) {
			return std::unexpected("successful inverse input shape is invalid");
		}
		return {};
	}
	if (scope == "forward_only") {
		if (!std::holds_alternative<exchange::Gamma>(input) || !reference ||
		    !std::holds_alternative<exchange::ScatteringPair>(*reference) ||
		    evidence.resource_policy || !evidence.reference_authority) {
			return std::unexpected("forward input/reference shape is invalid");
		}
		return {};
	}
	if (scope == "completion_inverse" || scope == "validated_roundtrip") {
		if (!std::holds_alternative<exchange::Target>(input) || reference ||
		    evidence.resource_policy) {
			return std::unexpected("completion input shape is invalid");
		}
		return {};
	}
	if ((scope == "full_pipeline" || scope == "full_pipeline_numerical")) {
		if (!std::holds_alternative<exchange::SolverTarget>(input) || reference ||
		    evidence.resource_policy) {
			return std::unexpected("solver input shape is invalid");
		}
		return {};
	}
	return std::unexpected("unknown input scope");
}

[[nodiscard]] inline auto canonical_json(Evidence const& evidence)
		-> std::expected<std::string, std::string> {
	auto encoded = glz::write<glz::opts{.skip_null_members = false}>(evidence);
	if (!encoded) {
		return std::unexpected("failed to encode input evidence");
	}
	encoded->push_back('\n');
	return *encoded;
}

template <typename Value>
[[nodiscard]] inline auto canonical_document(Value const& value)
		-> std::expected<std::string, std::string> {
	auto encoded = glz::write<glz::opts{.skip_null_members = false}>(value);
	if (!encoded) {
		return std::unexpected("failed to encode canonical input document");
	}
	encoded->push_back('\n');
	return *encoded;
}

[[nodiscard]] inline auto decode_canonical(std::span<std::byte const> bytes)
		-> std::expected<Evidence, std::string> {
	auto encoded =
			std::string{reinterpret_cast<char const*>(bytes.data()), bytes.size()};
	auto evidence = Evidence{};
	auto const error =
			glz::read<glz::opts{.error_on_unknown_keys = true,
			                    .skip_null_members = false,
			                    .error_on_missing_keys = true}>(evidence, encoded);
	if (error) {
		return std::unexpected(glz::format_error(error, encoded));
	}
	auto canonical = canonical_json(evidence);
	if (!canonical || *canonical != encoded) {
		return std::unexpected(
				"input evidence is not the exact canonical JSON encoding");
	}
	return evidence;
}

}  // namespace detail

[[nodiscard]] inline auto ordered_identity_sha256(
		std::span<std::string const> identities) -> std::string {
	auto const owned =
			std::vector<std::string>{identities.begin(), identities.end()};
	auto encoded = glz::write<glz::opts{}>(owned);
	if (!encoded) {
		return {};
	}
	return exchange::sha256_hex(
			std::as_bytes(std::span{encoded->data(), encoded->size()}));
}

[[nodiscard]] inline auto validate_inventory(
		Inventory const& inventory,
		std::string_view corpus_sha256,
		GeneratorIdentity const& generator,
		std::span<std::string const> ordered_case_ids,
		std::span<std::string const> ordered_entry_ids)
		-> std::expected<void, std::string> {
	if (ordered_case_ids.empty() || ordered_entry_ids.empty()) {
		return std::unexpected("input inventory cannot describe an empty bundle");
	}
	if constexpr (std::numeric_limits<std::size_t>::digits >
	              std::numeric_limits<std::uint64_t>::digits) {
		if (ordered_entry_ids.size() > std::numeric_limits<std::uint64_t>::max()) {
			return std::unexpected("input inventory entry count overflows uint64");
		}
	}
	auto const expected_count = detail::count_u64(ordered_entry_ids.size());
	auto const files_valid =
			!inventory.files.empty() &&
			std::ranges::is_sorted(inventory.files, {}, &FileRecord::path) &&
			std::ranges::adjacent_find(inventory.files, {}, &FileRecord::path) ==
					inventory.files.end() &&
			std::ranges::all_of(inventory.files, [](auto const& file) {
				auto const path = std::filesystem::path{file.path};
				return detail::portable_relative_path(file.path) &&
				       !path.is_absolute() &&
				       std::ranges::find(path, std::filesystem::path{".."}) ==
				           path.end() &&
				       detail::lowercase_hex(file.sha256, 64);
			});
	if (inventory.schema_version != inventory_schema_version || !files_valid ||
	    inventory.corpus_sha256 != corpus_sha256 ||
	    !detail::lowercase_hex(inventory.corpus_sha256, 64) ||
	    inventory.ordered_case_ids_sha256 !=
	        ordered_identity_sha256(ordered_case_ids) ||
	    inventory.ordered_entry_ids_sha256 !=
	        ordered_identity_sha256(ordered_entry_ids) ||
	    inventory.entry_count != expected_count ||
	    inventory.generator != generator || !detail::valid_generator(generator)) {
		return std::unexpected("input inventory identity is invalid");
	}
	return {};
}

[[nodiscard]] inline auto write_inventory(
		std::filesystem::path const& root,
		Inventory const& inventory,
		GeneratorIdentity const& generator,
		std::span<std::string const> case_ids,
		std::span<std::string const> entry_ids)
		-> std::expected<void, std::string> {
	if (auto valid = validate_inventory(inventory, inventory.corpus_sha256,
	                                    generator, case_ids, entry_ids);
	    !valid) {
		return valid;
	}
	auto encoded = detail::canonical_document(inventory);
	if (!encoded) {
		return std::unexpected(encoded.error());
	}
	auto const published =
			file_io::write_atomic(inventory_path(root, inventory.corpus_sha256),
			                      *encoded, file_io::Overwrite::No);
	if (!published) {
		return std::unexpected("failed to publish input inventory");
	}
	return {};
}

[[nodiscard]] inline auto read_inventory(std::filesystem::path const& root,
                                         std::string_view corpus_sha256,
                                         GeneratorIdentity const& generator,
                                         std::span<std::string const> case_ids,
                                         std::span<std::string const> entry_ids)
		-> std::expected<Inventory, std::string> {
	auto bytes = file_io::read_bounded(inventory_path(root, corpus_sha256),
	                                   maximum_inventory_bytes);
	if (!bytes) {
		return std::unexpected("failed to read bounded input inventory");
	}
	auto encoded =
			std::string{reinterpret_cast<char const*>(bytes->data()), bytes->size()};
	auto inventory = Inventory{};
	auto const error =
			glz::read<glz::opts{.error_on_unknown_keys = true,
			                    .skip_null_members = false,
			                    .error_on_missing_keys = true}>(inventory, encoded);
	if (error) {
		return std::unexpected(glz::format_error(error, encoded));
	}
	auto canonical = detail::canonical_document(inventory);
	if (!canonical || *canonical != encoded) {
		return std::unexpected("input inventory is not canonical JSON");
	}
	if (auto valid = validate_inventory(inventory, corpus_sha256, generator,
	                                    case_ids, entry_ids);
	    !valid) {
		return std::unexpected("input inventory identity is invalid");
	}
	return inventory;
}

[[nodiscard]] inline auto write(std::filesystem::path const& root,
                                Evidence const& evidence,
                                GeneratorIdentity const& generator)
		-> std::expected<void, std::string> {
	if (auto valid = detail::validate(evidence, evidence.identity, generator);
	    !valid) {
		return valid;
	}
	auto encoded = detail::canonical_json(evidence);
	if (!encoded) {
		return std::unexpected(encoded.error());
	}
	auto const published = file_io::write_atomic(
			evidence_path(root, evidence.identity), *encoded, file_io::Overwrite::No);
	if (!published) {
		return std::unexpected(published.error() == file_io::Error::ExistingOutput
															 ? "input evidence already exists"
															 : "failed to publish input evidence");
	}
	return {};
}

[[nodiscard]] inline auto read(std::filesystem::path const& root,
                               exchange::Identity const& expected_identity,
                               GeneratorIdentity const& expected_generator)
		-> std::expected<Evidence, std::string> {
	auto bytes = file_io::read_bounded(evidence_path(root, expected_identity),
	                                   maximum_evidence_bytes);
	if (!bytes) {
		return std::unexpected("failed to read bounded input evidence");
	}
	auto evidence = detail::decode_canonical(*bytes);
	if (!evidence) {
		return std::unexpected(evidence.error());
	}
	if (auto valid =
	        detail::validate(*evidence, expected_identity, expected_generator);
	    !valid) {
		return std::unexpected(valid.error());
	}
	return evidence;
}

[[nodiscard]] inline auto load(std::filesystem::path const& root,
                               exchange::Identity const& expected_identity,
                               GeneratorIdentity const& expected_generator)
		-> std::expected<LoadedEntry, std::string> {
	auto evidence = read(root, expected_identity, expected_generator);
	if (!evidence) {
		return std::unexpected(evidence.error());
	}
	auto input = exchange::read_file(
			exchange::input_path(root, expected_identity), expected_identity);
	if (!input || input->second != evidence->input_sha256) {
		return std::unexpected("common input hash disagrees with evidence");
	}
	auto reference = std::optional<exchange::Input>{};
	if (evidence->reference_sha256) {
		auto loaded_reference = exchange::read_file(
				exchange::input_path(root, expected_identity, "reference"),
				expected_identity);
		if (!loaded_reference ||
		    loaded_reference->second != *evidence->reference_sha256) {
			return std::unexpected("reference hash disagrees with evidence");
		}
		reference = std::move(loaded_reference->first);
	}
	if (auto valid = detail::validate_shape(*evidence, input->first, reference);
	    !valid) {
		return std::unexpected(valid.error());
	}
	return LoadedEntry{.evidence = std::move(*evidence),
	                   .input = std::move(input->first),
	                   .reference = std::move(reference)};
}

}  // namespace test::nlft_bench::input_bundle
