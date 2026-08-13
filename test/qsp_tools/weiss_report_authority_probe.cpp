#include <weiss.hpp>

#include <complex>
#include <concepts>
#include <cstddef>
#include <utility>

namespace {

using scalar_type = std::complex<double>;
using report_type = qsp_tools::weiss::WeissCompletionReport<scalar_type>;

using forged_report_type =
		decltype(qsp_tools::weiss::details::WeissCompletionReportFactory::create(
				std::declval<qsp_tools::polynomial::Laurent<scalar_type>>(),
				std::declval<qsp_tools::polynomial::SupNormEnclosure<double>>(),
				double{},
				double{},
				qsp_tools::weiss::WeissTermination::CertifiedResidual,
				std::size_t{},
				std::size_t{},
				std::size_t{},
				std::size_t{},
				std::size_t{},
				std::size_t{}));

static_assert(std::same_as<forged_report_type, report_type>);

}  // namespace
