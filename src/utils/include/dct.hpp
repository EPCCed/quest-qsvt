//
// Created by Erich Essmann on 20/03/2025.
//
#pragma once

#include "config/eigen.hpp"
#include <Eigen/Eigen>
#include <unsupported/Eigen/FFT>
#include <complex>
#include <numbers>
#include <vector>
#include <ranges>

namespace utils::transform {

/**
 * @brief Performs a Discrete Cosine Transform Type-II (DCT-II) using Eigen's FFT.
 *
 * The DCT-II is defined as:
 * X[k] = Σ(n=0 to N-1) x[n] * cos(π(2n+1)k/(2N)) for k = 0, 1, ..., N-1
 *
 * @tparam Scalar  The scalar type (float, double, etc.)
 * @param input    Input vector to transform
 * @return         DCT-II coefficients
 */
template <typename Scalar>
Eigen::Matrix<Scalar, Eigen::Dynamic, 1> dct2(const Eigen::Matrix<Scalar, Eigen::Dynamic, 1>& input) {
    using std::numbers::pi;
    constexpr std::complex<Scalar> j(0, 1);

    const int N = input.size();
    Eigen::Matrix<Scalar, Eigen::Dynamic, 1> result(N);

    // For N=0, return empty vector
    if (N == 0) return result;

    // For N=1, just return the input
    if (N == 1) {
        result(0) = input(0);
        return result;
    }

    // Prepare input for real-to-complex FFT
    Eigen::Matrix<Scalar, Eigen::Dynamic, 1> padded_input(2*N);
    for (int n = 0; n < N; n++) {
        padded_input(n) = input(n);
        padded_input(2*N-1-n) = input(n);  // Mirror padding
    }

    // Perform FFT
    Eigen::FFT<Scalar> fft;
    Eigen::Vector<std::complex<Scalar>, Eigen::Dynamic> fft_result;
    fft.fwd(fft_result, padded_input);

    // Extract and scale the DCT coefficients
    for (int k = 0; k < N; k++) {
        Scalar scale = Scalar(k == 0 ? 1.0 / std::sqrt(N) : std::sqrt(2.0 / N));
        result(k) = scale * std::real(fft_result[k] * std::exp(-j * Scalar(pi * k / (2*N))));
    }

    return result;
}

/**
 * @brief Performs an Inverse Discrete Cosine Transform Type-III (DCT-III/IDCT) using Eigen's FFT.
 *
 * The DCT-III is defined as:
 * x[n] = (1/2)X[0] + Σ(k=1 to N-1) X[k] * cos(π(2n+1)k/(2N)) for n = 0, 1, ..., N-1
 *
 * @tparam Scalar  The scalar type (float, double, etc.)
 * @param input    DCT coefficients to inverse transform
 * @return         Reconstructed signal
 */
template <typename Scalar>
Eigen::Matrix<Scalar, Eigen::Dynamic, 1> idct2(const Eigen::Matrix<Scalar, Eigen::Dynamic, 1>& input) {
    using std::numbers::pi;
    constexpr std::complex<Scalar> j(0, 1);

    const int N = input.size();
    Eigen::Matrix<Scalar, Eigen::Dynamic, 1> result(N);

    // For N=0, return empty vector
    if (N == 0) return result;

    // For N=1, just return the input
    if (N == 1) {
        result(0) = input(0);
        return result;
    }

    // Prepare input for complex-to-real IFFT
    Eigen::Matrix<std::complex<Scalar>, Eigen::Dynamic, 1> padded_input = Eigen::Matrix<std::complex<Scalar>, Eigen::Dynamic, 1>::Zero(2*N);

    // Scale DCT coefficients for IFFT
    for (int k = 0; k < N; k++) {
        Scalar scale = Scalar(k == 0 ? 1.0 / std::sqrt(N) : std::sqrt(2.0 / N));
        padded_input[k] = scale * input(k) * std::exp(j * Scalar(pi * k / (2*N)));
        if (k > 0 && k < 2*N-k) {
            padded_input[2*N-k] = std::conj(padded_input[k]);
        }
    }

    // Perform IFFT
    Eigen::FFT<Scalar> fft;
    Eigen::Vector<Scalar, Eigen::Dynamic> ifft_result;
    fft.inv(ifft_result, padded_input);

    // Extract the IDCT result
    for (int n = 0; n < N; n++) {
        result(n) = ifft_result[n];
    }

    return result;
}

} // namespace utils::transform

