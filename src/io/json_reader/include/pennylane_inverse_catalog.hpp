#pragma once

#include <expected>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace utils::reader::inverse {

class PennylaneInverseCatalog {
 public:
	struct Family {
		std::string_view id;
		int kappa = 0;
		double epsilon = 0.0;
		int degree = 0;
		double reciprocal_scale = 0.0;
		std::span<double const> chebyshev_coefficients{};
	};

	struct Selection {
		double condition_number = 0.0;
		int kappa_bucket = 0;
		double requested_max_error = 0.0;
		std::vector<std::reference_wrapper<Family const>> families;
	};

	[[nodiscard]] static auto families() -> std::span<Family const>;
	[[nodiscard]] static auto supported_errors() -> std::span<double const>;
	[[nodiscard]] static auto supported_kappas() -> std::span<int const>;
	[[nodiscard]] static auto find(int kappa, double epsilon) -> Family const*;
	[[nodiscard]] static auto select_for_condition_number(double condition_number,
	                                                      double max_error)
			-> std::expected<Selection, std::string>;
};

}  // namespace utils::reader::inverse
