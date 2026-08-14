#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <fmt/format.h>

#include "nlft.hpp"
#include "nlft_bench_io.hpp"
#include "weiss.hpp"

namespace test::nlft_bench {

enum class Scope : std::uint8_t {
	InverseOnly,
	CompletionInverse,
	ValidatedRoundtrip,
	Solver,
};

enum class SolverRoute : std::uint8_t { Phases, Controls };

struct SampleStatistics {
	std::uint64_t median_ns = 0;
	std::uint64_t mad_ns = 0;
};

struct WorkItem {
	std::size_t case_index = 0;
	Scope scope = Scope::InverseOnly;
};

struct BuildCutoffs {
	std::uint32_t nlft_coefficients = 0;
	std::uint32_t weiss_pointwise = 0;
	std::uint32_t weiss_residual_pairs = 0;
};

struct RowContext {
	std::string run_id;
	Implementation implementation;
	CorpusEvidence corpus;
	std::string provenance_sha256;
	std::string build_stamp_sha256;
	bool openmp_available = false;
	std::optional<std::uint32_t> requested_threads;
	std::uint32_t effective_max_threads = 1;
	std::optional<BuildCutoffs> cutoffs;
};

#ifndef QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256
#define QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256 \
	"0000000000000000000000000000000000000000000000000000000000000000"
#endif

struct BuildDescription {
	std::string schema_version;
	std::string build_identity_sha256;
	std::string api_generation;
	std::string project_version;
	bool openmp_compiled = false;
	bool uses_openmp = false;
	std::optional<BuildCutoffs> cutoffs;
	std::uint64_t cplusplus = 0;
};

[[nodiscard]] inline auto current_build_description() -> BuildDescription {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	constexpr auto api_generation = "0.3";
	constexpr auto openmp_compiled = false;
#else
	constexpr auto api_generation = "0.4";
#if defined(_OPENMP)
	constexpr auto openmp_compiled = true;
#else
	constexpr auto openmp_compiled = false;
#endif
#endif
	return BuildDescription{
			.schema_version = "0.1.0",
			.build_identity_sha256 = QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256,
			.api_generation = api_generation,
			.project_version = std::string{quest_qsvt::cmake::project_version},
			.openmp_compiled = openmp_compiled,
			.uses_openmp =
#if defined(QUEST_QSVT_BENCH_API_0_3)
					false,
#else
					qsp_tools::detail::task_runtime::uses_openmp(),
#endif
			.cutoffs =
#if defined(QUEST_QSVT_BENCH_API_0_3)
					std::nullopt,
#else
					BuildCutoffs{
							.nlft_coefficients = static_cast<std::uint32_t>(
									qsp_tools::nlft::details::task_coefficient_cutoff),
							.weiss_pointwise = static_cast<std::uint32_t>(
									qsp_tools::weiss::details::pointwise_task_cutoff),
							.weiss_residual_pairs = static_cast<std::uint32_t>(
									qsp_tools::weiss::details::residual_pair_task_cutoff)},
#endif
			.cplusplus = __cplusplus,
	};
}

[[nodiscard]] constexpr auto all_scopes() noexcept -> std::array<Scope, 4> {
	return {Scope::InverseOnly, Scope::CompletionInverse,
	        Scope::ValidatedRoundtrip, Scope::Solver};
}

[[nodiscard]] constexpr auto scope_name(Scope scope) noexcept
		-> std::string_view {
	switch (scope) {
		case Scope::InverseOnly:
			return "inverse_only";
		case Scope::CompletionInverse:
			return "completion_inverse";
		case Scope::ValidatedRoundtrip:
			return "validated_roundtrip";
		case Scope::Solver:
			return "solver";
	}
	return {};
}

[[nodiscard]] constexpr auto parse_scope(std::string_view name) noexcept
		-> std::optional<Scope> {
	for (auto const scope : all_scopes()) {
		if (scope_name(scope) == name) {
			return scope;
		}
	}
	return std::nullopt;
}

template <typename Range>
[[nodiscard]] auto sample_statistics(Range const& samples) -> SampleStatistics {
	auto sorted = std::vector<std::uint64_t>{samples.begin(), samples.end()};
	if (sorted.empty()) {
		return {};
	}
	std::ranges::sort(sorted);
	auto const median = sorted[sorted.size() / 2];
	auto deviations = std::vector<std::uint64_t>{};
	deviations.reserve(sorted.size());
	std::ranges::transform(
			sorted, std::back_inserter(deviations), [median](std::uint64_t value) {
				return value >= median ? value - median : median - value;
			});
	std::ranges::sort(deviations);
	return {.median_ns = median, .mad_ns = deviations[deviations.size() / 2]};
}

[[nodiscard]] inline auto solver_route(CorpusCase const& item) noexcept
		-> SolverRoute {
	if (item.canonical_coefficients_real.size() !=
	    item.canonical_coefficients_imag.size()) {
		return SolverRoute::Controls;
	}

	auto parity = std::optional<int>{};
	for (auto index = std::size_t{0};
	     index < item.canonical_coefficients_real.size(); ++index) {
		if (item.canonical_coefficients_imag[index] != 0.0) {
			return SolverRoute::Controls;
		}
		if (item.canonical_coefficients_real[index] == 0.0) {
			continue;
		}
		auto const exponent =
				static_cast<std::int64_t>(item.canonical_minimum_order) +
				static_cast<std::int64_t>(index);
		auto const coefficient_parity = static_cast<int>((exponent % 2 + 2) % 2);
		if (parity.has_value() && *parity != coefficient_parity) {
			return SolverRoute::Controls;
		}
		parity = coefficient_parity;
	}
	return parity.has_value() ? SolverRoute::Phases : SolverRoute::Controls;
}

[[nodiscard]] inline auto build_solver_polynomial(CorpusCase const& item,
                                                  SolverRoute route)
		-> std::expected<poly_variant, std::string> {
	auto canonical = build_case_polynomial(item, "canonical");
	if (!canonical || route == SolverRoute::Phases) {
		return canonical;
	}
	auto analytic = to_laurent(*canonical);
	if (!analytic) {
		return std::unexpected(analytic.error());
	}
	return poly_variant{std::move(*analytic)};
}

[[nodiscard]] inline auto execution_phases(Scope scope, SolverRoute route)
		-> std::vector<std::string> {
	switch (scope) {
		case Scope::InverseOnly:
			return {"weiss_setup", "inverse_nlft"};
		case Scope::CompletionInverse:
			return {"weiss_completion", "inverse_nlft"};
		case Scope::ValidatedRoundtrip:
			return {"weiss_completion", "inverse_nlft", "forward_nlft", "validation"};
		case Scope::Solver:
			return {"disc_norm_admission", "weiss_completion", "inverse_nlft",
			        "forward_nlft",
			        route == SolverRoute::Phases ? "phase_synthesis"
			                                     : "control_synthesis"};
	}
	return {};
}

[[nodiscard]] inline auto make_result_row(RowContext const& context,
                                          CorpusCase const& item,
                                          Scope scope,
                                          SolverRoute route,
                                          std::string timestamp) -> ResultRow {
	return ResultRow{
			.schema_version = std::string{k_schema_version},
			.run_id = context.run_id,
			.implementation = context.implementation,
			.corpus = context.corpus,
			.case_id = item.case_id,
			.family = item.family,
			.source_basis = item.source_basis,
			.degree = item.degree,
			.scope = std::string{scope_name(scope)},
			.mode = "canonical",
			.status = "ok",
			.error_stage = std::nullopt,
			.duration_ns = std::nullopt,
			.median_ns = std::nullopt,
			.mad_ns = std::nullopt,
			.warmup_count = 1,
			.sample_count = 5,
			.duration_samples_ns = {},
			.execution_route =
					{.openmp_available = context.openmp_available,
	         .requested_threads = context.requested_threads,
	         .effective_max_threads = context.effective_max_threads,
	         .task_cutoff_coefficients = context.cutoffs.transform(
							 [](auto const& value) { return value.nlft_coefficients; }),
	         .weiss_pointwise_cutoff = context.cutoffs.transform(
							 [](auto const& value) { return value.weiss_pointwise; }),
	         .weiss_residual_pair_cutoff = context.cutoffs.transform(
							 [](auto const& value) { return value.weiss_residual_pairs; }),
	         .phases = execution_phases(scope, route)},
			.metrics = std::nullopt,
			.provenance_sha256 = context.provenance_sha256,
			.build_stamp_sha256 = context.build_stamp_sha256,
			.timestamp_utc = std::move(timestamp),
	};
}

inline auto finish_success(ResultRow& row,
                           std::vector<std::uint64_t> samples,
                           BenchMetrics metrics) -> void {
	auto const stats = sample_statistics(samples);
	row.status = "ok";
	row.error_stage = std::nullopt;
	row.duration_ns = stats.median_ns;
	row.median_ns = stats.median_ns;
	row.mad_ns = stats.mad_ns;
	row.duration_samples_ns = std::move(samples);
	row.metrics = std::move(metrics);
}

inline auto finish_error(ResultRow& row, std::string stage) -> void {
	row.status = "error";
	row.error_stage = std::move(stage);
	row.duration_ns = std::nullopt;
	row.median_ns = std::nullopt;
	row.mad_ns = std::nullopt;
	row.duration_samples_ns.clear();
	row.metrics = std::nullopt;
}

[[nodiscard]] inline auto finish_expected_invalid(ResultRow& row,
                                                  StageError const& error)
		-> bool {
	finish_error(row, error.stage);
	return !error.is_admission;
}

inline auto finish_unsupported(ResultRow& row) -> void {
	finish_error(row, "environment");
	row.status = "unsupported";
}

[[nodiscard]] inline auto work_plan_line(std::string_view case_id,
                                         Scope scope,
                                         SolverRoute route) -> std::string {
	return fmt::format("{}\t{}\t{}", case_id, scope_name(scope),
	                   route == SolverRoute::Phases ? "phases" : "controls");
}

[[nodiscard]] inline auto environment_error(
		bool openmp_available,
		std::optional<std::uint32_t> requested_threads,
		std::uint32_t effective_max_threads,
		bool dynamic_threads_enabled) -> std::optional<std::string> {
	if (!openmp_available && requested_threads.has_value()) {
		return "serial configurations must not request OpenMP threads";
	}
	if (!openmp_available) {
		return std::nullopt;
	}
	if (!requested_threads.has_value()) {
		return "OpenMP configurations require --requested-threads";
	}
	if (dynamic_threads_enabled) {
		return "OMP_DYNAMIC must be FALSE";
	}
	if (effective_max_threads < *requested_threads) {
		return "effective OpenMP thread capacity is below the request";
	}
	if (effective_max_threads != *requested_threads) {
		return "effective OpenMP thread capacity differs from the request";
	}
	return std::nullopt;
}

[[nodiscard]] inline auto has_analytic_noncontractivity_evidence(
		CorpusCase const& item) noexcept -> bool {
	return item.sup_norm_estimate > 1.0;
}

[[nodiscard]] inline auto expects_admission_error(CorpusCase const& item,
                                                  Scope scope,
                                                  SolverRoute route) noexcept
		-> bool {
	return has_analytic_noncontractivity_evidence(item) &&
	       (scope != Scope::Solver || route == SolverRoute::Controls);
}

[[nodiscard]] inline auto select_work(Corpus const& corpus,
                                      std::optional<std::string_view> case_id,
                                      std::optional<Scope> selected_scope)
		-> std::expected<std::vector<WorkItem>, std::string> {
	auto selected_case = std::optional<std::size_t>{};
	if (case_id.has_value()) {
		for (auto index = std::size_t{0}; index < corpus.cases.size(); ++index) {
			if (corpus.cases[index].case_id == *case_id) {
				selected_case = index;
				break;
			}
		}
		if (!selected_case.has_value()) {
			return std::unexpected(fmt::format("case_id not found: {}", *case_id));
		}
	}

	auto work = std::vector<WorkItem>{};
	for (auto case_index = std::size_t{0}; case_index < corpus.cases.size();
	     ++case_index) {
		if (selected_case.has_value() && case_index != *selected_case) {
			continue;
		}
		for (auto const scope : all_scopes()) {
			if (!selected_scope.has_value() || scope == *selected_scope) {
				work.push_back({.case_index = case_index, .scope = scope});
			}
		}
	}
	return work;
}

namespace detail {

class Sha256 final {
 public:
	auto update(std::span<std::uint8_t const> bytes) noexcept -> void {
		for (auto const byte : bytes) {
			buffer_[buffer_size_++] = byte;
			if (buffer_size_ == buffer_.size()) {
				transform();
				bit_count_ += 512;
				buffer_size_ = 0;
			}
		}
	}

