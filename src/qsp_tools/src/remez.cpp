//
// Created on 18/03/2025.
//
#include "remez.hpp"
#include "config/eigen.hpp"

#include <spdlog/spdlog.h>

namespace qsp_tools::remez {

// This file only needs to contain explicit instantiations of template classes and functions.

// Explicit instantiation of template classes for double precision
template class RemezApproximation<double>;
template struct RemezResult<double>;

// Explicit instantiations for utility functions
template std::complex<double> evaluate_polynomial(const std::vector<std::complex<double>>& coeffs, double x);
template std::vector<std::complex<double>> chebyshev_to_monomial(const std::vector<std::complex<double>>& cheb_coeffs);
template std::vector<std::complex<double>> monomial_to_chebyshev(const std::vector<std::complex<double>>& mono_coeffs);

// Explicit instantiation for arbitrary precision if available
#if defined(HAVE_MPPP)
template class RemezApproximation<mppp_real>;
template class RemezResult<mppp_real>;

template std::complex<mppp_real> evaluate_polynomial(const std::vector<std::complex<mppp_real>>& coeffs, mppp_real x);
template std::vector<std::complex<mppp_real>> chebyshev_to_monomial(const std::vector<std::complex<mppp_real>>& cheb_coeffs);
template std::vector<std::complex<mppp_real>> monomial_to_chebyshev(const std::vector<std::complex<mppp_real>>& mono_coeffs);
#endif

} // namespace qsp_tools::remez