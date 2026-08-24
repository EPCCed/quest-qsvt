#pragma once

#include <string>
#include <vector>

#include <nlft.hpp>
#include <polynomial.hpp>

#include "api_common.hpp"

namespace test::nlft_bench::frozen_adapter {

struct Api02 final {
	using Laurent = qsp_tools::polynomial::Laurent<scalar_type>;
	using NlftError = qsp_tools::nlft::NLFTError;

	static constexpr auto implementation_id = "main-0.2";
	static constexpr auto implementation_commit =
			"a932e7e081ac3766cad19ad6f8f4b920c8fa7fcf";
	static constexpr auto api_generation = "0.2";
	static constexpr auto project_version = "0.2.0";
	static constexpr bool has_completion = false;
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
		// API 0.2's historical offset is also an input index. The canonical
		// exchange therefore permits only the safe logical offset zero.
		return qsp_tools::nlft::forward_transform(gamma, 0);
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
		}
		return "UnknownError";
	}
};

}  // namespace test::nlft_bench::frozen_adapter
