#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(__linux__)
#include <sched.h>
#endif

#if defined(_OPENMP)
#include <omp.h>
#endif

#include <glaze/glaze.hpp>

#include "nlft_bench_file_io.hpp"
#include "nlft_bench_glaze.hpp"

namespace test::nlft_bench::process {

inline constexpr auto child_evidence_schema =
		std::string_view{"nlft-child-evidence-1"};

enum class MeasurementKind : std::uint8_t { Timing, Rss };
enum class ObservationRole : std::uint8_t { Control, Case };

[[nodiscard]] inline constexpr auto measurement_kind_name(
		MeasurementKind kind) noexcept -> std::string_view {
	return kind == MeasurementKind::Timing ? "timing" : "rss";
}

[[nodiscard]] inline constexpr auto observation_role_name(
		ObservationRole role) noexcept -> std::string_view {
	return role == ObservationRole::Control ? "control" : "case";
}

[[nodiscard]] inline constexpr auto parse_measurement_kind(
		std::string_view value) noexcept -> std::optional<MeasurementKind> {
	if (value == "timing") {
		return MeasurementKind::Timing;
	}
	if (value == "rss") {
		return MeasurementKind::Rss;
	}
	return std::nullopt;
}

[[nodiscard]] inline constexpr auto parse_observation_role(
		std::string_view value) noexcept -> std::optional<ObservationRole> {
	if (value == "control") {
		return ObservationRole::Control;
	}
	if (value == "case") {
		return ObservationRole::Case;
	}
	return std::nullopt;
}

struct RequestShape {
	MeasurementKind kind = MeasurementKind::Timing;
	bool case_selected = false;
	bool scope_selected = false;
	std::optional<ObservationRole> observation_role;
	bool child_evidence_output = false;
	bool environment_sha256 = false;
	bool timing_output = false;
	bool warmup_count = false;
	bool sample_count = false;
	bool dry_run = false;
};

[[nodiscard]] inline auto validate_request(RequestShape const& request)
		-> std::expected<void, std::string> {
	if (request.kind == MeasurementKind::Timing) {
		if (!request.timing_output || !request.warmup_count ||
		    !request.sample_count) {
			return std::unexpected(
					"timing measurement requires output, warmup-count, and sample-count");
		}
		if (request.observation_role || request.child_evidence_output ||
		    request.environment_sha256) {
			return std::unexpected("timing measurement forbids RSS child controls");
		}
		return {};
	}
	if (!request.case_selected || !request.scope_selected ||
	    !request.observation_role || !request.child_evidence_output ||
	    !request.environment_sha256) {
		return std::unexpected(
				"RSS measurement requires one case, one scope, a role, child evidence, "
				"and an environment identity");
	}
	if (request.timing_output || request.warmup_count || request.sample_count ||
	    request.dry_run) {
		return std::unexpected(
				"RSS measurement forbids timing output, warmups, samples, and dry-run");
	}
	return {};
}

struct ChildExecutorEvidence {
	std::string kind;
	std::optional<std::string> hpx_version;
	std::optional<std::uint32_t> requested_workers;
	std::uint32_t observed_workers = 0;
	std::optional<std::string> scheduler;
	std::optional<std::string> pool;
	constexpr auto operator==(ChildExecutorEvidence const&) const
			-> bool = default;
};

struct AffinityEvidence {
	std::string kind;
	std::vector<std::uint32_t> cpus;
	constexpr auto operator==(AffinityEvidence const&) const -> bool = default;
};

struct ChildCorrectnessEvidence {
	std::optional<double> completion_error_l2;
	std::optional<double> inlft_error_l2;
	std::optional<double> inlft_error_linf;
	std::optional<double> forward_error_linf;
	std::optional<ForwardReferenceRole> forward_reference_role;
	std::optional<std::uint64_t> gamma_count;
	std::optional<double> solver_response_linf;
	constexpr auto operator==(ChildCorrectnessEvidence const&) const
			-> bool = default;
};

struct ChildCorrectness {
	std::optional<bool> passed;
	std::optional<std::string> error_stage;
	std::optional<std::string> error_code;
	ChildCorrectnessEvidence evidence;
	constexpr auto operator==(ChildCorrectness const&) const -> bool = default;
};

struct ChildEvidence {
	std::string schema_version = std::string{child_evidence_schema};
	std::string measurement_kind = "rss";
	std::string observation_role;
	std::string implementation_id;
	std::string build_id;
	std::string run_id;
	std::string case_id;
	std::string scope_id;
	std::string timed_input_sha256;
	std::string input_inventory_sha256;
	std::string environment_sha256;
	ChildExecutorEvidence executor;
	AffinityEvidence affinity;
	std::string setup_status;
	std::uint32_t execution_count = 0;
	std::uint32_t validation_count = 0;
	ChildCorrectness correctness;
	std::vector<std::string> unavailable_evidence;
	constexpr auto operator==(ChildEvidence const&) const -> bool = default;
};

[[nodiscard]] inline auto valid_sha256(std::string_view value) noexcept
		-> bool {
	return value.size() == 64 && std::ranges::all_of(value, [](char character) {
					 return (character >= '0' && character <= '9') ||
					        (character >= 'a' && character <= 'f');
				 });
}

[[nodiscard]] inline auto observed_affinity()
		-> std::expected<AffinityEvidence, std::string> {
#if defined(__linux__)
	auto set = cpu_set_t{};
	CPU_ZERO(&set);
	if (sched_getaffinity(0, sizeof(set), &set) != 0) {
		return std::unexpected("sched_getaffinity failed");
	}
	auto cpus = std::vector<std::uint32_t>{};
	for (auto cpu = std::size_t{0}; cpu < static_cast<std::size_t>(CPU_SETSIZE);
	     ++cpu) {
		if (CPU_ISSET(cpu, &set) != 0) {
			cpus.push_back(static_cast<std::uint32_t>(cpu));
		}
	}
	if (cpus.empty()) {
		return std::unexpected("sched_getaffinity returned an empty CPU set");
	}
	return AffinityEvidence{.kind = "cpu-set", .cpus = std::move(cpus)};
#else
	return std::unexpected("CPU affinity observation is unavailable");
#endif
}

/** Initialize the selected executor once before either RSS observation role. */
[[nodiscard]] inline auto initialize_executor(ExecutorEvidence const& requested)
		-> std::expected<ChildExecutorEvidence, std::string> {
	if (requested.kind == "sequenced") {
		if (requested.requested_workers || requested.effective_workers != 1) {
			return std::unexpected("sequenced executor evidence is inconsistent");
		}
		return ChildExecutorEvidence{.kind = "sequenced",
		                             .hpx_version = std::nullopt,
		                             .requested_workers = std::nullopt,
		                             .observed_workers = 1,
		                             .scheduler = std::nullopt,
		                             .pool = std::nullopt};
	}
	if (requested.kind != "openmp") {
		return std::unexpected("RSS observation executor is unsupported");
	}
#if defined(_OPENMP)
	if (!requested.requested_workers || omp_get_dynamic() != 0) {
		return std::unexpected("OpenMP RSS observation requires a fixed team");
	}
	auto observed = std::uint32_t{0};
#pragma omp parallel num_threads(static_cast<int>(*requested.requested_workers))
	{
#pragma omp single
		observed = static_cast<std::uint32_t>(omp_get_num_threads());
	}
	if (observed != requested.effective_workers ||
	    observed != *requested.requested_workers) {
		return std::unexpected(
				"initialized OpenMP team disagrees with run evidence");
	}
	return ChildExecutorEvidence{.kind = "openmp",
	                             .hpx_version = std::nullopt,
	                             .requested_workers = requested.requested_workers,
	                             .observed_workers = observed,
	                             .scheduler = requested.scheduler,
	                             .pool = requested.pool};
#else
	return std::unexpected("OpenMP RSS observation is not compiled");
#endif
}

inline auto refresh_unavailable_evidence(ChildEvidence& child) -> void {
	auto missing = std::vector<std::string>{};
	auto add = [&](std::string_view name, auto const& value) {
		if (!value) {
			missing.emplace_back(name);
		}
	};
	add("executor.requested_workers", child.executor.requested_workers);
	add("executor.hpx_version", child.executor.hpx_version);
	add("executor.scheduler", child.executor.scheduler);
	add("executor.pool", child.executor.pool);
	if (child.affinity.cpus.empty()) {
		missing.emplace_back("affinity.cpus");
	}
	add("correctness.passed", child.correctness.passed);
	add("correctness.error_stage", child.correctness.error_stage);
	add("correctness.error_code", child.correctness.error_code);
	add("correctness.evidence.completion_error_l2",
	    child.correctness.evidence.completion_error_l2);
	add("correctness.evidence.inlft_error_l2",
	    child.correctness.evidence.inlft_error_l2);
	add("correctness.evidence.inlft_error_linf",
	    child.correctness.evidence.inlft_error_linf);
	add("correctness.evidence.forward_error_linf",
	    child.correctness.evidence.forward_error_linf);
	add("correctness.evidence.forward_reference_role",
	    child.correctness.evidence.forward_reference_role);
	add("correctness.evidence.gamma_count",
	    child.correctness.evidence.gamma_count);
	add("correctness.evidence.solver_response_linf",
	    child.correctness.evidence.solver_response_linf);
	std::ranges::sort(missing);
	child.unavailable_evidence = std::move(missing);
}

[[nodiscard]] inline auto validate_child_evidence(ChildEvidence const& child)
		-> std::expected<void, std::string> {
	if (child.schema_version != child_evidence_schema ||
	    child.measurement_kind != "rss" ||
	    (child.observation_role != "control" &&
	     child.observation_role != "case") ||
	    child.implementation_id.empty() || child.build_id.empty() ||
	    child.run_id.empty() || child.case_id.empty() || child.scope_id.empty() ||
	    !valid_sha256(child.timed_input_sha256) ||
	    !valid_sha256(child.input_inventory_sha256) ||
	    !valid_sha256(child.environment_sha256) || child.setup_status != "ok" ||
	    (child.executor.kind != "sequenced" && child.executor.kind != "openmp" &&
	     child.executor.kind != "hpx") ||
	    child.executor.observed_workers == 0 ||
	    child.affinity.kind != "cpu-set" || child.affinity.cpus.empty()) {
		return std::unexpected("RSS child evidence identity is invalid");
	}
	if (!std::ranges::is_sorted(child.affinity.cpus) ||
	    std::ranges::adjacent_find(child.affinity.cpus) !=
	        child.affinity.cpus.end()) {
		return std::unexpected("RSS child affinity CPUs must be sorted and unique");
	}
	if ((child.executor.kind == "sequenced" &&
	     (child.executor.requested_workers || child.executor.hpx_version ||
	      child.executor.scheduler || child.executor.pool ||
	      child.executor.observed_workers != 1)) ||
	    (child.executor.kind == "openmp" &&
	     (child.executor.hpx_version || !child.executor.requested_workers ||
	      !child.executor.scheduler || !child.executor.pool ||
	      *child.executor.requested_workers !=
	          child.executor.observed_workers)) ||
	    (child.executor.kind == "hpx" &&
	     (!child.executor.hpx_version || !child.executor.requested_workers ||
	      !child.executor.scheduler || !child.executor.pool ||
	      *child.executor.requested_workers !=
	          child.executor.observed_workers))) {
		return std::unexpected("RSS child executor evidence is inconsistent");
	}
	auto const control = child.observation_role == "control";
	auto const metric_values =
			std::array{child.correctness.evidence.completion_error_l2,
			           child.correctness.evidence.inlft_error_l2,
			           child.correctness.evidence.inlft_error_linf,
			           child.correctness.evidence.forward_error_linf,
			           child.correctness.evidence.solver_response_linf};
	if (std::ranges::any_of(metric_values, [](auto const& value) {
				return value && (!std::isfinite(*value) || *value < 0.0);
			})) {
		return std::unexpected("RSS child correctness metric is invalid");
	}
	if (child.correctness.evidence.forward_reference_role &&
	    forward_reference_role_name(
					*child.correctness.evidence.forward_reference_role)
	        .empty()) {
		return std::unexpected("RSS child forward reference role is invalid");
	}
	if (control && (child.execution_count != 0 || child.validation_count != 0 ||
	                child.correctness.passed || child.correctness.error_stage ||
	                child.correctness.error_code ||
	                std::ranges::any_of(
											metric_values,
											[](auto const& value) { return value.has_value(); }) ||
	                child.correctness.evidence.gamma_count ||
	                child.correctness.evidence.forward_reference_role)) {
		return std::unexpected("RSS control evidence executed numerical work");
	}
	if (!control && (child.execution_count != 1 || child.validation_count != 1 ||
	                 !child.correctness.passed.has_value())) {
		return std::unexpected("RSS case evidence is not exactly one-shot");
	}
	if (!control && *child.correctness.passed &&
	    (child.correctness.error_stage || child.correctness.error_code)) {
		return std::unexpected("successful RSS correctness has an error");
	}
	if (!control && *child.correctness.passed &&
	    !child.correctness.evidence.gamma_count) {
		return std::unexpected("successful RSS correctness lacks gamma_count");
	}
	if (!control && *child.correctness.passed &&
	    ((child.scope_id == "forward_only") !=
	     child.correctness.evidence.forward_reference_role.has_value())) {
		return std::unexpected(
				"successful RSS forward reference role disagrees with scope");
	}
	if (!control && !*child.correctness.passed &&
	    (!child.correctness.error_stage ||
	     child.correctness.error_stage->empty() ||
	     !child.correctness.error_code ||
	     child.correctness.error_code->empty())) {
		return std::unexpected("failed RSS correctness lacks a typed error");
	}
	auto expected = child;
	refresh_unavailable_evidence(expected);
	if (expected.unavailable_evidence != child.unavailable_evidence) {
		return std::unexpected("RSS child unavailable evidence is not canonical");
	}
	return {};
}

[[nodiscard]] inline auto encode_child_evidence(ChildEvidence child)
		-> std::expected<std::string, std::string>;

[[nodiscard]] inline auto decode_child_evidence(std::string_view encoded)
		-> std::expected<ChildEvidence, std::string>;

[[nodiscard]] inline auto publish_child_evidence(
		std::filesystem::path const& path,
		ChildEvidence child) -> std::expected<void, std::string> {
	auto encoded = encode_child_evidence(std::move(child));
	if (!encoded) {
		return std::unexpected(encoded.error());
	}
	auto published =
			file_io::write_atomic(path, *encoded, file_io::Overwrite::Yes);
	return published ? std::expected<void, std::string>{}
	                 : std::expected<void, std::string>{std::unexpected(
												 "failed to publish RSS child evidence")};
}

}  // namespace test::nlft_bench::process

