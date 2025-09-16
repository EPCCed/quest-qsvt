//
// Created by Erich Essmann on 11/02/2025.
//
module;

#include "config/eigen.hpp"

#include <complex>
#include <concepts>

#include <fmt/format.h>
#include <fmt/os.h>
#include <fmt/ranges.h>
#include <fmt/std.h>
#include <Eigen/Core>

export module utils:formatter;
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

// Formatter for Eigen expressions
template <typename Derived>
struct fmt::formatter<Eigen::EigenBase<Derived>> {
	// Simple parse implementation
	constexpr auto parse(format_parse_context& ctx) { return ctx.begin(); }

	// Format implementation
	auto format(Eigen::EigenBase<Derived> const& matrix,
	            format_context& ctx) const {
		using Mat = Derived::PlainObject;
		auto out = ctx.out();

		Mat mat_eval = matrix.eval();

		for (Eigen::Index r = 0; r < matrix.rows(); ++r) {
			if (r > 0) {
				out = fmt::format_to(out, "\n");
			}

			for (Eigen::Index c = 0; c < matrix.cols(); ++c) {
				if (c > 0) {
					out = fmt::format_to(out, " ");
				}

				// Use directly the formatting of the scalar type
				out = fmt::format_to(out, "{}", mat_eval(r, c));
			}
		}

		return out;
	}
};

template <typename Scalar, Eigen::Index Rows, Eigen::Index Columns>
struct fmt::formatter<Eigen::Matrix<Scalar, Rows, Columns>> {
	// Simple parse implementation
	constexpr auto parse(format_parse_context& ctx) { return ctx.begin(); }

	// Format implementation
	auto format(Eigen::Matrix<Scalar, Rows, Columns> const& matrix,
	            format_context& ctx) const {
		auto out = ctx.out();

		for (Eigen::Index r = 0; r < matrix.rows(); ++r) {
			if (r > 0) {
				out = fmt::format_to(out, "\n");
			}

			for (Eigen::Index c = 0; c < matrix.cols(); ++c) {
				if (c > 0) {
					out = fmt::format_to(out, " ");
				}

				// Use directly the formatting of the scalar type
				out = fmt::format_to(out, "{}", matrix(r, c));
			}
		}

		return out;
	}
};