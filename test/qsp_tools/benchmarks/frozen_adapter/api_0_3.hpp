#pragma once

#include <string>
#include <vector>

#include <nlft.hpp>
#include <polynomial.hpp>
#include <weiss.hpp>

#include "api_common.hpp"

namespace test::nlft_bench::frozen_adapter {

struct Api03 final {
	using Laurent = qsp_tools::polynomial::Laurent<scalar_type>;
	using NlftError = qsp_tools::nlft::NLFTError;
	using WeissError = qsp_tools::weiss::WeissError;

	static constexpr auto implementation_id = "serial-0.3";
	static constexpr auto implementation_commit =
			"37b5f974a77dceefb53f5c5f60cbc1fef13e21a3";
	static constexpr auto api_generation = "0.3";
	static constexpr auto project_version = "0.3.0";
	static constexpr bool has_completion = true;
	static constexpr bool uses_openmp = false;
	[[nodiscard]] static constexpr auto runtime_uses_openmp() noexcept -> bool {
		return false;
	}

	[[nodiscard]] static auto construct(exchange::Polynomial const& encoded) {
		return make_laurent<Laurent>(encoded);
	}

	[[nodiscard]] static auto inverse(Laurent const& a, Laurent const& b) {
		return qsp_tools::nlft::inverse_transform(a, b);
	}

	[[nodiscard]] static auto forward(std::vector<scalar_type> const& gamma) {
		return qsp_tools::nlft::forward_transform(gamma, 0);
	}

	[[nodiscard]] static auto complete(Laurent const& target, double tolerance) {
		auto options = qsp_tools::weiss::WeissConfig{};
		options.max_iterations = common_weiss_max_iterations;
		options.max_grid_size = common_weiss_max_grid_size;
		options.max_workspace_bytes = common_weiss_max_workspace_bytes;
		// This is an explicit common campaign override, not API 0.3's default.
		options.max_work = common_weiss_max_work;
		return qsp_tools::weiss::completion(target, tolerance, options);
	}

	template <typename Report>
	[[nodiscard]] static auto factor(Report const& report) -> Laurent const& {
		return report.a();
	}

	template <typename Report>
	[[nodiscard]] static auto completion_work(Report const& report)
			-> std::size_t {
		return report.work();
	}

	template <typename Result>
	[[nodiscard]] static auto reflection_coefficients(Result const& result)
			-> std::vector<scalar_type> const& {
		return result.gamma;
	}

	template <typename Result>
	[[nodiscard]] static auto scattering_a(Result const& result)
			-> Laurent const& {
		return result.a_poly;
	}

	template <typename Result>
	[[nodiscard]] static auto scattering_b(Result const& result)
			-> Laurent const& {
		return result.b_poly;
	}

	[[nodiscard]] static auto nlft_error_name(NlftError error) -> std::string {
		using enum NlftError;
		switch (error) {
			case InvalidInput:
				return "InvalidInput";
			case MultiplyFailed:
				return "MultiplyFailed";
			case SizeMismatch:
				return "SizeMismatch";
			case FftDomain:
				return "FftDomain";
			case ResourceLimit:
				return "ResourceLimit";
		}
		return "UnknownError";
	}

	[[nodiscard]] static auto weiss_error_name(WeissError error) -> std::string {
		using enum WeissError;
		switch (error) {
			case InvalidConfiguration:
				return "InvalidConfiguration";
			case InvalidInterpolationInput:
				return "InvalidInterpolationInput";
			case NonFiniteInput:
				return "NonFiniteInput";
			case NonAnalyticPolynomial:
				return "NonAnalyticPolynomial";
			case InvalidPolynomial:
				return "InvalidPolynomial";
			case SupNormFailure:
				return "SupNormFailure";
			case InsufficientContractivityMargin:
				return "InsufficientContractivityMargin";
			case DirectedRoundingFailure:
				return "DirectedRoundingFailure";
			case OutwardArithmeticFailure:
				return "OutwardArithmeticFailure";
			case GridLimit:
				return "GridLimit";
			case WorkspaceLimit:
				return "WorkspaceLimit";
			case WorkLimit:
				return "WorkLimit";
			case ResourceOverflow:
				return "ResourceOverflow";
			case AllocationFailure:
				return "AllocationFailure";
			case NumericalInstability:
				return "NumericalInstability";
			case NotConverged:
				return "NotConverged";
		}
		return "UnknownError";
	}

	[[nodiscard]] static constexpr auto is_admission_error(
			WeissError error) noexcept -> bool {
		return error == WeissError::NonFiniteInput ||
		       error == WeissError::NonAnalyticPolynomial ||
		       error == WeissError::InvalidPolynomial ||
		       error == WeissError::InsufficientContractivityMargin;
	}
};

}  // namespace test::nlft_bench::frozen_adapter