namespace glz {

template <>
struct meta<test::nlft_bench::process::ChildExecutorEvidence> {
	using T = test::nlft_bench::process::ChildExecutorEvidence;
	static constexpr auto value = object("kind",
	                                     &T::kind,
	                                     "hpx_version",
	                                     &T::hpx_version,
	                                     "requested_workers",
	                                     &T::requested_workers,
	                                     "observed_workers",
	                                     &T::observed_workers,
	                                     "scheduler",
	                                     &T::scheduler,
	                                     "pool",
	                                     &T::pool);
};

template <>
struct meta<test::nlft_bench::process::AffinityEvidence> {
	using T = test::nlft_bench::process::AffinityEvidence;
	static constexpr auto value = object("kind", &T::kind, "cpus", &T::cpus);
};

template <>
struct meta<test::nlft_bench::process::ChildCorrectnessEvidence> {
	using T = test::nlft_bench::process::ChildCorrectnessEvidence;
	static constexpr auto value = object("completion_error_l2",
	                                     &T::completion_error_l2,
	                                     "inlft_error_l2",
	                                     &T::inlft_error_l2,
	                                     "inlft_error_linf",
	                                     &T::inlft_error_linf,
	                                     "forward_error_linf",
	                                     &T::forward_error_linf,
	                                     "forward_reference_role",
	                                     &T::forward_reference_role,
	                                     "gamma_count",
	                                     &T::gamma_count,
	                                     "solver_response_linf",
	                                     &T::solver_response_linf);
};

template <>
struct meta<test::nlft_bench::process::ChildCorrectness> {
	using T = test::nlft_bench::process::ChildCorrectness;
	static constexpr auto value = object("passed",
	                                     &T::passed,
	                                     "error_stage",
	                                     &T::error_stage,
	                                     "error_code",
	                                     &T::error_code,
	                                     "evidence",
	                                     &T::evidence);
};

template <>
struct meta<test::nlft_bench::process::ChildEvidence> {
	using T = test::nlft_bench::process::ChildEvidence;
	static constexpr auto value = object("schema_version",
	                                     &T::schema_version,
	                                     "measurement_kind",
	                                     &T::measurement_kind,
	                                     "observation_role",
	                                     &T::observation_role,
	                                     "implementation_id",
	                                     &T::implementation_id,
	                                     "build_id",
	                                     &T::build_id,
	                                     "run_id",
	                                     &T::run_id,
	                                     "case_id",
	                                     &T::case_id,
	                                     "scope_id",
	                                     &T::scope_id,
	                                     "timed_input_sha256",
	                                     &T::timed_input_sha256,
	                                     "input_inventory_sha256",
	                                     &T::input_inventory_sha256,
	                                     "environment_sha256",
	                                     &T::environment_sha256,
	                                     "executor",
	                                     &T::executor,
	                                     "affinity",
	                                     &T::affinity,
	                                     "setup_status",
	                                     &T::setup_status,
	                                     "execution_count",
	                                     &T::execution_count,
	                                     "validation_count",
	                                     &T::validation_count,
	                                     "correctness",
	                                     &T::correctness,
	                                     "unavailable_evidence",
	                                     &T::unavailable_evidence);
};

}  // namespace glz

namespace test::nlft_bench::process {

[[nodiscard]] inline auto encode_child_evidence(ChildEvidence child)
		-> std::expected<std::string, std::string> {
	refresh_unavailable_evidence(child);
	if (auto valid = validate_child_evidence(child); !valid) {
		return std::unexpected(valid.error());
	}
	auto encoded = glz::write<glz::opts{.skip_null_members = false}>(child);
	if (!encoded) {
		return std::unexpected("failed to serialize RSS child evidence");
	}
	encoded->push_back('\n');
	return std::move(*encoded);
}

[[nodiscard]] inline auto decode_child_evidence(std::string_view encoded)
		-> std::expected<ChildEvidence, std::string> {
	auto child = ChildEvidence{};
	auto error =
			glz::read<glz::opts{.error_on_unknown_keys = true,
			                    .error_on_missing_keys = true}>(child, encoded);
	if (error) {
		return std::unexpected(glz::format_error(error, encoded));
	}
	if (auto valid = validate_child_evidence(child); !valid) {
		return std::unexpected(valid.error());
	}
	return child;
}

}  // namespace test::nlft_bench::process
