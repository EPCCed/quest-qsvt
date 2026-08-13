#include "polynomial.hpp"

auto legacy_mutable_coefficients(
		qsp_tools::polynomial::Monomial<double>& polynomial) -> void {
	auto& coefficients = polynomial.coeffs_dense();
	(void)coefficients;
}
