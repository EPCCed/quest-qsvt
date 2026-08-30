#pragma once

#include "conversion.hpp"
#include "fft_lifecycle.hpp"

namespace qsp_tools::polynomial {

namespace detail {
template <typename Scalar, Basis B>
[[nodiscard]] constexpr auto compatible_basis_params(
		Polynomial<Scalar, B> const& lhs,
		Polynomial<Scalar, B> const& rhs) noexcept -> bool {
	return lhs.params().template compatible_with<B>(rhs.params());
}

[[nodiscard]] constexpr auto product_size(int left, int right) noexcept
		-> std::optional<int> {
	if (left <= 0 || right <= 0) {
		return 0;
	}
	auto const count = static_cast<std::int64_t>(left) + right - 1;
	if (count > std::numeric_limits<int>::max()) {
		return std::nullopt;
	}
	return static_cast<int>(count);
}
}  // namespace detail

// =================================
// Multiplication kernels
// =================================

// --- Monomial & Laurent: FFT convolution with explicit 1/Nfft normalization
template <typename Scalar, Basis B>
	requires(B == Basis::Monomial || B == Basis::Laurent)
auto multiply(Polynomial<Scalar, B> const& a, Polynomial<Scalar, B> const& b)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError> try {
	if (!detail::compatible_basis_params(a, b)) {
		return std::unexpected(PolynomialError::IncompatibleBasisParameters);
	}
	if (a.size() == 0 || b.size() == 0) {
		return Polynomial<Scalar, B>{typename Polynomial<Scalar, B>::Vec{}, 0,
		                             a.params()};
	}
	using real_type = real_t<Scalar>;
	using complex_type = std::complex<real_type>;

	auto [emin_a, emax_a] = a.allocated_range();
	auto [emin_b, emax_b] = b.allocated_range();
	(void)emax_a;
	(void)emax_b;
	auto const emin_wide = static_cast<std::int64_t>(emin_a) + emin_b;
	auto const count_wide = static_cast<std::int64_t>(a.size()) + b.size() - 1;
	if (emin_wide < std::numeric_limits<int>::min() ||
	    emin_wide > std::numeric_limits<int>::max() ||
	    count_wide > std::numeric_limits<int>::max() ||
	    emin_wide + count_wide - 1 > std::numeric_limits<int>::max()) {
		return std::unexpected(PolynomialError::ExponentRangeOverflow);
	}
	int const emin = static_cast<int>(emin_wide);
	int const n = static_cast<int>(count_wide);
	if (a.size() == 1) {
		auto a_coeff = a.coeffs_dense()[0];
		auto b_coeffs = b.coeffs_dense();

		return Polynomial<Scalar, B>(a_coeff * b_coeffs, emin, b.params());
	}
	if (b.size() == 1) {
		auto b_coeff = b.coeffs_dense()[0];
		auto a_coeffs = a.coeffs_dense();

		return Polynomial<Scalar, B>(b_coeff * a_coeffs, emin, a.params());
	}

	auto const Nfft = std::bit_ceil<std::size_t>(static_cast<std::size_t>(n));
	if (Nfft >
	    static_cast<std::size_t>(std::numeric_limits<Eigen::Index>::max())) {
		return std::unexpected(PolynomialError::ResourceOverflow);
	}

	Eigen::VectorX<complex_type> va(static_cast<Eigen::Index>(Nfft));
	Eigen::VectorX<complex_type> vb(static_cast<Eigen::Index>(Nfft));
	va.setZero();
	vb.setZero();

	// Load data into complex buffers
	for (int i = 0; i < a.size(); ++i) {
		if constexpr (complex_number<Scalar>) {
			va[i] =
					complex_type(a.coeffs_dense()[i].real(), a.coeffs_dense()[i].imag());
		} else {
			va[i] = complex_type(static_cast<real_type>(a.coeffs_dense()[i]),
			                     real_type{0});
		}
	}
	for (int i = 0; i < b.size(); ++i) {
		if constexpr (complex_number<Scalar>) {
			vb[i] =
					complex_type(b.coeffs_dense()[i].real(), b.coeffs_dense()[i].imag());
		} else {
			vb[i] = complex_type(static_cast<real_type>(b.coeffs_dense()[i]),
			                     real_type{0});
		}
	}

	Eigen::VectorX<complex_type> fa(static_cast<Eigen::Index>(Nfft));
	Eigen::VectorX<complex_type> fb(static_cast<Eigen::Index>(Nfft));
	Eigen::VectorX<complex_type> fc(static_cast<Eigen::Index>(Nfft));
	Eigen::VectorX<complex_type> vc(static_cast<Eigen::Index>(Nfft));
	{
		// Keep the complete local Eigen/FFTW engine lifetime under the shared
		// lifecycle lock. Buffer packing and output conversion remain concurrent.
#if defined(EIGEN_FFTW_DEFAULT)
		auto fft_lifecycle_lock =
				std::scoped_lock{utils::transform::fft_lifecycle::process_mutex()};
#endif
		Eigen::FFT<real_type> fft;
		fft.SetFlag(Eigen::FFT<real_type>::Unscaled);
		fft.fwd(fa, va);
		fft.fwd(fb, vb);
		fc = (fa.array() * fb.array()).matrix();
		fft.inv(vc, fc);
	}

	real_type const invN = real_type(1) / real_type(Nfft);
	vc *= invN;

	typename Polynomial<Scalar, B>::Vec c(n);
	for (int i = 0; i < n; ++i) {
		if constexpr (complex_number<Scalar>) {
			c[i] = Scalar(vc[i].real(), vc[i].imag());
		} else {
			c[i] = static_cast<Scalar>(vc[i].real());
		}
	}

	return Polynomial<Scalar, B>{std::move(c), emin, a.params()};
} catch (std::bad_alloc const&) {
	return std::unexpected(PolynomialError::AllocationFailure);
} catch (std::length_error const&) {
	return std::unexpected(PolynomialError::ResourceOverflow);
}

// --- Chebyshev (real): DCT-III to values, pointwise multiply, DCT-II back
// (orthonormal) ---
template <typename Scalar, Basis B>
	requires(B == Basis::Chebyshev && !complex_number<Scalar>)
auto multiply(Polynomial<Scalar, B> const& a, Polynomial<Scalar, B> const& b)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError> try {
	if (!detail::compatible_basis_params(a, b)) {
		return std::unexpected(PolynomialError::IncompatibleBasisParameters);
	}
	using real_type = real_t<Scalar>;
	using real_vec = Eigen::VectorX<real_type>;
	using scalar_vec = typename Polynomial<Scalar, B>::Vec;

	int const na = a.size();
	int const nb = b.size();
	if (na == 0 || nb == 0) {
		return Polynomial<Scalar, B>{typename Polynomial<Scalar, B>::Vec{}, 0,
		                             a.params()};
	}
	auto const product_count = detail::product_size(na, nb);
	if (!product_count) {
		return std::unexpected(PolynomialError::ExponentRangeOverflow);
	}
	int const N = *product_count;

	scalar_vec ac = scalar_vec::Zero(N);
	ac.head(na) = a.coeffs_dense();
	scalar_vec bc = scalar_vec::Zero(N);
	bc.head(nb) = b.coeffs_dense();

	auto scale_to_dct3 = [&](scalar_vec const& c) -> real_vec {
		real_vec X = c.template cast<real_type>();
		real_type const s = std::sqrt(real_type(2) / real_type(N));
		if (N > 0) {
			X[0] /=
					(s / std::numbers::sqrt2_v<real_type>);  // divide by s*\f$\alpha\f$0
		}
		for (int k = 1; k < N; ++k) {
			X[k] /= s;  // divide by s*\f$\alpha\f$k
		}
		return X;
	};

	real_vec Xa = scale_to_dct3(ac);
	real_vec Xb = scale_to_dct3(bc);

	// Values on Gauss nodes
	auto ya = utils::transform::dct3(Xa);
	auto yb = utils::transform::dct3(Xb);

	real_vec y = (ya.array() * yb.array()).matrix();

	// Back to Chebyshev coefficients
	auto Xc = utils::transform::dct2(y);

	auto scale_from_dct2 = [&](real_vec const& X) -> scalar_vec {
		real_vec c = X;
		real_type const s = std::sqrt(real_type(2) / real_type(N));
		if (N > 0) {
			c[0] *=
					(s /
			     std::numbers::sqrt2_v<real_type>);  // multiply by s*\f$\alpha\f$0
		}
		for (int k = 1; k < N; ++k) {
			c[k] *= s;  // multiply by s*\f$\alpha\f$k
		}
		return c.template cast<Scalar>();
	};

	scalar_vec c = scale_from_dct2(Xc);
	return Polynomial<Scalar, B>{std::move(c), 0, a.params()};
} catch (std::bad_alloc const&) {
	return std::unexpected(PolynomialError::AllocationFailure);
} catch (std::length_error const&) {
	return std::unexpected(PolynomialError::ResourceOverflow);
}

// --- Chebyshev (complex): identity T_m T_n = ½(T_{m+n}+T_|m-n|) ---
template <typename Scalar, Basis B>
	requires(B == Basis::Chebyshev && complex_number<Scalar>)
auto multiply(Polynomial<Scalar, B> const& a, Polynomial<Scalar, B> const& b)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError> try {
	if (!detail::compatible_basis_params(a, b)) {
		return std::unexpected(PolynomialError::IncompatibleBasisParameters);
	}
	using Vec = typename Polynomial<Scalar, B>::Vec;
	int const na = a.size();
	int const nb = b.size();
	if (na == 0 || nb == 0) {
		return Polynomial<Scalar, B>{typename Polynomial<Scalar, B>::Vec{}, 0,
		                             a.params()};
	}

	auto const product_count = detail::product_size(na, nb);
	if (!product_count) {
		return std::unexpected(PolynomialError::ExponentRangeOverflow);
	}
	Vec c = Vec::Zero(*product_count);
	for (int i = 0; i < na; ++i) {
		for (int j = 0; j < nb; ++j) {
			auto prod = a.coeffs_dense()[i] * b.coeffs_dense()[j];
			c[i + j] += Scalar(0.5) * prod;
			c[std::abs(i - j)] += Scalar(0.5) * prod;
		}
	}
	return Polynomial<Scalar, B>{std::move(c), 0, a.params()};
} catch (std::bad_alloc const&) {
	return std::unexpected(PolynomialError::AllocationFailure);
} catch (std::length_error const&) {
	return std::unexpected(PolynomialError::ResourceOverflow);
}

// --- Hermite: linearization (probabilists/physicists) ---
template <typename Scalar, Basis B>
	requires(B == Basis::Hermite)
auto multiply(Polynomial<Scalar, B> const& a, Polynomial<Scalar, B> const& b)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError> try {
	if (!detail::compatible_basis_params(a, b)) {
		return std::unexpected(PolynomialError::IncompatibleBasisParameters);
	}
	using Vec = typename Polynomial<Scalar, B>::Vec;
	int const na = a.size();
	int const nb = b.size();
	if (na == 0 || nb == 0) {
		return Polynomial<Scalar, B>{typename Polynomial<Scalar, B>::Vec{}, 0,
		                             a.params()};
	}

	bool const phys =
			a.params().hermite_convention() == HermiteConvention::Physicists;
	auto const product_count = detail::product_size(na, nb);
	if (!product_count) {
		return std::unexpected(PolynomialError::ExponentRangeOverflow);
	}
	Vec out = Vec::Zero(*product_count);

	auto binom = [](int n, int k) -> long double {
		if (k < 0 || k > n) {
			return 0.L;
		}
		if (k == 0 || k == n) {
			return 1.L;
		}
		long double r = 1;
		for (int i = 1; i <= k; ++i) {
			r = r * (n - k + i) / i;
		}
		return r;
	};
	auto fact = [](int k) -> long double {
		long double r = 1;
		for (int i = 2; i <= k; ++i) {
			r *= i;
		}
		return r;
	};

	for (int m = 0; m < na; ++m) {
		for (int n = 0; n < nb; ++n) {
			auto const am = a.coeffs_dense()[m];
			auto const bn = b.coeffs_dense()[n];
			int const t = std::min(m, n);
			for (int k = 0; k <= t; ++k) {
				long double coef = fact(k) * binom(m, k) * binom(n, k);
				if (phys) {
					coef *= std::ldexp(1.L, k);  // 2^k
				}
				int const deg = m + n - (2 * k);
				out[deg] += Scalar(coef) * am * bn;
			}
		}
	}
	return Polynomial<Scalar, B>{std::move(out), 0, a.params()};
} catch (std::bad_alloc const&) {
	return std::unexpected(PolynomialError::AllocationFailure);
} catch (std::length_error const&) {
	return std::unexpected(PolynomialError::ResourceOverflow);
}

// --- Default fallback for other bases: convert -> Monomial -> multiply ->
// convert back ---
template <typename Scalar, Basis B>
	requires(B != Basis::Monomial && B != Basis::Laurent &&
           B != Basis::Chebyshev && B != Basis::Hermite)
auto multiply(Polynomial<Scalar, B> const& a, Polynomial<Scalar, B> const& b)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError> try {
	if (!detail::compatible_basis_params(a, b)) {
		return std::unexpected(PolynomialError::IncompatibleBasisParameters);
	}
	if (a.size() == 0 || b.size() == 0) {
		return Polynomial<Scalar, B>{typename Polynomial<Scalar, B>::Vec{}, 0,
		                             a.params()};
	}
	return a.template convert_to<Basis::Monomial>().and_then(
			[&b](auto const& lhs_monomial) {
				return b.template convert_to<Basis::Monomial>()
		        .and_then([&lhs_monomial](auto const& rhs_monomial) {
							return multiply(lhs_monomial, rhs_monomial);
						})
		        .and_then([](auto const& product) {
							return product.template convert_to<B>();
						});
			});
} catch (std::bad_alloc const&) {
	return std::unexpected(PolynomialError::AllocationFailure);
} catch (std::length_error const&) {
	return std::unexpected(PolynomialError::ResourceOverflow);
}

}  // namespace qsp_tools::polynomial
