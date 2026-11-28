#pragma once

#include "operations.hpp"

#include <range/v3/range/conversion.hpp>
#include <range/v3/view/enumerate.hpp>
#include <range/v3/view/transform.hpp>

namespace qsp_tools::polynomial {

// =========================
// evaluation kernels
// =========================

// --- Monomial: Horner ---
/**
 * @brief Evaluate in monomial basis via Horner’s method.
 */
template <typename PolyScalar, Basis B, typename Scalar>
	requires(B == Basis::Monomial)
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	using result_type =
			evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar>;
	result_type acc = Scalar{};
	for (int i = p.size() - 1; i >= 0; --i) {
		acc = static_cast<result_type>(p.coeffs_dense()[i]) + x * acc;
	}
	return acc;
}

/**
 * @brief Evaluate in Laurent basis via Horner on shifted exponents.
 *
 * Computes \f$P(x)=x^{m}\sum_{k=0}^{n-1} c_k x^k\f$ where \f$m\f$ is the
 * Laurent offset. This avoids per-term `pow` calls in hot paths.
 * Guards against x=0 with negative exponents for real x by returning +∞.
 */
template <typename PolyScalar, Basis B, typename Scalar>
	requires(B == Basis::Laurent)
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	using real_type = real_t<Scalar>;
	using result_type =
			evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar>;
	auto const n = p.size();
	if (n == 0) {
		return result_type{};
	}

	int const emin = p.offset();
	if constexpr (!complex_number<Scalar>) {
		if (emin < 0 && x == Scalar{0}) {
			spdlog::error("Laurent evaluate at 0 with negative order");
			return result_type{std::numeric_limits<real_type>::infinity()};
		}
	}

	auto pow_nonnegative = [](result_type base,
	                          std::uint64_t exp) -> result_type {
		result_type out = result_type{1};
		while (exp > 0) {
			if ((exp & 1) != 0) {
				out *= base;
			}
			exp >>= 1;
			if (exp > 0) {
				base *= base;
			}
		}
		return out;
	};

	// Horner on the non-negative part: q(x) = sum_i c_i x^i
	result_type q = static_cast<result_type>(p.coeffs_dense()[n - 1]);
	for (int i = n - 2; i >= 0; --i) {
		q = static_cast<result_type>(p.coeffs_dense()[i]) + (result_type{x} * q);
	}

	if (emin == 0) {
		return q;
	}
	if (emin > 0) {
		return q *
		       pow_nonnegative(result_type{x}, static_cast<std::uint64_t>(emin));
	}

	auto const magnitude =
			static_cast<std::uint64_t>(-(static_cast<std::int64_t>(emin) + 1)) + 1U;
	auto denom = pow_nonnegative(result_type{x}, magnitude);
	return q / denom;
}

/**
 * @brief Evaluate Chebyshev expansion using Clenshaw’s algorithm.
 */
template <typename PolyScalar, Basis B, typename Scalar>
	requires(B == Basis::Chebyshev)
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	return chebyshev::evaluate_chebyshev(p.coeffs_dense(), x);
}

/**
 * @brief Evaluate Hermite expansion via three-term recurrence.
 *
 * Supports probabilists (He_n) and physicists (H_n) variants selected by
 * `BasisParams::hermite_convention()`.
 */
template <typename PolyScalar, Basis B, typename Scalar>
	requires(B == Basis::Hermite)
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	using result_type =
			evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar>;

	auto size = p.size();
	auto const& coeffs = p.coeffs_dense();

	if (size == 0) {
		return result_type{};
	}
	if (size == 1) {
		return result_type{coeffs[0]};
	}
	bool const phys =
			p.params().hermite_convention() == HermiteConvention::Physicists;
	result_type y0 = result_type{1};
	result_type y1 = phys ? result_type(2) * result_type(x) : result_type(x);
	result_type acc = (coeffs[0] * y0) + (coeffs[1] * y1);
	for (int n = 1; n + 1 < size; ++n) {
		result_type y2 = phys ? ((result_type(2) * result_type(x) * y1) -
		                         (result_type(2) * result_type(n) * y0))
		                      : ((result_type(x) * y1) - (result_type(n) * y0));
		acc += coeffs[n + 1] * y2;
		y0 = y1;
		y1 = y2;
	}
	return acc;
}

