#define QUEST_QSVT_QSP_DEFINING_DIRECT_CERTIFICATE 1
#include "qsp_direct_certificate.hpp"

namespace qsp_tools::solvers::direct_certificate {

template auto details::reconstruct_gamma<double>(
		std::span<std::complex<double> const>)
		-> std::expected<details::CoefficientState<double>, Failure>;

template auto details::reconstruct_phases<double>(std::span<double const>)
		-> std::expected<details::CoefficientState<double>, Failure>;

template auto details::compare_gamma<double>(
		details::CoefficientState<double> const&,
		LaurentPolynomial<double> const&,
		LaurentPolynomial<double> const&)
		-> std::expected<std::pair<double, double>, Failure>;

template auto details::compare_phases<double>(
		details::CoefficientState<double> const&,
		LaurentPolynomial<double> const&) -> std::expected<double, Failure>;

template auto certify_gamma<double>(std::span<std::complex<double> const>,
                                    LaurentPolynomial<double> const&,
                                    LaurentPolynomial<double> const&,
                                    Options) -> Result<double>;

template auto certify_phases<double>(std::span<double const>,
                                     LaurentPolynomial<double> const&,
                                     Options) -> Result<double>;

}  // namespace qsp_tools::solvers::direct_certificate
