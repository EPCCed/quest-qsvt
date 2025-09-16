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
		default:
			return QSPError::UnknownError;
			break;
	}
}
}  // namespace qsp_tools::solvers