	[[nodiscard]] auto finish() noexcept -> std::array<std::uint8_t, 32> {
		bit_count_ += static_cast<std::uint64_t>(buffer_size_) * 8;
		buffer_[buffer_size_++] = 0x80;
		if (buffer_size_ > 56) {
			while (buffer_size_ < buffer_.size()) {
				buffer_[buffer_size_++] = 0;
			}
			transform();
			buffer_size_ = 0;
		}
		while (buffer_size_ < 56) {
			buffer_[buffer_size_++] = 0;
		}
		for (auto shift = 56; shift >= 0; shift -= 8) {
			buffer_[buffer_size_++] =
					static_cast<std::uint8_t>(bit_count_ >> static_cast<unsigned>(shift));
		}
		transform();

		auto digest = std::array<std::uint8_t, 32>{};
		for (auto index = std::size_t{0}; index < state_.size(); ++index) {
			for (auto byte_index = std::size_t{0}; byte_index < 4; ++byte_index) {
				digest[index * 4 + byte_index] = static_cast<std::uint8_t>(
						state_[index] >> static_cast<unsigned>(24 - byte_index * 8));
			}
		}
		return digest;
	}

 private:
	static constexpr auto constants_ = std::array<std::uint32_t, 64>{
			0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU,
			0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U, 0xd807aa98U, 0x12835b01U,
			0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U,
			0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
			0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U,
			0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U,
			0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
			0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
			0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U,
			0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U, 0x1e376c08U,
			0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU,
			0x682e6ff3U, 0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
			0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U};

