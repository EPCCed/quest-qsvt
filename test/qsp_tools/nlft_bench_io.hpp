#pragma once

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <expected>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "config/config.hpp"

#include <fmt/format.h>
#include <glaze/glaze.hpp>

#include "nlft_bench_models.hpp"

namespace test::nlft_bench {

inline constexpr std::string_view k_schema_version = "0.1.0";

struct Corpus {
	std::string schema_version;
	std::string campaign_profile;
	std::uint64_t seed = 0;
	std::string generation_timestamp_utc;
	std::vector<CorpusCase> cases;
};

struct ResultRow {
	std::string schema_version = std::string{k_schema_version};
	std::string language = "cpp";
	std::string pipeline;
	std::string case_id;
	std::string status = "ok";
	std::uint64_t duration_ns = 0;
	double completion_error_l2 = 0.0;
	double inlft_error_l2 = 0.0;
	double inlft_error_linf = 0.0;
	std::uint64_t gamma_count = 0;
	std::string message;
	std::map<std::string, std::string> tool_versions;
	std::string timestamp_utc;
	std::uint32_t repeat = 1;
	std::vector<std::uint64_t> duration_samples_ns;
};

inline auto now_utc() -> std::string {
	auto const now = std::chrono::system_clock::now();
	auto const t = std::chrono::system_clock::to_time_t(now);
	std::tm tm{};
#ifdef _WIN32
	gmtime_s(&tm, &t);
#else
	gmtime_r(&t, &tm);
#endif
	char out[32]{};
	std::strftime(out, sizeof(out), "%Y-%m-%dT%H:%M:%SZ", &tm);
	return out;
}

inline auto compiler_string() -> std::string {
#if defined(__clang__)
	return fmt::format("clang-{}.{}.{}", __clang_major__, __clang_minor__,
	                   __clang_patchlevel__);
#elif defined(__GNUC__)
	return fmt::format("gcc-{}.{}.{}", __GNUC__, __GNUC_MINOR__,
	                   __GNUC_PATCHLEVEL__);
#elif defined(_MSC_VER)
	return fmt::format("msvc-{}", _MSC_VER);
#else
	return "unknown";
#endif
}

inline auto tool_versions() -> std::map<std::string, std::string> {
	return {
			{"compiler", compiler_string()},
			{"cpp_standard", std::to_string(__cplusplus)},
			{"quest_qsvt", std::string{quest_qsvt::cmake::project_version}},
			{"eigen", fmt::format("{}.{}.{}", EIGEN_WORLD_VERSION,
	                          EIGEN_MAJOR_VERSION, EIGEN_MINOR_VERSION)},
	};
}

inline auto load_corpus(std::filesystem::path const& path)
		-> std::expected<Corpus, std::string> {
	if (!std::filesystem::exists(path)) {
		return std::unexpected(
				fmt::format("corpus file not found: {}", path.string()));
	}
	Corpus corpus;
	auto err = glz::read_file_json(corpus, path.string(), std::string{});
	if (err) {
		return std::unexpected(glz::format_error(err));
	}
	return corpus;
}

inline auto find_case(Corpus const& corpus, std::string_view case_id)
		-> std::expected<CorpusCase const*, std::string> {
	for (auto const& item : corpus.cases) {
		if (item.case_id == case_id) {
			return &item;
		}
	}
	return std::unexpected(fmt::format("case_id not found: {}", case_id));
}

inline auto append_jsonl(std::filesystem::path const& path,
                         ResultRow const& row)
		-> std::expected<void, std::string> {
	auto encoded = glz::write_json(row);
	if (!encoded) {
		return std::unexpected("failed to serialize result row");
	}

	std::error_code ec;
	auto const parent = path.parent_path();
	if (!parent.empty()) {
		std::filesystem::create_directories(parent, ec);
		if (ec) {
			return std::unexpected(
					fmt::format("failed to create output directories '{}': {}",
			                parent.string(), ec.message()));
		}
	}

	std::ofstream out(path, std::ios::out | std::ios::app);
	if (!out.is_open()) {
		return std::unexpected(fmt::format("failed to open output '{}': {}",
		                                   path.string(), std::strerror(errno)));
	}
	out << *encoded << '\n';
	if (!out.good()) {
		return std::unexpected(
				fmt::format("failed to write output '{}': write error", path.string()));
	}
	return {};
}

}  // namespace test::nlft_bench

namespace glz {

template <>
struct meta<test::nlft_bench::CorpusCase> {
	using T = test::nlft_bench::CorpusCase;
	static constexpr auto value = object("case_id",
	                                     &T::case_id,
	                                     "family",
	                                     &T::family,
	                                     "source_basis",
	                                     &T::source_basis,
	                                     "source_parameters",
	                                     &T::source_parameters,
	                                     "source_minimum_order",
	                                     &T::source_minimum_order,
	                                     "source_coefficients_real",
	                                     &T::source_coefficients_real,
	                                     "source_coefficients_imag",
	                                     &T::source_coefficients_imag,
	                                     "canonical_coefficients_real",
	                                     &T::canonical_coefficients_real,
	                                     "canonical_coefficients_imag",
	                                     &T::canonical_coefficients_imag,
	                                     "canonical_minimum_order",
	                                     &T::canonical_minimum_order,
	                                     "degree",
	                                     &T::degree,
	                                     "eta_target",
	                                     &T::eta_target,
	                                     "sup_norm_estimate",
	                                     &T::sup_norm_estimate,
	                                     "tags",
	                                     &T::tags);
};

template <>
struct meta<test::nlft_bench::Corpus> {
	using T = test::nlft_bench::Corpus;
	static constexpr auto value = object("schema_version",
	                                     &T::schema_version,
	                                     "campaign_profile",
	                                     &T::campaign_profile,
	                                     "seed",
	                                     &T::seed,
	                                     "generation_timestamp_utc",
	                                     &T::generation_timestamp_utc,
	                                     "cases",
	                                     &T::cases);
};

template <>
struct meta<test::nlft_bench::ResultRow> {
	using T = test::nlft_bench::ResultRow;
	static constexpr auto value = object("schema_version",
	                                     &T::schema_version,
	                                     "language",
	                                     &T::language,
	                                     "pipeline",
	                                     &T::pipeline,
	                                     "case_id",
	                                     &T::case_id,
	                                     "status",
	                                     &T::status,
	                                     "duration_ns",
	                                     &T::duration_ns,
	                                     "completion_error_l2",
	                                     &T::completion_error_l2,
	                                     "inlft_error_l2",
	                                     &T::inlft_error_l2,
	                                     "inlft_error_linf",
	                                     &T::inlft_error_linf,
	                                     "gamma_count",
	                                     &T::gamma_count,
	                                     "message",
	                                     &T::message,
	                                     "tool_versions",
	                                     &T::tool_versions,
	                                     "timestamp_utc",
	                                     &T::timestamp_utc,
	                                     "repeat",
	                                     &T::repeat,
	                                     "duration_samples_ns",
	                                     &T::duration_samples_ns);
};

}  // namespace glz
