#pragma once

#include <Eigen/Dense>

#include <complex>
#include <random>
#include <type_traits>

#include "polynomial.hpp"

namespace test::qsp {

template <typename T, typename RNG>
auto urand(RNG& rng, T lo, T hi) -> T {
	std::uniform_real_distribution<T> dist(lo, hi);
	return dist(rng);
}

template <typename Poly, typename RNG>
auto random_poly(int deg, double eta, RNG& rng) -> Poly {
	using Scalar = typename Poly::scalar_type;
	using Real = qsp_tools::real_t<Scalar>;

	auto rand_real = [&](Real lo, Real hi) { return urand(rng, lo, hi); };

	Eigen::VectorX<Scalar> coeffs(deg + 1);
	if constexpr (std::is_same_v<Scalar, std::complex<double>>) {
		for (int idx = 0; idx <= deg; ++idx) {
			coeffs[idx] = Scalar(rand_real(-1.0, 1.0), rand_real(-1.0, 1.0));
		}
	} else {
		for (int idx = 0; idx <= deg; ++idx) {
			coeffs[idx] = rand_real(-1.0, 1.0);
		}
	}

	Poly poly;
	if constexpr (Poly::basis_v == qsp_tools::polynomial::Basis::Hermite) {
		poly = Poly{std::move(coeffs), 0,
		            qsp_tools::polynomial::BasisParams<Real>::hermite(
										qsp_tools::polynomial::HermiteConvention::Physicists)};
	} else if constexpr (Poly::basis_v ==
	                     qsp_tools::polynomial::Basis::Laguerre) {
		poly = Poly{
				std::move(coeffs), 0,
				qsp_tools::polynomial::BasisParams<Real>::laguerre(Real(0.3)).value()};
	} else if constexpr (Poly::basis_v == qsp_tools::polynomial::Basis::Jacobi) {
		poly = Poly{
				std::move(coeffs), 0,
				qsp_tools::polynomial::BasisParams<Real>::jacobi(Real(0.2), Real(0.4))
						.value()};
	} else {
		poly = Poly{std::move(coeffs)};
	}

	auto const norm_result =
			qsp_tools::polynomial::sup_norm_on_disc(poly, {0.0, 0.0}, 1.0);
	if (!norm_result) {
		return {};
	}

	auto const norm = norm_result.value();
	if (norm.value > eta) {
		return Scalar{(1.0 - eta) / norm.value, 0.0} * poly;
	}
	return poly;
}

}  // namespace test::qsp
