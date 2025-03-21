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

namespace internals {
constexpr int kronecker_delta(int i, int j) {
  return i == j ? 1 : 0;
}
}  // namespace internals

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

  Eigen::Matrix<Scalar, Eigen::Dynamic, 1> even_extended_input(2 * N);
  even_extended_input << input, input.reverse();
  auto const indices = std::views::iota(0, N);

  Eigen::FFT<Scalar> fft;
  Eigen::Vector<std::complex<Scalar>, Eigen::Dynamic> fft_out;
  fft_out = fft.fwd(even_extended_input);

  auto phase_factors = indices | std::views::transform([N, im](int n) {
						 return std::exp((-im * (pi_v<Scalar> * n)) /
										 static_cast<Scalar>(2 * N));
					   });

  auto extracted_output = fft_out | std::views::take(N);
  assert(extracted_output.size() == phase_factors.size());

  auto phase_corrected = std::views::zip(extracted_output, phase_factors) |
						 std::views::transform([](auto const& pair) -> Scalar {
						   auto&& [val, phase] = pair;
						   return std::real(phase * val);
						 });

  auto weights = indices | std::views::transform([N](int i) -> Scalar {
				   return std::sqrt(static_cast<Scalar>(
										2 - internals::kronecker_delta(i, 0)) /
									static_cast<Scalar>(N));
				 });

  auto scaled_result = std::views::zip(weights, phase_corrected) |
					   std::views::transform([](auto const& pair) -> Scalar {
						 auto&& [weight, val] = pair;
						 return weight * val;
					   }) |
					   std::ranges::to<std::vector>();

  result = Eigen::Map<Eigen::Vector<Scalar, Eigen::Dynamic>>(
	  scaled_result.data(), static_cast<Eigen::Index>(scaled_result.size()));

  return result;
}

/**
 * @brief Performs a Discrete Cosine Transform Type-III (DCT-III/IDCT)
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

  auto const indices = std::views::iota(0, N);
  auto shift_factors =
	  indices | std::views::transform([N, im](int n) {
		return std::exp((im * (pi_v<Scalar> * n)) / static_cast<Scalar>(2 * N));
	  }) |
	  std::ranges::to<std::vector>();

  Eigen::Map<Eigen::Vector<std::complex<Scalar>, Eigen::Dynamic> const>
	  shift_vec(shift_factors.data(),
				static_cast<Eigen::Index>(shift_factors.size()));

  auto shifted_input = (input.array() * shift_vec.array()).matrix();

  Eigen::Matrix<std::complex<Scalar>, Eigen::Dynamic, 1> even_extended_input(2 * N);
  even_extended_input << shifted_input, shifted_input.reverse();

  Eigen::FFT<Scalar> fft;
  Eigen::Vector<std::complex<Scalar>, Eigen::Dynamic> fft_out;
  fft_out = fft.inv(even_extended_input);

  auto phase_factors = indices | std::views::transform([N, im](int n) {
						 return std::exp((-im * (pi_v<Scalar> * n)) /
										 static_cast<Scalar>(2 * N));
					   });

  auto extracted_output = fft_out | std::views::take(N);
  assert(extracted_output.size() == phase_factors.size());

  auto phase_corrected = std::views::zip(extracted_output, phase_factors) |
						 std::views::transform([](auto const& pair) -> Scalar {
						   auto&& [val, phase] = pair;
						   return std::real(phase * val);
						 });

  auto weights = indices | std::views::transform([N](int i) -> Scalar {
				   return std::sqrt(static_cast<Scalar>(
										2 - internals::kronecker_delta(i, 0)) /
									static_cast<Scalar>(N));
				 });

  auto scaled_result = std::views::zip(weights, phase_corrected) |
					   std::views::transform([](auto const& pair) -> Scalar {
						 auto&& [weight, val] = pair;
						 return weight * val;
					   }) |
					   std::ranges::to<std::vector>();

  result = Eigen::Map<Eigen::Vector<Scalar, Eigen::Dynamic>>(
	  scaled_result.data(), static_cast<Eigen::Index>(scaled_result.size()));

  return result;
}
}  // namespace utils::transform
