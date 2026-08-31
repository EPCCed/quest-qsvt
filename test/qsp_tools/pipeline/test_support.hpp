#pragma once

#include <qsp_solver.hpp>

#include <complex>

namespace qsp_pipeline_test {

using Real = double;
using Scalar = std::complex<Real>;
using Polynomial = qsp_tools::polynomial::Chebyshev<Scalar>;
using Options = qsp_tools::solvers::PipelineOptions<Real>;
using Result = qsp_tools::solvers::PipelineResult<Real>;

struct CertifiedConstant final {
	template <typename Value>
	[[nodiscard]] auto operator()(Value const&) const -> Value {
		return Value{0.25};
	}
};

}  // namespace qsp_pipeline_test
