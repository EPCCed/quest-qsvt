#pragma once

#include <critical_points/root_isolation.hpp>

#include <fmt/format.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

namespace qsp_tools::critical_point::test_support {

struct RootIsolationTelemetry final {
	std::string workload;
	std::size_t processed_work{};
	std::size_t value_evaluations{};
	std::size_t derivative_evaluations{};
	std::size_t contractor_invocations{};
	std::size_t contractions{};
	std::size_t splits{};
	std::size_t bisections{};
	std::size_t maximum_queue_size{};
	std::uint64_t total_runtime_ns{};

	auto operator==(RootIsolationTelemetry const&) const -> bool = default;
};

inline constexpr auto scalar_contractor_provenances = std::array{
		ContractorProvenance::ExtendedNewton, ContractorProvenance::Krawczyk,
		ContractorProvenance::ScalarHansenSengupta};
inline constexpr auto contractor_outcomes =
		std::array{ContractorOutcome::Rejected, ContractorOutcome::Contracted,
               ContractorOutcome::Split, ContractorOutcome::Unchanged,
               ContractorOutcome::CertifiedUnique};

[[nodiscard]] inline auto total_contractor_invocations(
		IsolationStatistics const& statistics) -> std::size_t {
	auto total = std::size_t{};
	for (auto const provenance : scalar_contractor_provenances) {
		total += statistics.contractor_invocations(provenance);
	}
	return total;
}

template <interval_real T>
[[nodiscard]] auto make_root_isolation_telemetry(
		std::string_view workload,
		RootIsolationReport<T> const& report,
		std::chrono::nanoseconds total_runtime) -> RootIsolationTelemetry {
	auto const& statistics = report.statistics();
	return {
			.workload = std::string{workload},
			.processed_work = statistics.processed_work(),
			.value_evaluations = statistics.value_evaluations(),
			.derivative_evaluations = statistics.derivative_evaluations(),
			.contractor_invocations = total_contractor_invocations(statistics),
			.contractions = statistics.contractions(),
			.splits = statistics.splits(),
			.bisections = statistics.bisections(),
			.maximum_queue_size = statistics.maximum_queue_size(),
			.total_runtime_ns = static_cast<std::uint64_t>(total_runtime.count())};
}

[[nodiscard]] inline auto format_root_isolation_telemetry(
		RootIsolationTelemetry const& telemetry) -> std::string {
	return fmt::format(
			"QSP_ROOT_ISOLATION_V1 workload={} processed_work={} "
			"value_evaluations={} derivative_evaluations={} "
			"contractor_invocations={} contractions={} splits={} bisections={} "
			"maximum_queue_size={} total_runtime_ns={}",
			telemetry.workload, telemetry.processed_work, telemetry.value_evaluations,
			telemetry.derivative_evaluations, telemetry.contractor_invocations,
			telemetry.contractions, telemetry.splits, telemetry.bisections,
			telemetry.maximum_queue_size, telemetry.total_runtime_ns);
}

}  // namespace qsp_tools::critical_point::test_support