/**
 * @brief Evaluate Laguerre(\f$\alpha\f$) expansion via three-term recurrence.
 *
 * Uses \f$L_0=1, L_1=1+\alpha−x\f$ and \f$(k+1)L_{k+1}=(2k+1+\alpha−x)L_k −
 * (k+\alpha)L_{k−1}\f$.
 */
template <typename PolyScalar, Basis B, typename Scalar>
	requires(B == Basis::Laguerre)
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	using result_type =
			evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar>;

	using real_type = real_t<Scalar>;
	auto size = p.size();
	auto const& coeffs = p.coeffs_dense();

	real_type const a = p.params().laguerre_alpha();
	if (size == 0) {
		return result_type{};
	}
	result_type L0 = result_type{1};
	if (size == 1) {
		return result_type{coeffs[0]} * L0;
	}
	result_type L1 = result_type(1 + a) - result_type(x);
	result_type acc = (coeffs[0] * L0) + (coeffs[1] * L1);
	for (int k = 1; k + 1 < size; ++k) {
		result_type L2 = ((result_type(2) * result_type(k) + result_type(1 + a) -
		                   result_type(x)) *
		                      L1 -
		                  result_type(k + a) * L0) /
		                 result_type(k + 1);
		acc += coeffs[k + 1] * L2;
		L0 = L1;
		L1 = L2;
	}
	return acc;
}

/**
 * @brief Evaluate Jacobi(\f$\alpha\f$,\f$\beta\f$) expansion via three-term
 * recurrence.
 *
 * Valid for generic \f$\alpha,\beta > −1\f$. Reduces to Legendre for
 * \f$\alpha=\beta=0\f$.
 */
template <typename PolyScalar, Basis B, typename Scalar>
	requires(B == Basis::Jacobi)
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	using result_type =
			evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar>;
	using real_type = real_t<Scalar>;
	auto size = p.size();
	auto const& coeffs = p.coeffs_dense();
	auto const params = p.params();

	real_type const a = params.jacobi_alpha();
	real_type const b = params.jacobi_beta();
	if (size == 0) {
		return result_type{};
	}
	result_type P0 = result_type{1};
	if (size == 1) {
		return coeffs[0] * P0;
	}
	result_type P1 = (result_type(a - b) / result_type(2)) +
	                 ((result_type(a + b + 2) / result_type(2)) * result_type(x));
	result_type acc = (coeffs[0] * P0) + (coeffs[1] * P1);
	for (int degree = 2; degree < size; ++degree) {
		auto const recurrence =
				detail::jacobi_recurrence_coefficients(degree, a, b);
		result_type P2 = ((result_type(recurrence.x) * result_type(x)) +
		                  result_type(recurrence.constant)) *
		                     P1 -
		                 result_type(recurrence.previous) * P0;
		acc += coeffs[degree] * P2;
		P0 = P1;
		P1 = P2;
	}
	return acc;
}

template <typename PolyScalar, Basis B, typename Scalar>
auto evaluate(Polynomial<PolyScalar, B> const& /*unused*/,
              Scalar const& /*unused*/)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	// Should never be called - Base case
	assert(false);
	return 0;
}

template <typename Scalar, Basis B>
auto multiply(Polynomial<Scalar, B> const& /*unused*/,
              Polynomial<Scalar, B> const& /*unused*/)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError> {
	// Should never be called - Base case
	assert(false);
	return std::unexpected(PolynomialError::UnsupportedBasisConversion);
}

// ----------------------------------------------------------------------------------------
// Schwarz transform (only Laurent)
// ----------------------------------------------------------------------------------------
/**
 * @brief Analytic signal: p + i H[p] (Hilbert transform) for Laurent series.
 */
