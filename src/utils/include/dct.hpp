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

  Eigen::Matrix<Scalar, Eigen::Dynamic, 1> padded_input(2 * N);
  padded_input << input.reverse(), input;

  Eigen::FFT<Scalar> fft;
  Eigen::Vector<std::complex<Scalar>, Eigen::Dynamic> fft_result;
  fft_result = fft.fwd(padded_input);

  auto phase_factors =
	  std::views::iota(0, 2 * N - 1) | std::views::transform([N, im](Scalar n) {
		return std::exp(
			(-im * (2 * pi_v<Scalar>)*static_cast<Scalar>(N - 0.5) * n) /
			static_cast<Scalar>(2 * N));
	  });

  auto scaled_result = std::views::zip(fft_result, phase_factors) |
					   std::views::transform([](auto const& pair) {
						 auto&& [val, phase] = pair;
						 return (val / phase).real();
					   }) |
					   std::views::take(N) |
					   std::views::transform([N](Scalar val) {
						 return val / (std::sqrt(static_cast<Scalar>(2 * N)));
					   }) |
					   std::ranges::to<std::vector>();

  scaled_result.at(0) = scaled_result.at(0) / sqrt2_v<Scalar>;

  result = Eigen::Map<Eigen::Vector<Scalar, Eigen::Dynamic>>(
	  scaled_result.data(), static_cast<Eigen::Index>(scaled_result.size()));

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
Eigen::Matrix<Scalar, Eigen::Dynamic, 1> idct2(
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
  auto scaled_input = input;
  scaled_input(0) = scaled_input(0) * sqrt2_v<Scalar>;
  scaled_input = std::sqrt(static_cast<Scalar>(2 * N)) * scaled_input;

  Eigen::Matrix<Scalar, Eigen::Dynamic, 1> padded_input(2 * N);
  padded_input << scaled_input, 0,
	  -(scaled_input(Eigen::seq(1, Eigen::last)).reverse());

  auto phase_factors =
	  std::views::iota(0, 2 * N - 1) | std::views::transform([N, im](Scalar n) {
		return std::exp(
			(-im * (2 * pi_v<Scalar>)*static_cast<Scalar>(N - 0.5) * n) /
			static_cast<Scalar>(2 * N));
	  });

  auto ifft_input = std::views::zip(padded_input, phase_factors) |
					std::views::transform([](auto const& pair) -> std::complex<Scalar> {
					  auto&& [val, phase] = pair;
					  return val * phase;
					}) |
					std::ranges::to<std::vector>();

  Eigen::FFT<Scalar> fft;
  std::vector<std::complex<Scalar>> ifft_output(ifft_input.size());
  fft.inv(ifft_output, ifft_input);

  Eigen::Map<Eigen::Vector<std::complex<Scalar>, Eigen::Dynamic>> out_map(
	  ifft_output.data(), static_cast<Eigen::Index>(ifft_output.size()));
  result = out_map(Eigen::seq(0, N - 1)).reverse().real();

  return result;
}

}  // namespace utils::transform
