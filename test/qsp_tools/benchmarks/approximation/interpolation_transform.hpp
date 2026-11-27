#pragma once

#include <detail/chebyshev_interpolation.hpp>

// Preserve the comparison adapter while exercising the production FFT kernel.
namespace test::approximation_bench::interpolation {
enum class Grid { extrema, roots };
using TransformFailure = qsp_tools::detail::interpolation::TransformFailure;

template <typename Derived>
[[nodiscard]] auto coefficients(Eigen::MatrixBase<Derived> const& samples,
                                Grid grid) {
	return qsp_tools::detail::interpolation::coefficients(samples,
	                                                      grid == Grid::extrema);
}
}  // namespace test::approximation_bench::interpolation
