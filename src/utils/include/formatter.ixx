//
// Created by Erich Essmann on 11/02/2025.
//
module;
#include "config/eigen.hpp"

#include <complex>
#include <concepts>
#include <type_traits>

#include <fmt/format.h>
#include <fmt/os.h>
#include <fmt/ranges.h>
#include <fmt/std.h>
#include <Eigen/Core>


export module utils.format;

// // Formatter for std::complex
// template <typename T>
// struct fmt::formatter<std::complex<T>> {
// 	// Use the formatter of the underlying type by default
// 	fmt::formatter<T> value_formatter;
//
// 	// Parse format specifications and pass them to the underlying formatter
// 	constexpr auto parse(fmt::format_parse_context& ctx) {
// 		return value_formatter.parse(ctx);
// 	}
//
// 	// Format the complex number
// 	auto format(std::complex<T> const& val, format_context& ctx) const {
// 		auto out = ctx.out();
//
// 		// Format real part using the formatter for the underlying type
// 		value_formatter.format(val.real(), ctx);
//
// 		// Format sign of imaginary part
// 		if (val.imag() >= 0) {
// 			out = format_to(out, "+");
// 		}
//
// 		// Format imaginary part using the formatter for the underlying type
// 		value_formatter.format(std::abs(val.imag()), ctx);
//
// 		// Add the imaginary unit
// 		out = format_to(out, "i");
//
// 		return out;
// 	}
// };

template <typename T>
concept eigen_expression = std::derived_from<
	std::remove_cvref_t<T>,
  Eigen::EigenBase<std::remove_cvref_t<T>>
>;

// Formatter for Eigen expressions
export {
template <typename Exp>
	requires(eigen_expression<Exp>)
struct fmt::formatter<Exp, char> {
	// Simple parse implementation
	constexpr auto parse(fmt::format_parse_context& ctx) { return ctx.begin(); }

	// Format implementation
	auto format(Exp const& matrix,
	            fmt::format_context& ctx) const {
		using Derived = std::remove_cvref_t<Exp>;
		using Mat = Derived::PlainObject;
		auto out = ctx.out();

		Mat mat_eval = matrix.eval();

		for (Eigen::Index r = 0; r < mat_eval.rows(); ++r) {
			if (r > 0) {
				out = fmt::format_to(out, "\n");
			}

			for (Eigen::Index c = 0; c < mat_eval.cols(); ++c) {
				if (c > 0) {
					out = fmt::format_to(out, " ");
				}

				// Directly use the formatting of the scalar type
				out = fmt::format_to(out, "{}", mat_eval(r, c));
			}
		}

		return out;
	}
};
	}