template <typename Scalar>
auto schwarz_transform(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent> {
	using Vec = typename Polynomial<Scalar, Basis::Laurent>::Vec;
	using complex_t = std::complex<real_t<Scalar>>;
	constexpr complex_t im{0.0, 1.0};

	auto hilbert = [](Polynomial<Scalar, Basis::Laurent> const& p) {
		auto h_coeffs =
				ranges::views::enumerate(p.coeffs_dense()) |
				ranges::views::transform([&p](auto pair) {
					auto signum = [](auto val) -> int {
						return static_cast<int>(val > auto{0}) -
				           static_cast<int>(val < auto{0});
					};

					auto& [index, coeff] = pair;
					int k = static_cast<int>(index) + p.offset();
					int s = signum(k);

					if (s == 0) {
						return Scalar{0};
					}

					return complex_t(0.0, 1.0) * static_cast<real_t<Scalar>>(s) * coeff;
				}) |
				ranges::to_vector;
		Vec h_vec = Eigen::Map<Vec>(h_coeffs.data(),
		                            static_cast<Eigen::Index>(h_coeffs.size()));
		return Polynomial<Scalar, Basis::Laurent>(std::move(h_vec), p.offset(),
		                                          p.params());
	};

	auto h_poly = hilbert(poly);
	Vec combined = poly.coeffs_dense() + (im * h_poly.coeffs_dense());
	return Polynomial<Scalar, Basis::Laurent>{std::move(combined), poly.offset(),
	                                          poly.params()}
	    .trimmed();
}

template <typename Scalar>
auto try_conjugate(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> std::expected<Polynomial<Scalar, Basis::Laurent>, PolynomialError> {
	using Vec = typename Polynomial<Scalar, Basis::Laurent>::Vec;
	if (poly.size() == 0) {
		return Polynomial<Scalar, Basis::Laurent>{};
	}
	auto const [first, last] = poly.allocated_range();
	auto const reflected_first = -static_cast<std::int64_t>(last);
	auto const reflected_last = -static_cast<std::int64_t>(first);
	if (reflected_first < std::numeric_limits<int>::min() ||
	    reflected_first > std::numeric_limits<int>::max() ||
	    reflected_last < std::numeric_limits<int>::min() ||
	    reflected_last > std::numeric_limits<int>::max()) {
		return std::unexpected(PolynomialError::ExponentRangeOverflow);
	}
	try {
		Vec coeffs = poly.coeffs_dense().conjugate().reverse();
		return Polynomial<Scalar, Basis::Laurent>::create(
				std::move(coeffs), static_cast<int>(reflected_first), poly.params());
	} catch (std::bad_alloc const&) {
		return std::unexpected(PolynomialError::AllocationFailure);
	}
}

template <typename Scalar>
auto conjugate(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent> {
	auto result = try_conjugate(poly);
	if (!result) {
		if (result.error() == PolynomialError::AllocationFailure) {
			throw std::bad_alloc{};
		}
		throw std::length_error(
				"reflected Laurent exponent range is not representable");
	}
	return std::move(*result);
}

template <typename Scalar>
auto try_sharp(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> std::expected<Polynomial<Scalar, Basis::Laurent>, PolynomialError> {
	using Poly = Polynomial<Scalar, Basis::Laurent>;
	using Vec = typename Poly::Vec;
	auto reflected = try_conjugate(poly);
	if (!reflected || poly.size() == 0) {
		return reflected;
	}

	auto const [first, last] = poly.allocated_range();
	auto const first_wide = static_cast<std::int64_t>(first);
	auto const last_wide = static_cast<std::int64_t>(last);
	// Preserve the legacy allocated-support definition of p sharp. In
	// particular, displaced ordinary supports and all singletons are shifted by
	// effective_order(p) + 1, not merely by their stored coefficient count.
	auto const shift =
			first == last || first >= 0 ? last_wide + 1 : last_wide - first_wide + 1;
	auto const result_first = -last_wide + shift;
	auto const result_last = -first_wide + shift;
	if (result_first < std::numeric_limits<int>::min() ||
	    result_first > std::numeric_limits<int>::max() ||
	    result_last < std::numeric_limits<int>::min() ||
	    result_last > std::numeric_limits<int>::max()) {
		return std::unexpected(PolynomialError::ExponentRangeOverflow);
	}

	try {
		Vec coeffs = std::as_const(*reflected).coeffs_dense();
		return Poly::create(std::move(coeffs), static_cast<int>(result_first),
		                    poly.params());
	} catch (std::bad_alloc const&) {
		return std::unexpected(PolynomialError::AllocationFailure);
	}
}

template <typename Scalar>
auto sharp(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent> {
	auto result = try_sharp(poly);
	if (!result) {
		if (result.error() == PolynomialError::AllocationFailure) {
			throw std::bad_alloc{};
		}
		throw std::length_error(
				"sharp Laurent exponent range is not representable");
	}
	return std::move(*result);
}

// ----------------------------------------------------------------------------------------
// Supremum norm
// ----------------------------------------------------------------------------------------

// Generic 3-term builder: \f$x \psi_k = \alpha_k \psi_{k+1} + \beta_k \psi_k +
// \gamma_k \psi_{k-1}\f$
template <typename Scalar,
          Basis B,
          typename AlphaF,
          typename BetaF,
          typename GammaF>
auto make_colleague_matrix_three_term(
		Polynomial<Scalar, B> const& poly,
		AlphaF alpha,
		BetaF beta,
		GammaF gamma,
		real_t<Scalar> tol = machine_threshold<Scalar>())
		-> Eigen::MatrixX<Scalar> {
	using Mat = Eigen::MatrixX<Scalar>;
	using Vec = Eigen::VectorX<Scalar>;

	// degree n = max index with |c_n|>tol
	int const degree = poly.max_order(tol).value_or(0);
	if (degree <= 0) {
		return Mat(0, 0);
	}
	int n = degree;  // degree
	int N = n;       // matrix size is n×n

	// coefficients c_0..c_n
	Vec c = poly.coeffs_dense();
	c.conservativeResize(n + 1);
	Scalar cn = c[n];
	if (std::abs(cn) <= tol) {
		return Mat(0, 0);
	}

	// Precompute diagonals:
	//   main diag:  \f$\beta_0..\beta_{N-1}\f$
	//   superdiag:  \f$\alpha_0..\alpha_{N-2}\f$
	//   subdiag:    \f$\gamma_1..\gamma_{N-1}\f$
	Vec main = Vec::Zero(N);
	Vec super = Vec::Zero(std::max(0, N - 1));
	Vec sub = Vec::Zero(std::max(0, N - 1));

	for (int k = 0; k < N; ++k)
		main[k] = beta(k);
	for (int k = 0; k < N - 1; ++k)
		super[k] = alpha(k);
	for (int k = 1; k < N; ++k)
		sub[k - 1] = gamma(k);

	// J = tridiagonal(main, super, sub)
	Mat C = Mat::Zero(N, N);
	C.diagonal() = main;
	if (N > 1) {
		C.diagonal(1) = super;
		C.diagonal(-1) = sub;
	}

	// Rank-1 correction on the last row:  C_{N-1,:} -= (\f$\alpha\f$_{n-1}/c_n)
	// [c_0..c_{n-1}]
	Scalar s = alpha(n - 1) / cn;
	C.row(N - 1).noalias() -= (s * c.head(n).transpose());

	return C;
}

// --------------------------- MONOMIAL (classic companion)
template <typename Scalar>
auto make_colleague_matrix(Polynomial<Scalar, Basis::Monomial> const& poly)
		-> Eigen::MatrixX<Scalar> {
	using Mat = Eigen::MatrixX<Scalar>;
	auto const tol = machine_threshold<Scalar>();
	int const degree = poly.max_order(tol).value_or(0);
	if (degree <= 0) {
		return Mat(0, 0);
	}

	Mat mat_c = Mat::Zero(degree, degree);
	mat_c.diagonal(-1).setOnes();
	mat_c.col(degree - 1) = -poly.coeffs_dense().head(degree) / poly.at(degree);

	return mat_c;
}

// --------------------------- CHEBYSHEV T_k ---------------------------
template <typename Scalar>
auto make_colleague_matrix(Polynomial<Scalar, Basis::Chebyshev> const& poly)
		-> Eigen::MatrixX<Scalar> {
	// x T0 = T1
	auto alpha = [](int k) -> Scalar {
		return (k == 0) ? Scalar(1) : Scalar(0.5);
	};
	auto beta = [](int) -> Scalar { return Scalar(0); };
	auto gamma = [](int k) -> Scalar {
		return (k > 0) ? Scalar(0.5) : Scalar(0);
	};

	return make_colleague_matrix_three_term(poly, alpha, beta, gamma);
}

// --------------------------- HERMITE (probabilists/physicists)
template <typename Scalar>
auto make_colleague_matrix(Polynomial<Scalar, Basis::Hermite> const& poly)
		-> Eigen::MatrixX<Scalar> {
	bool const phys =
			poly.params().hermite_convention() == HermiteConvention::Physicists;
	// x H_k = (1/2)H_{k+1} + 0*H_k + k H_{k-1}     (physicists)
	// x He_k = (1)  He_{k+1} + 0*He_k + k He_{k-1} (probabilists)
	auto alpha = [phys](int) -> Scalar { return phys ? Scalar(0.5) : Scalar(1); };
	auto beta = [](int) -> Scalar { return Scalar(0); };
	auto gamma = [](int k) -> Scalar { return Scalar(k); };
	return make_colleague_matrix_three_term(poly, alpha, beta, gamma);
}

// --------------------------- LAGUERRE  L_k^{(a)} ---------------------------
template <typename Scalar>
auto make_colleague_matrix(Polynomial<Scalar, Basis::Laguerre> const& poly)
		-> Eigen::MatrixX<Scalar> {
	using Real = real_t<Scalar>;
	Real const a = poly.params().laguerre_alpha();
	// From your evaluate(): (k+1)L_{k+1} = (2k+1+a - x)L_k - (k+a)L_{k-1}
	// ⇒ x L_k = (2k+1+a)L_k - (k+1)L_{k+1} - (k+a)L_{k-1}
	auto alpha = [](int k) -> Scalar { return Scalar(-(k + 1)); };
	auto beta = [a](int k) -> Scalar {
		return Scalar((Real(2) * Real(k)) + Real(1) + a);
	};
	auto gamma = [a](int k) -> Scalar { return Scalar(-(k + a)); };
	return make_colleague_matrix_three_term(poly, alpha, beta, gamma);
}

// --------------------------- JACOBI  P_k^{(a,b)} ---------------------------
template <typename Scalar>
auto make_colleague_matrix(Polynomial<Scalar, Basis::Jacobi> const& poly)
		-> Eigen::MatrixX<Scalar> {
	using Mat = Eigen::MatrixX<Scalar>;
	using Real = real_t<Scalar>;

	auto const tol = machine_threshold<Scalar>();
	int const degree = poly.max_order(tol).value_or(0);
	if (degree <= 0) {
		return Mat(0, 0);
	}

	Real const a = poly.params().jacobi_alpha();
	Real const b = poly.params().jacobi_beta();

	auto A = [a, b](int k) -> Real {
		if (k == 0) {
			return Real(2) / (a + b + Real(2));
		}
		return (Real(2) * (k + 1) * (k + a + b + 1)) /
		       ((Real(2) * k + a + b + 1) * (Real(2) * k + a + b + 2));
	};
	auto B = [a, b](int k) -> Real {
		if (k == 0) {
			return (b - a) / (a + b + Real(2));
		}
		return (b * b - a * a) /
		       ((Real(2) * k + a + b) * (Real(2) * k + a + b + 2));
	};
	auto C = [a, b](int k) -> Real {
		if (k == 0) {
			return Real(0);
		}
		return (Real(2) * (k + a) * (k + b)) /
		       ((Real(2) * k + a + b) * (Real(2) * k + a + b + 1));
	};

	return make_colleague_matrix_three_term(poly, A, B, C);
}

}  // namespace qsp_tools::polynomial
