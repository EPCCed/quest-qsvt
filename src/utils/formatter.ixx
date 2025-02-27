//
// Created by Erich Essmann on 11/02/2025.
//
module;
#include "config/eigen.hpp"

#include <Eigen/Core>
#include <fmt/format.h>

export module utils:formatter;

export template <typename T>
struct fmt::formatter<T, std::enable_if_t<std::is_base_of_v<Eigen::DenseBase<T>, T>, char>>
    : fmt::nested_formatter<typename T::Scalar>
{
  auto format(T const& a, format_context& ctx) const
  {
    return this->write_padded(ctx, [&](auto out) {
        for (Eigen::Index ir = 0; ir < a.rows(); ir++) {
            for (Eigen::Index ic = 0; ic < a.cols(); ic++) {
                out = fmt::format_to(out, "{} ", this->nested(a(ir, ic)));
            }
            if (ir + 1 < a.rows()) {
                out = fmt::format_to(out, "\n");
            }
        }
        return out;
    });
  }
};