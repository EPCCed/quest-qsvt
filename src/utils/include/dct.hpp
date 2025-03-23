//
// Created by Erich Essmann on 20/03/2025.
//
#pragma once
#include "config/eigen.hpp"

#include <complex>
#include <Eigen/Eigen>
#include <numbers>
#include <ranges>
#include <unsupported/Eigen/FFT>
#include <vector>

namespace utils::transform {

/**
 * @brief Performs a Discrete Cosine Transform Type-II (DCT-II) using Eigen's
 * FFT.
 *
 * The DCT-II is defined as:
 * X[k] = Σ(n=0 to N-1) x[n] * cos(π(2n+1)k/(2N)) for k = 0, 1, ..., N-1
 *
 * @tparam Scalar  The scalar type (float, double, etc.)
 * @param input    Input vector to transform
 * @return         DCT-II coefficients
 */
template <typename Scalar>
Eigen::Matrix<Scalar, Eigen::Dynamic, 1> dct2(
	Eigen::Matrix<Scalar, Eigen::Dynamic, 1> const& input) {
  using std::numbers::pi_v;
  using std::numbers::sqrt2_v;
  constexpr std::complex<Scalar> im(0, 1);

  int const N = static_cast<int>(input.size());

  Eigen::Matrix<Scalar, Eigen::Dynamic, 1> result(N);

  // For N=0, return empty vector
  if (N == 0) {
	return result;
  }

  // For N=1, just return the input
  if (N == 1) {
	result(0) = input(0);
	return result;
  }

  auto const indices = std::views::iota(0, N);
  auto weights =
	  indices | std::views::transform([N, im](int k) -> std::complex<Scalar> {
		auto phase =
			std::exp((-im * (k * pi_v<Scalar>)) / static_cast<Scalar>(2 * N)) /
			std::sqrt(static_cast<Scalar>(2 * N));
		if (N % 2 == 0) {
		  phase *= Scalar{2};
		}
		return k == 0 ? phase / sqrt2_v<Scalar> : phase;
	  }) |
	  std::ranges::to<std::vector>();
  Eigen::Map<Eigen::Vector<std::complex<Scalar>, Eigen::Dynamic> const> ww(
	  weights.data(), static_cast<Eigen::Index>(weights.size()));

  Eigen::Vector<Scalar, Eigen::Dynamic> padded_input(N);
  if (N % 2 == 1) {
	padded_input.resize(2 * N);
	padded_input << input, input.reverse();
  } else {
	padded_input.resize(N);
	padded_input << input(Eigen::seq(0, Eigen::last - 1, 2)),
		input(Eigen::seq(Eigen::last, 1, -2));
  }

  Eigen::FFT<Scalar> fft;
  Eigen::Vector<std::complex<Scalar>, Eigen::Dynamic> fft_out =
	  fft.fwd(padded_input);
  result = (ww.array() * fft_out(Eigen::seq(0, N - 1)).array()).matrix().real();

  return result;
}

/**
 * @brief Performs an Inverse Discrete Cosine Transform Type-III (DCT-III/IDCT)
 * using Eigen's FFT.
 *
 * The DCT-III is defined as:
 * x[n] = (1/2)X[0] + Σ(k=1 to N-1) X[k] * cos(π(2n+1)k/(2N)) for n = 0, 1, ...,
 * N-1
 *
 * @tparam Scalar  The scalar type (float, double, etc.)
 * @param input    DCT coefficients to inverse transform
 * @return         Reconstructed signal
 */
template <typename Scalar>
Eigen::Matrix<Scalar, Eigen::Dynamic, 1> dct3(
	Eigen::Matrix<Scalar, Eigen::Dynamic, 1> const& input) {
  using std::numbers::pi_v;
  using std::numbers::sqrt2_v;

  constexpr std::complex<Scalar> im(0, 1);

  int const N = static_cast<int>(input.size());
  Eigen::Matrix<Scalar, Eigen::Dynamic, 1> result(N);

  // For N=0, return empty vector
  if (N == 0) {
	return result;
  }

  // For N=1, just return the input
  if (N == 1) {
	result(0) = input(0);
	return result;
  }

  auto weights =
	  std::views::iota(0, N) |
	  std::views::transform([N, im](int n) -> std::complex<Scalar> {
		return std::sqrt(static_cast<Scalar>(2 * N)) *
			   std::exp(im * (n * pi_v<Scalar>) / static_cast<Scalar>(2 * N));
	  }) |
	  std::ranges::to<std::vector>();

  auto ww = Eigen::Map<Eigen::Vector<std::complex<Scalar>, Eigen::Dynamic>>(
	  weights.data(), static_cast<Eigen::Index>(weights.size()));
  ww(0) *= sqrt2_v<Scalar>;

  Eigen::Vector<std::complex<Scalar>, Eigen::Dynamic> ifft_in(2 * N);
  ifft_in.setZero(2 * N);
  ifft_in(Eigen::seq(0, N - 1)) = ww.array() * input.array();
  ifft_in(Eigen::seq(N + 1, Eigen::last)) =
	  -im * ww(Eigen::seq(1, Eigen::last)).array() *
	  input(Eigen::seq(1, Eigen::last)).reverse().array();

  Eigen::FFT<Scalar> fft;
  Eigen::Vector<std::complex<Scalar>, Eigen::Dynamic> ifft_out(2 * N);
  fft.inv(ifft_out, ifft_in);

  return ifft_out(Eigen::seq(0, N - 1)).real();
}

}  // namespace utils::transform