	static constexpr auto choose(std::uint32_t x,
	                             std::uint32_t y,
	                             std::uint32_t z) noexcept -> std::uint32_t {
		return (x & y) ^ (~x & z);
	}
	static constexpr auto majority(std::uint32_t x,
	                               std::uint32_t y,
	                               std::uint32_t z) noexcept -> std::uint32_t {
		return (x & y) ^ (x & z) ^ (y & z);
	}
	static constexpr auto sigma0(std::uint32_t x) noexcept -> std::uint32_t {
		return std::rotr(x, 2) ^ std::rotr(x, 13) ^ std::rotr(x, 22);
	}
	static constexpr auto sigma1(std::uint32_t x) noexcept -> std::uint32_t {
		return std::rotr(x, 6) ^ std::rotr(x, 11) ^ std::rotr(x, 25);
	}
	static constexpr auto gamma0(std::uint32_t x) noexcept -> std::uint32_t {
		return std::rotr(x, 7) ^ std::rotr(x, 18) ^ (x >> 3);
	}
	static constexpr auto gamma1(std::uint32_t x) noexcept -> std::uint32_t {
		return std::rotr(x, 17) ^ std::rotr(x, 19) ^ (x >> 10);
	}

	auto transform() noexcept -> void {
		auto words = std::array<std::uint32_t, 64>{};
		for (auto index = std::size_t{0}; index < 16; ++index) {
			auto const offset = index * 4;
			words[index] = (static_cast<std::uint32_t>(buffer_[offset]) << 24) |
			               (static_cast<std::uint32_t>(buffer_[offset + 1]) << 16) |
			               (static_cast<std::uint32_t>(buffer_[offset + 2]) << 8) |
			               static_cast<std::uint32_t>(buffer_[offset + 3]);
		}
		for (auto index = std::size_t{16}; index < words.size(); ++index) {
			words[index] = gamma1(words[index - 2]) + words[index - 7] +
			               gamma0(words[index - 15]) + words[index - 16];
		}

		auto a = state_[0];
		auto b = state_[1];
		auto c = state_[2];
		auto d = state_[3];
		auto e = state_[4];
		auto f = state_[5];
		auto g = state_[6];
		auto h = state_[7];
		for (auto index = std::size_t{0}; index < words.size(); ++index) {
			auto const first =
					h + sigma1(e) + choose(e, f, g) + constants_[index] + words[index];
			auto const second = sigma0(a) + majority(a, b, c);
			h = g;
			g = f;
			f = e;
			e = d + first;
			d = c;
			c = b;
			b = a;
			a = first + second;
		}
		state_[0] += a;
		state_[1] += b;
		state_[2] += c;
		state_[3] += d;
		state_[4] += e;
		state_[5] += f;
		state_[6] += g;
		state_[7] += h;
	}

