//
// Created by Erich Essmann on 20/03/2025.
//
#pragma once

#include "config/eigen.hpp"
#include "fft_lifecycle.hpp"

#include <complex>
#include <Eigen/Dense>
#include <numbers>
#include <range/v3/range/conversion.hpp>
#include <range/v3/view/iota.hpp>
#include <range/v3/view/transform.hpp>
#include <unsupported/Eigen/FFT>
#include <vector>

namespace utils::transform {

/**
 * @file dct.hpp
 * @brief Discrete Cosine Transforms (Types I–IV) using Eigen backends.
 *
 * Efficient DCT‑II/III/IV implementations are provided via FFT‑based
 * constructions with symmetry extensions and explicit scaling compatible with
 * Chebyshev coefficient routines elsewhere in the project. DCT‑I is computed
 * via a direct matrix form for clarity and validation.
 *
 * Requirements
 * - Inputs are Eigen column vectors (`N×1`).
 * - Real and complex scalar types are supported; complex inputs produce complex
 *   outputs while real inputs return real vectors.
 */

namespace details {

constexpr auto kronecker(Eigen::Index i, Eigen::Index j) -> Eigen::Index {
	return (i == j) ? 1 : 0;
}

/// If A != Dynamic and B != Dynamic, returns A+B; else returns Dynamic.
constexpr auto sum_or_dynamic(auto A, auto B) {
	return (A != Eigen::Dynamic && B != Eigen::Dynamic) ? (A + B)
	                                                    : Eigen::Dynamic;
}

/// Returns `ctDim` if it's != Dynamic, otherwise returns `rtDim`.
constexpr auto compiletime_or_runtime(auto ctDim, auto rtDim) {
	return (ctDim == Eigen::Dynamic) ? rtDim : ctDim;
}

template <typename Val>
concept complex_value =
		std::is_same_v<Val, std::complex<typename Val::value_type>>;
}  // namespace details

/**
 * @brief Discrete Cosine Transform Type‑II (DCT‑II) via an FFT construction.
 *
 * Uses an even extension and FFT to compute DCT‑II coefficients. Scaling is
 * chosen to interoperate with Chebyshev conversions; complex inputs produce
 * complex outputs, real inputs produce real outputs.
 *
 * Definition (unscaled): X[k] = Σ_{n=0}^{N−1} x[n] cos(π(2n+1)k/(2N)).
 *
 * @tparam Derived Eigen column‑vector expression type (`N×1`).
 * @param input    Input vector to transform (length N).
 * @return         DCT‑II coefficients (length N).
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
	static_assert(M_ == 1);

	constexpr int Options = vector_t::Options;

	using std::numbers::pi_v;
	using std::numbers::sqrt2_v;

	// Dimensions of A:
	auto const N = input.rows();

	using complex_vector_t = Eigen::Matrix<ComplexScalar, N_, M_, Options>;

	auto padded_length = [](auto n) {
		if constexpr (details::complex_value<Scalar>) {
			return details::sum_or_dynamic(n, n);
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
	auto weights =
			indices | ranges::views::transform([N, im](int k) -> ComplexScalar {
				auto phase =
						std::exp((-im * (static_cast<RealScalar>(k) * pi_v<RealScalar>)) /
		                 static_cast<ComplexScalar>(RealScalar(2) *
		                                            static_cast<RealScalar>(N))) /
						std::sqrt(static_cast<ComplexScalar>(RealScalar(2) *
		                                             static_cast<RealScalar>(N)));
				if (N % 2 == 0 && !details::complex_value<Scalar>) {
					phase *= ComplexScalar{2};
				}
				return k == 0 ? phase / sqrt2_v<RealScalar> : phase;
			}) |
			ranges::to<std::vector>();
	Eigen::Map<complex_vector_t const> ww(
			weights.data(), static_cast<Eigen::Index>(weights.size()));

	padded_vector_t padded_input(
			padded_length(details::compiletime_or_runtime(N_, N)));

	if (details::complex_value<Scalar> || (N % 2 != 0)) {
		padded_input.resize(2 * N);
		padded_input << input, input.reverse();
	} else {
		padded_input.resize(N);
		padded_input << input(
				Eigen::seq(0, Eigen::indexing::last - 1, Eigen::fix<2>)),
				input(Eigen::seq(Eigen::indexing::last, 1, Eigen::fix<-2>));
	}

	padded_complex_vector_t fft_out;
	{
#if defined(EIGEN_FFTW_DEFAULT)
		auto fft_lifecycle_lock = std::scoped_lock{fft_lifecycle::process_mutex()};
#endif
		Eigen::FFT<RealScalar> fft;
		fft_out = fft.fwd(padded_input);
	}

	if constexpr (details::complex_value<Scalar>) {
		result = (ww.array() * fft_out(Eigen::seq(0, N - 1)).array()).matrix();

	} else {
		result =
				(ww.array() * fft_out(Eigen::seq(0, N - 1)).array()).matrix().real();
	}

	return result;
}

/**
 * @brief Discrete Cosine Transform Type‑III (DCT‑III), adjoint of DCT‑II.
 *
 * Chosen scaling makes `dct3(dct2(x))` recover `x` for typical inputs aside
 * from the conventional first‑element factor.
 *
 * @tparam Derived Eigen column‑vector expression type (`N×1`).
 * @param input    Input vector to transform (length N).
 * @return         DCT‑III coefficients (length N).
 */
template <typename Derived>
auto dct3(Eigen::MatrixBase<Derived> const& input) ->
		typename Derived::PlainObject {
	using vector_t = typename Derived::PlainObject;
	using Scalar = typename vector_t::Scalar;
	using RealScalar = typename vector_t::RealScalar;
	using ComplexScalar = std::complex<RealScalar>;

	constexpr int N_ = vector_t::RowsAtCompileTime;
	constexpr int M_ = vector_t::ColsAtCompileTime;
	static_assert(M_ == 1);

	constexpr int Options = vector_t::Options;

	using std::numbers::pi_v;
	using std::numbers::sqrt2_v;

	// Dimensions of A:
	auto const N = input.rows();

	using complex_vector_t = Eigen::Matrix<ComplexScalar, N_, M_, Options>;

	auto padded_length = [](auto n) {
		if constexpr (details::complex_value<Scalar>) {
			return details::sum_or_dynamic(n, n);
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

	auto weights =
			ranges::views::iota(0, N) |
			ranges::views::transform([N, im](int k) -> ComplexScalar {
				return std::sqrt(static_cast<ComplexScalar>(
									 RealScalar(2) * static_cast<RealScalar>(N))) *
		           std::exp(im * (k * pi_v<RealScalar>) /
		                    static_cast<ComplexScalar>(RealScalar(2) *
		                                               static_cast<RealScalar>(N)));
			}) |
			ranges::to<std::vector>();

	Eigen::Map<complex_vector_t> ww(weights.data(),
	                                static_cast<Eigen::Index>(weights.size()));
	if (details::complex_value<Scalar> || (N % 2 != 0)) {
		ww(0) *= sqrt2_v<RealScalar>;
	} else {
		ww(0) /= sqrt2_v<RealScalar>;
	}

	padded_complex_vector_t ifft_in(
			padded_length(details::compiletime_or_runtime(N_, N)));
	ifft_in.setZero(padded_length(N));
	if (details::complex_value<Scalar> || (N % 2) != 0) {
		ifft_in(Eigen::seq(0, N - 1)) = ww.array() * input.array();
		ifft_in(Eigen::seq(N + 1, Eigen::indexing::last)) =
				-im * ww(Eigen::seq(1, Eigen::indexing::last)).array() *
				input(Eigen::seq(1, Eigen::indexing::last)).reverse().array();

		padded_complex_vector_t ifft_out;
		{
#if defined(EIGEN_FFTW_DEFAULT)
			auto fft_lifecycle_lock =
					std::scoped_lock{fft_lifecycle::process_mutex()};
#endif
			Eigen::FFT<RealScalar> fft;
			ifft_out = fft.inv(ifft_in);
		}

		if constexpr (details::complex_value<Scalar>) {
			return ifft_out(Eigen::seq(0, N - 1));
		} else {
			return ifft_out(Eigen::seq(0, N - 1)).real();
		}

	} else {
		ifft_in = (ww.array() * input.array()).matrix();

		padded_complex_vector_t ifft_out;
		{
#if defined(EIGEN_FFTW_DEFAULT)
			auto fft_lifecycle_lock =
					std::scoped_lock{fft_lifecycle::process_mutex()};
#endif
			Eigen::FFT<RealScalar> fft;
			ifft_out = fft.inv(ifft_in);
		}

		complex_vector_t out_vect = complex_vector_t::Zero(N);
		out_vect(Eigen::seq(0, Eigen::indexing::last - 1, Eigen::fix<2>)) =
				ifft_out(Eigen::seq(0, N / 2 - 1));
		out_vect(Eigen::seq(1, Eigen::indexing::last, Eigen::fix<2>)) =
				ifft_out(Eigen::seq(Eigen::indexing::last, N / 2, Eigen::fix<-1>));

		if constexpr (details::complex_value<Scalar>) {
			return out_vect;
		} else {
			return out_vect.real();
		}
	}
}

/**
 * @brief Discrete Cosine Transform Type‑I (DCT‑I) via explicit matrix.
 *
 * Computes the DCT‑I with endpoint scaling using a dense transform matrix.
 * Complexity O(N^2); recommended for modest N or validation.
 *
 * @tparam Derived Eigen column‑vector expression type (`N×1`).
 * @param input    Input vector (length N).
 * @return         DCT‑I coefficients (length N).
 */
template <typename Derived>
auto dct1(Eigen::MatrixBase<Derived> const& input) ->
		typename Derived::PlainObject {
	using vector_t = typename Derived::PlainObject;
	using Scalar = typename vector_t::Scalar;
	using RealScalar = typename vector_t::RealScalar;

	constexpr int N_ = vector_t::RowsAtCompileTime;
	constexpr int M_ = vector_t::ColsAtCompileTime;
	static_assert(M_ == 1);

	constexpr int Options = vector_t::Options;
	using matrix_t = Eigen::Matrix<RealScalar, N_, N_, Options>;

	using std::numbers::pi_v;
	using std::numbers::sqrt2_v;

	auto const N = input.rows();

	// For N=0, return empty vector
	if (N == 0) {
		return {};
	}

	// For N=1, just return the input
	if (N == 1) {
		return input;
	}

	// Transformation matrix
	matrix_t mat_dct;
	mat_dct.resize(N, N);

	for (Eigen::Index i = 0; i < N; ++i) {
		for (Eigen::Index j = 0; j < N; ++j) {
			mat_dct(i, j) =
					Scalar(1) /
					(sqrt(Scalar(1 + details::kronecker(i, 0) +
			                 details::kronecker(i, N - 1)))) *
					Scalar(1) /
					(sqrt(Scalar(1 + details::kronecker(j, 0) +
			                 details::kronecker(j, N - 1)))) *
					cos((pi_v<RealScalar> / Scalar(N - 1)) * RealScalar(i * j));
		}
	}

	vector_t y = mat_dct * input;

	// Scaling
	y *= sqrt(Scalar(2) / Scalar(N - 1));

	return y;
}

// ---------- DCT-IV -----------------------------------------------------------
/**
 * @brief Discrete Cosine Transform Type‑IV (DCT‑IV) via DCT‑II on an extension.
 *
 * Uses an odd–antisymmetric extension of length 2N, computes a DCT‑II, and
 * decimates to produce the DCT‑IV of the original input with appropriate
 * normalisation.
 *
 * @tparam Derived  Eigen column‑vector expression type (`N×1`).
 * @param input     Input vector (length N).
 * @return          DCT‑IV coefficients (length N).
 */
template <typename Derived>
auto dct4(Eigen::MatrixBase<Derived> const& input)
		-> Eigen::VectorX<typename Derived::Scalar> {
	using vector_t = typename Derived::PlainObject;
	using Scalar = typename vector_t::Scalar;
	using RealScalar = typename vector_t::RealScalar;

	constexpr int N_ = vector_t::RowsAtCompileTime;
	constexpr int M_ = vector_t::ColsAtCompileTime;
	static_assert(M_ == 1);

	constexpr int Options = vector_t::Options;
	auto padded_length = [](auto n) {
		if (n == Eigen::Dynamic) {
			return n;
		} else {
			return 2 * n;
		}
	};
	using padded_vector_t =
			Eigen::Matrix<RealScalar, padded_length(N_), 1, Options>;

	using std::numbers::sqrt2_v;

	auto const N = input.rows();

	// For N=0, return empty vector
	if (N == 0) {
		return {};
	}

	// For N=1, just return the input
	if (N == 1) {
		return input;
	}

	// Odd–antisymmetric extension
	padded_vector_t vec_z;
	vec_z.resize(2 * N);

	vec_z.head(N) = input;
	vec_z.tail(N) = -input.reverse();

	padded_vector_t vec_y = dct2(vec_z);
	vector_t output = vec_y(Eigen::seqN(Eigen::fix<1>, N, Eigen::fix<2>));
	output /= sqrt2_v<Scalar>;
	return output;
}

}  // namespace utils::transform
