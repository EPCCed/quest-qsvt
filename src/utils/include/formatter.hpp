//
// Created by Erich Essmann on 11/02/2025.
//
#pragma once

#include "config/eigen.hpp"

#include <complex>
#include <Eigen/Core>
#include <fmt/format.h>
#include <fmt/std.h>
#include <concepts>

// Formatter for std::complex
template <typename T>
struct std::formatter<std::complex<T>> {
    // Use the formatter of the underlying type by default
    std::formatter<T> value_formatter;

    // Parse format specifications and pass them to the underlying formatter
    constexpr auto parse(std::format_parse_context& ctx) {
        return value_formatter.parse(ctx);
    }

    // Format the complex number
    auto format(const std::complex<T>& val, std::format_context& ctx) const {
        auto out = ctx.out();

        // Format real part using the formatter for the underlying type
        value_formatter.format(val.real(), ctx);

        // Format sign of imaginary part
        if (val.imag() >= 0) {
            out = std::format_to(out, "+");
        }

        // Format imaginary part using the formatter for the underlying type
        value_formatter.format(std::abs(val.imag()), ctx);

        // Add the imaginary unit
        out = std::format_to(out, "i");

        return out;
    }
};

// Concept for Eigen expressions
template <typename T>
concept EigenExpression = std::derived_from<T, Eigen::EigenBase<T>>;

// Formatter for Eigen expressions
template <EigenExpression T>
struct fmt::formatter<T> {
    // Simple parse implementation
    constexpr auto parse(fmt::format_parse_context& ctx) {
        return ctx.begin();
    }

    // Format implementation
    auto format(const T& matrix, fmt::format_context& ctx) const {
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
                out = fmt::format_to(out, "{}", matrix.derived()(r, c));
            }
        }

        return out;
    }
};