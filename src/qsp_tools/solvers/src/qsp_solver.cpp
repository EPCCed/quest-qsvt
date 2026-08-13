//
// Created by Erich Essmann on 04/09/2025.
//

#include "qsp_solver.hpp"

namespace qsp_tools::solvers {
auto details::promote_error(nlft::Error err) -> SynthesisError {
	switch (err) {
		case nlft::Error::FftDomain:
			return SynthesisError::NumericalInstability;
			break;
		case nlft::Error::MultiplyFailed:
			return SynthesisError::NumericalInstability;
			break;
		case nlft::Error::InvalidInput:
			return SynthesisError::InvalidPolynomial;
			break;
		case nlft::Error::SizeMismatch:
			return SynthesisError::InvalidPolynomial;
			break;
		case nlft::Error::ResourceLimit:
			return SynthesisError::ResourceLimit;
			break;
		default:
			return SynthesisError::UnknownError;
			break;
	}
}

auto details::promote_error(polynomial::PolynomialError err) -> SynthesisError {
	switch (err) {
		case polynomial::PolynomialError::ExponentRangeOverflow:
		case polynomial::PolynomialError::ResourceOverflow:
		case polynomial::PolynomialError::AllocationFailure:
			return SynthesisError::ResourceLimit;
		default:
			return SynthesisError::InvalidPolynomialBasisConversion;
	}
}
}  // namespace qsp_tools::solvers