	std::array<std::uint32_t, 8> state_{0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U,
	                                    0xa54ff53aU, 0x510e527fU, 0x9b05688cU,
	                                    0x1f83d9abU, 0x5be0cd19U};
	std::array<std::uint8_t, 64> buffer_{};
	std::size_t buffer_size_ = 0;
	std::uint64_t bit_count_ = 0;
};

}  // namespace detail

[[nodiscard]] inline auto sha256_file(std::filesystem::path const& path)
		-> std::expected<std::string, std::string> {
	auto input = std::ifstream{path, std::ios::binary};
	if (!input.is_open()) {
		return std::unexpected(fmt::format("failed to open '{}'", path.string()));
	}
	auto hash = detail::Sha256{};
	auto buffer = std::array<char, 64 * 1024>{};
	while (input) {
		input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
		auto const count = input.gcount();
		if (count > 0) {
			hash.update(
					std::span{reinterpret_cast<std::uint8_t const*>(buffer.data()),
			              static_cast<std::size_t>(count)});
		}
	}
	if (!input.eof()) {
		return std::unexpected(fmt::format("failed to read '{}'", path.string()));
	}
	auto const digest = hash.finish();
	auto result = std::string{};
	result.reserve(digest.size() * 2);
	for (auto const byte : digest) {
		result += fmt::format("{:02x}", byte);
	}
	return result;
}

}  // namespace test::nlft_bench
