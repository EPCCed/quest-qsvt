#pragma once

#include <bit>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#include <Eigen/Core>

#include "nlft_bench_contract.hpp"
#include "nlft_bench_exchange.hpp"

namespace test::nlft_bench::frozen_adapter {

using scalar_type = std::complex<double>;

template <typename Laurent>
[[nodiscard]] auto make_laurent(exchange::Polynomial const& encoded)
		-> std::expected<Laurent, std::string> {
	if (encoded.offset < std::numeric_limits<int>::min() ||
	    encoded.offset > std::numeric_limits<int>::max() ||
	    encoded.coefficients.size() >
	        static_cast<std::size_t>(std::numeric_limits<Eigen::Index>::max()) ||
	    encoded.coefficients.size() >
	        static_cast<std::size_t>(std::numeric_limits<int>::max())) {
		return std::unexpected("typed Laurent support is not representable");
	}
	auto coefficients = Eigen::VectorX<scalar_type>{
			static_cast<Eigen::Index>(encoded.coefficients.size())};
	for (auto index = std::size_t{0}; index < encoded.coefficients.size();
	     ++index) {
		coefficients[static_cast<Eigen::Index>(index)] =
				encoded.coefficients[index];
	}
	auto validate = [&](Laurent result) -> std::expected<Laurent, std::string> {
		if (result.offset() != encoded.offset ||
		    result.size() != static_cast<int>(encoded.coefficients.size())) {
			return std::unexpected("typed Laurent construction changed its support");
		}
		for (auto index = std::size_t{0}; index < encoded.coefficients.size();
		     ++index) {
			auto const actual =
					result.coeffs_dense()[static_cast<Eigen::Index>(index)];
			auto const expected = encoded.coefficients[index];
			if (std::bit_cast<std::uint64_t>(actual.real()) !=
			        std::bit_cast<std::uint64_t>(expected.real()) ||
			    std::bit_cast<std::uint64_t>(actual.imag()) !=
			        std::bit_cast<std::uint64_t>(expected.imag())) {
				return std::unexpected(
						"typed Laurent construction changed binary64 components");
			}
		}
		return result;
	};
	if constexpr (requires {
									Laurent::create(std::move(coefficients),
		                              static_cast<int>(encoded.offset));
								}) {
		auto created = Laurent::create(std::move(coefficients),
		                               static_cast<int>(encoded.offset));
		if (!created) {
			return std::unexpected("typed Laurent construction rejected input");
		}
		return validate(std::move(*created));
	} else {
		return validate(
				Laurent{std::move(coefficients), static_cast<int>(encoded.offset)});
	}
}

[[nodiscard]] inline auto resource_evidence(double tolerance, std::size_t work)
		-> CompletionResourceEvidence {
	return CompletionResourceEvidence{
			.policy_id = common_weiss_policy_id(tolerance),
			.admitted = true,
			.logical_work = static_cast<std::uint64_t>(work),
			.work_limit = common_weiss_max_work,
			.workspace_limit_bytes = common_weiss_max_workspace_bytes};
}

[[nodiscard]] inline auto failed_admission_resource_evidence(double tolerance)
		-> CompletionResourceEvidence {
	return CompletionResourceEvidence{
			.policy_id = common_weiss_policy_id(tolerance),
			.admitted = false,
			.logical_work = std::nullopt,
			.work_limit = common_weiss_max_work,
			.workspace_limit_bytes = common_weiss_max_workspace_bytes};
}

}  // namespace test::nlft_bench::frozen_adapter
