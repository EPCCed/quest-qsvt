#pragma once

#include <cstdint>
#include <expected>
#include <string>

#include "nlft_bench_contract.hpp"

namespace test::nlft_bench {

struct ExecutorCapabilities {
	bool openmp = false;
	bool hpx = false;
	bool openmp_dynamic = false;
	std::uint32_t worker_capacity = 1;
};

[[nodiscard]] inline auto validate_executor(
		ExecutorEvidence const& evidence,
		ExecutorCapabilities const capabilities)
		-> std::expected<void, std::string> {
	if (evidence.kind == "sequenced") {
		if (evidence.requested_workers || evidence.effective_workers != 1 ||
		    evidence.scheduler || evidence.pool) {
			return std::unexpected("sequenced executor evidence is inconsistent");
		}
		if (capabilities.openmp || capabilities.hpx) {
			return std::unexpected(
					"sequenced run cannot use a parallel-routed build");
		}
		return {};
	}
	if (evidence.kind == "hpx") {
		if (!capabilities.hpx) {
			return std::unexpected("HPX executor requires an HPX-routed build");
		}
		if (!evidence.requested_workers ||
		    evidence.effective_workers > *evidence.requested_workers ||
		    !evidence.scheduler || !evidence.pool || capabilities.openmp) {
			return std::unexpected("HPX executor evidence is inconsistent");
		}
		return {};
	}
	if (evidence.kind != "openmp") {
		return std::unexpected("executor kind is unsupported by this harness");
	}
	if (!capabilities.openmp || capabilities.hpx) {
		return std::unexpected("OpenMP executor requires an OpenMP-routed build");
	}
	if (!evidence.requested_workers || !evidence.scheduler || !evidence.pool ||
	    evidence.effective_workers > *evidence.requested_workers) {
		return std::unexpected("OpenMP executor evidence is inconsistent");
	}
	if (capabilities.openmp_dynamic) {
		return std::unexpected("OMP_DYNAMIC must be FALSE");
	}
	if (capabilities.worker_capacity < *evidence.requested_workers) {
		return std::unexpected(
				"effective OpenMP worker capacity is below the request");
	}
	if (capabilities.worker_capacity != evidence.effective_workers) {
		return std::unexpected(
				"effective OpenMP workers disagree with run evidence");
	}
	return {};
}

}  // namespace test::nlft_bench
