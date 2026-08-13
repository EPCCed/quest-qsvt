#include <weiss.hpp>

#include <complex>

namespace {

using Scalar = std::complex<double>;

auto forged = qsp_tools::weiss::details::WeissCompletionReportFactory::
		template complete_with_policy<
				qsp_tools::weiss::details::task_execution_policy>(
				qsp_tools::polynomial::Laurent<Scalar>{{Scalar{0.25, 0.0}}, 0},
				1e-10,
				qsp_tools::weiss::WeissConfig{});

}  // namespace
