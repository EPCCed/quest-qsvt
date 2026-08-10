#pragma once

#include "core.hpp"

namespace qsp_tools::polynomial::detail {

template <typename Scalar>
auto cheb_to_monomial(Polynomial<Scalar, Basis::Chebyshev> const& p)
		-> std::expected<Polynomial<Scalar, Basis::Monomial>, PolynomialError> {
	int const n = p.size();
	if (n == 0) {
		return Polynomial<Scalar, Basis::Monomial>{
				typename Polynomial<Scalar, Basis::Monomial>::Vec{}, 0, p.params()};
	}
	auto vec_coeff = chebyshev::chebyshev_to_monomial(p.coeffs());
	return Polynomial<Scalar, Basis::Monomial>{std::move(vec_coeff), 0,
	                                           p.params()};
}

template <typename Scalar>
auto monomial_to_cheb(Polynomial<Scalar, Basis::Monomial> const& p)
		-> std::expected<Polynomial<Scalar, Basis::Chebyshev>, PolynomialError> {
	int const n = p.size();
	if (n == 0) {
		return Polynomial<Scalar, Basis::Chebyshev>{
				typename Polynomial<Scalar, Basis::Chebyshev>::Vec{}, 0, p.params()};
	}
	auto vec_coeff = chebyshev::monomial_to_chebyshev(p.coeffs());
	return Polynomial<Scalar, Basis::Chebyshev>{std::move(vec_coeff), 0,
	                                            p.params()};
}

template <Basis To, typename Scalar>
auto monomial_to_orthogonal(Polynomial<Scalar, Basis::Monomial> const& p)
		-> std::expected<Polynomial<Scalar, To>, PolynomialError> {
	static_assert(To == Basis::Hermite || To == Basis::Laguerre ||
	              To == Basis::Jacobi);
	using real_type = real_t<Scalar>;
	int const n = p.size();
	if (n == 0) {
		return Polynomial<Scalar, To>{typename Polynomial<Scalar, To>::Vec{}, 0,
		                              p.params()};
	}

	// Build lower-triangular matrix L: mon = L * ortho
	std::vector<Eigen::VectorX<Scalar>> P(static_cast<size_t>(n),
	                                      Eigen::VectorX<Scalar>::Zero(n));

	auto shift_x = [&](Eigen::VectorX<Scalar> const& v) {
		Eigen::VectorX<Scalar> o = Eigen::VectorX<Scalar>::Zero(n);
		for (int i = 0; i + 1 < n; ++i) {
			o[i + 1] = v[i];
		}
		return o;
	};

	if constexpr (To == Basis::Hermite) {
		bool const phys =
				p.params().hermite_convention() == HermiteConvention::Physicists;
		P[0][0] = Scalar{1};
		if (n > 1) {
			P[1][1] = phys ? Scalar{2} : Scalar{1};
		}
		for (std::uint32_t k = 1; k + 1 < static_cast<size_t>(n); ++k) {
			if (phys) {
				P[k + 1] = Scalar(2) * shift_x(P[k]) - Scalar(2 * k) * P[k - 1];
			} else {
				P[k + 1] = shift_x(P[k]) - Scalar(k) * P[k - 1];
			}
		}
	} else if constexpr (To == Basis::Laguerre) {
		real_type const a = p.params().laguerre_alpha();
		P[0][0] = Scalar{1};
		if (n > 1) {
			P[1][0] = Scalar(1 + a);
			P[1][1] = Scalar(-1);
		}
		for (std::uint32_t k = 1; k + 1 < static_cast<size_t>(n); ++k) {
			P[k + 1] = ((Scalar((2 * k) + 1 + a) * P[k] - shift_x(P[k])) -
			            Scalar(k + a) * P[k - 1]) /
			           Scalar(k + 1);
		}
	} else {
		// Jacobi
		real_type const a = p.params().jacobi_alpha();
		real_type const b = p.params().jacobi_beta();
		P[0][0] = Scalar{1};
		if (n > 1) {
			P[1][0] = Scalar((a - b) / 2), P[1][1] = Scalar((a + b + 2) / 2);
		}
		for (int degree = 2; degree < n; ++degree) {
			auto const recurrence = jacobi_recurrence_coefficients(degree, a, b);
			P[static_cast<size_t>(degree)] =
					Scalar(recurrence.x) * shift_x(P[static_cast<size_t>(degree - 1)]) +
					Scalar(recurrence.constant) * P[static_cast<size_t>(degree - 1)] -
					Scalar(recurrence.previous) * P[static_cast<size_t>(degree - 2)];
		}
	}
	// Build M with columns = monomial coefficients of basis polynomials.
	Eigen::MatrixX<Scalar> M = Eigen::MatrixX<Scalar>::Zero(n, n);
	for (int j = 0; j < n; ++j) {
		M.col(j) = P[static_cast<size_t>(j)];
	}
	// Solve M * c = mon  (least squares for robustness)
	Eigen::BDCSVD<Eigen::MatrixX<Scalar>,
	              Eigen::ComputeThinU | Eigen::ComputeThinV>
			svd(M);
	Eigen::VectorX<Scalar> c = svd.solve(p.coeffs_dense());

	return Polynomial<Scalar, To>{std::move(c), 0, p.params()};
}

template <typename Scalar, Basis From>
auto orthogonal_to_monomial(Polynomial<Scalar, From> const& p)
		-> std::expected<Polynomial<Scalar, Basis::Monomial>, PolynomialError> {
	static_assert(From == Basis::Hermite || From == Basis::Laguerre ||
	              From == Basis::Jacobi);
	using real_type = real_t<Scalar>;
	// Mirror of above: expand basis polynomials into monomials then combine.
	int const n = p.size();
	if (n == 0) {
		return Polynomial<Scalar, Basis::Monomial>{
				typename Polynomial<Scalar, Basis::Monomial>::Vec{}, 0, p.params()};
	}

	std::vector<Eigen::VectorX<Scalar>> P(static_cast<size_t>(n),
	                                      Eigen::VectorX<Scalar>::Zero(n));
	auto shift_x = [&](Eigen::VectorX<Scalar> const& v) {
		Eigen::VectorX<Scalar> o = Eigen::VectorX<Scalar>::Zero(n);
		for (int i = 0; i + 1 < n; ++i) {
			o[i + 1] = v[i];
		}
		return o;
	};

	if constexpr (From == Basis::Hermite) {
		bool const phys =
				p.params().hermite_convention() == HermiteConvention::Physicists;
		P[0][0] = Scalar{1};
		if (n > 1) {
			P[1][1] = phys ? Scalar{2} : Scalar{1};
		}
		for (std::uint32_t k = 1; k + 1 < static_cast<std::uint32_t>(n); ++k) {
			if (phys) {
				P[k + 1] = Scalar(2) * shift_x(P[k]) - Scalar(2 * k) * P[k - 1];
			} else {
				P[k + 1] = shift_x(P[k]) - Scalar(k) * P[k - 1];
			}
		}
	} else if constexpr (From == Basis::Laguerre) {
		real_type const a = p.params().laguerre_alpha();
		P[0][0] = Scalar{1};
		if (n > 1) {
			P[1][0] = Scalar(1 + a);
			P[1][1] = Scalar(-1);
		}
		for (std::uint32_t k = 1; k + 1 < static_cast<std::uint32_t>(n); ++k) {
			P[k + 1] = ((Scalar((2 * k) + 1 + a) * P[k] - shift_x(P[k])) -
			            (Scalar(k) + a) * P[k - 1]) /
			           Scalar(k + 1);
		}
	} else {
		// Jacobi
		real_type const a = p.params().jacobi_alpha();
		real_type const b = p.params().jacobi_beta();
		P[0][0] = Scalar{1};
		if (n > 1) {
			P[1][0] = Scalar((a - b) / 2), P[1][1] = Scalar((a + b + 2) / 2);
		}
		for (int degree = 2; degree < n; ++degree) {
			auto const recurrence = jacobi_recurrence_coefficients(degree, a, b);
			P[static_cast<size_t>(degree)] =
					Scalar(recurrence.x) * shift_x(P[static_cast<size_t>(degree - 1)]) +
					Scalar(recurrence.constant) * P[static_cast<size_t>(degree - 1)] -
					Scalar(recurrence.previous) * P[static_cast<size_t>(degree - 2)];
		}
	}

	Eigen::VectorX<Scalar> mon = Eigen::VectorX<Scalar>::Zero(n);
	for (int k = 0; k < n; ++k) {
		mon += p.coeffs_dense()[k] * P[static_cast<size_t>(k)];
	}

	return Polynomial<Scalar, Basis::Monomial>{std::move(mon), 0, p.params()};
}

}  // namespace qsp_tools::polynomial::detail
