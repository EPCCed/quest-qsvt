#pragma once

#include "config/eigen.hpp"
#include "dct.hpp"

#include <expected>
#include <limits>

// Build-tree experiment. The installed orthonormal dct1 remains the dense
// reference; these transforms return full interpolation coefficients instead.
namespace test::approximation_bench::interpolation {
enum class Grid { extrema, roots };
enum class TransformFailure { length_overflow };

template <typename Derived>
[[nodiscard]] auto coefficients(Eigen::MatrixBase<Derived> const& samples,
                                Grid grid)
		-> std::expected<typename Derived::PlainObject, TransformFailure> {
	using Vector = typename Derived::PlainObject;
	using Scalar = typename Vector::Scalar;
	using Real = typename Vector::RealScalar;
	static_assert(Vector::ColsAtCompileTime == 1);
	auto const n = samples.rows();
	if (n <= 1) return Vector{samples};
	// Eigen's configured FFT backend converts lengths to int. Both branches
	// are checked before allocating an extension or delegating to dct2.
	auto const length = grid == Grid::extrema
	                        ? std::size_t{2} * static_cast<std::size_t>(n - 1)
	                        : (utils::transform::details::complex_value<Scalar> || n % 2
	                               ? std::size_t{2} * static_cast<std::size_t>(n)
	                               : static_cast<std::size_t>(n));
	if (length > static_cast<std::size_t>(std::numeric_limits<int>::max()))
		return std::unexpected(TransformFailure::length_overflow);
	if (grid == Grid::roots) {
		auto result = utils::transform::dct2(samples);
		result *= std::sqrt(Real{2} / static_cast<Real>(n));
		result[0] /= std::numbers::sqrt2_v<Real>;
		return result;
	}
	Eigen::VectorX<Scalar> extension(static_cast<Eigen::Index>(length));
	extension.head(n) = samples;
	if (n > 2) extension.tail(n - 2) = samples.segment(1, n - 2).reverse();
	Eigen::VectorX<std::complex<Real>> spectrum;
	{
#if defined(EIGEN_FFTW_DEFAULT)
		auto lock = std::scoped_lock{utils::transform::fft_lifecycle::process_mutex()};
#endif
		Eigen::FFT<Real> fft;
		spectrum = fft.fwd(extension);
	}
	Vector result(n);
	if constexpr (utils::transform::details::complex_value<Scalar>)
		result = spectrum.head(n) / static_cast<Real>(n - 1);
	else
		result = spectrum.head(n).real() / static_cast<Real>(n - 1);
	result[0] /= Real{2};
	result[n - 1] /= Real{2};
	return result;
}
}  // namespace test::approximation_bench::interpolation
