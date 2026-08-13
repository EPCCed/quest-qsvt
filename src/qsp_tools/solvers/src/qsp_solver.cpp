//
// Created by Erich Essmann on 04/09/2025.
//

#include "qsp_solver.hpp"

namespace qsp_tools::solvers {
auto details::promote_error(nlft::NLFTError err) -> QSPError {
	switch (err) {
		case nlft::NLFTError::FftDomain:
			return QSPError::NumericalInstability;
			break;
		case nlft::NLFTError::MultiplyFailed:
			return QSPError::NumericalInstability;
			break;
		case nlft::NLFTError::InvalidInput:
			return QSPError::InvalidPolynomial;
			break;
		case nlft::NLFTError::SizeMismatch:
			return QSPError::InvalidPolynomial;
			break;
		case nlft::NLFTError::ResourceLimit:
			return QSPError::ResourceLimit;
			break;
		default:
			return QSPError::UnknownError;
			break;
	}
}

auto details::promote_error(polynomial::PolynomialError err) -> QSPError {
	switch (err) {
		case polynomial::PolynomialError::ExponentRangeOverflow:
		case polynomial::PolynomialError::ResourceOverflow:
		case polynomial::PolynomialError::AllocationFailure:
			return QSPError::ResourceLimit;
		default:
			return QSPError::InvalidPolynomialBasisConversion;
	}
}
}  // namespace qsp_tools::solvers
