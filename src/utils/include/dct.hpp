//
// Created by Erich Essmann on 20/03/2025.
//
#pragma once
#include "config/eigen.hpp"

#include <complex>
#include <Eigen/Eigen>
#include <numbers>
#include <range/v3/all.hpp>
#include <unsupported/Eigen/FFT>
#include <vector>

namespace utils::transform {

namespace internal {
/// If A != Dynamic and B != Dynamic, returns A+B; else returns Dynamic.
constexpr auto sum_or_dynamic(auto A, auto B) {
  return (A != Eigen::Dynamic && B != Eigen::Dynamic) ? (A + B)
													  : Eigen::Dynamic;
}

/// Returns `ctDim` if it's != Dynamic, otherwise returns `rtDim`.
constexpr auto compiletime_or_runtime(auto ctDim, auto rtDim) {
  return (ctDim == Eigen::Dynamic) ? rtDim : ctDim;
}
}  // namespace internal

template <typename Val>
concept complex_value =
	std::is_same_v<Val, std::complex<typename Val::value_type>>;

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
template <typename Derived>
auto dct2(Eigen::MatrixBase<Derived> const& input) ->
	typename Derived::PlainObject {
  using vector_t = typename Derived::PlainObject;
  using Scalar = typename vector_t::Scalar;
  using RealScalar = typename vector_t::RealScalar;
  using ComplexScalar = std::complex<RealScalar>;

  constexpr int N_ = vector_t::RowsAtCompileTime;
  constexpr int M_ = vector_t::ColsAtCompileTime;
  constexpr int Options = vector_t::Options;

  using std::numbers::pi_v;
  using std::numbers::sqrt2_v;

  // Dimensions of A:
  auto const N = input.rows();

  using complex_vector_t = Eigen::Matrix<ComplexScalar, N_, M_, Options>;

  auto padded_length = [](auto n) {
	if constexpr (complex_value<Scalar>) {
	  return internal::sum_or_dynamic(n, n);
	}

	if (n == Eigen::Dynamic) {
	  return n;
	} else {
	  return (n % 2 == 0) ? n : 2 * n;
	}
  };

  using padded_vector_t = Eigen::Matrix<Scalar, padded_length(N_), M_, Options>;
  using padded_complex_vector_t =
	  Eigen::Matrix<ComplexScalar, padded_length(N_), M_, Options>;

  constexpr ComplexScalar im(0, 1);

  vector_t result(N);

  // For N=0, return empty vector
  if (N == 0) {
	return result;
  }

  // For N=1, just return the input
  if (N == 1) {
	result(0) = input(0);
	return result;
  }

  auto const indices = ranges::views::iota(0, N);
  auto weights = indices |
				 ranges::views::transform([N, im](int k) -> ComplexScalar {
				   auto phase = std::exp((-im * (k * pi_v<RealScalar>)) /
										 static_cast<ComplexScalar>(2 * N)) /
								std::sqrt(static_cast<ComplexScalar>(2 * N));
				   if (N % 2 == 0 && !complex_value<Scalar>) {
					 phase *= ComplexScalar{2};
				   }
				   return k == 0 ? phase / sqrt2_v<RealScalar> : phase;
				 }) |
				 ranges::to<std::vector>();
  Eigen::Map<complex_vector_t const> ww(
	  weights.data(), static_cast<Eigen::Index>(weights.size()));

  padded_vector_t padded_input(
	  padded_length(internal::compiletime_or_runtime(N_, N)));

  if (complex_value<Scalar> || (N % 2 != 0)) {
	padded_input.resize(2 * N);
	padded_input << input, input.reverse();
  } else {
	padded_input.resize(N);
	padded_input << input(Eigen::seq(0, Eigen::last - 1, Eigen::fix<2>)),
		input(Eigen::seq(Eigen::last, 1, Eigen::fix<-2>));
  }

  Eigen::FFT<RealScalar> fft;
  padded_complex_vector_t fft_out = fft.fwd(padded_input);

  if constexpr (complex_value<Scalar>) {
	result = (ww.array() * fft_out(Eigen::seq(0, N - 1)).array()).matrix();

  } else {
	result =
		(ww.array() * fft_out(Eigen::seq(0, N - 1)).array()).matrix().real();
  }

  return result;
}

template <typename Derived>
auto dct3(Eigen::MatrixBase<Derived> const& input) ->
	typename Derived::PlainObject {
  using vector_t = typename Derived::PlainObject;
  using Scalar = typename vector_t::Scalar;
  using RealScalar = typename vector_t::RealScalar;
  using ComplexScalar = std::complex<RealScalar>;

  constexpr int N_ = vector_t::RowsAtCompileTime;
  constexpr int M_ = vector_t::ColsAtCompileTime;
  constexpr int Options = vector_t::Options;

  using std::numbers::pi_v;
  using std::numbers::sqrt2_v;

  // Dimensions of A:
  auto const N = input.rows();

  using complex_vector_t = Eigen::Matrix<ComplexScalar, N_, M_, Options>;

  auto padded_length = [](auto n) {
	if constexpr (complex_value<Scalar>) {
	  return internal::sum_or_dynamic(n, n);
	}

	if (n == Eigen::Dynamic) {
	  return n;
	} else {
	  return (n % 2 == 0) ? n : 2 * n;
	}
  };
  using padded_complex_vector_t =
	  Eigen::Matrix<ComplexScalar, padded_length(N_), M_, Options>;

  constexpr ComplexScalar im(0, 1);

  vector_t result(N);

  // For N=0, return empty vector
  if (N == 0) {
	return result;
  }

  // For N=1, just return the input
  if (N == 1) {
	result(0) = input(0);
	return result;
  }

  auto weights = ranges::views::iota(0, N) |
				 ranges::views::transform([N, im](int k) -> ComplexScalar {
				   return std::sqrt(static_cast<ComplexScalar>(2 * N)) *
						  std::exp(im * (k * pi_v<RealScalar>) /
								   static_cast<ComplexScalar>(2 * N));
				 }) |
				 ranges::to<std::vector>();

  Eigen::Map<complex_vector_t> ww(weights.data(),
								  static_cast<Eigen::Index>(weights.size()));
  if (complex_value<Scalar> || (N % 2 != 0)) {
	ww(0) *= sqrt2_v<RealScalar>;
  } else {
	ww(0) /= sqrt2_v<RealScalar>;
  }

  padded_complex_vector_t ifft_in(
	  padded_length(internal::compiletime_or_runtime(N_, N)));
  ifft_in.setZero(padded_length(N));
  if (complex_value<Scalar> || (N % 2) != 0) {
	ifft_in(Eigen::seq(0, N - 1)) = ww.array() * input.array();
	ifft_in(Eigen::seq(N + 1, Eigen::last)) =
		-im * ww(Eigen::seq(1, Eigen::last)).array() *
		input(Eigen::seq(1, Eigen::last)).reverse().array();

	Eigen::FFT<RealScalar> fft;
	padded_complex_vector_t ifft_out = fft.inv(ifft_in);

	if constexpr (complex_value<Scalar>) {
	  return ifft_out(Eigen::seq(0, N - 1));
	} else {
	  return ifft_out(Eigen::seq(0, N - 1)).real();
	}

  } else {
	ifft_in = (ww.array() * input.array()).matrix();

	Eigen::FFT<RealScalar> fft;
	padded_complex_vector_t ifft_out = fft.inv(ifft_in);

	complex_vector_t out_vect = complex_vector_t::Zero(N);
	out_vect(Eigen::seq(0, Eigen::last - 1, Eigen::fix<2>)) =
		ifft_out(Eigen::seq(0, N / 2 - 1));
	out_vect(Eigen::seq(1, Eigen::last, Eigen::fix<2>)) =
		ifft_out(Eigen::seq(Eigen::last, N / 2, Eigen::fix<-1>));

	if constexpr (complex_value<Scalar>) {
	  return out_vect;
	} else {
	  return out_vect.real();
	}
  }
}

}  // namespace utils::transform