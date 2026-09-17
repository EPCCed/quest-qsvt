#pragma once

#include "qsp_direct_certificate.hpp"

namespace qsp_tools::solvers::direct_certificate::test_access {

template <quest_qsvt::intervals::production_interval_endpoint Real>
using Rectangle = details::ComplexRectangle<Real>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
using Coefficients = details::CoefficientState<Real>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto reconstruct_gamma(
		std::span<std::complex<Real> const> reflection_coefficients)
		-> std::expected<Coefficients<Real>, Failure> {
	return details::reconstruct_gamma<Real>(reflection_coefficients);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto reconstruct_phases(std::span<Real const> phases)
		-> std::expected<Coefficients<Real>, Failure> {
	return details::reconstruct_phases<Real>(phases);
}

}  // namespace qsp_tools::solvers::direct_certificate::test_access
