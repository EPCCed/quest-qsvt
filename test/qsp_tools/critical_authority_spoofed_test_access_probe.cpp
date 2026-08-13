#include <critical_points/root_isolation.hpp>

namespace qsp_tools::critical_point::testing {

struct RootCertificateTestAccess final {
	[[nodiscard]] static auto report() -> RootIsolationReport<double> {
		return RootIsolationReport<double>{{}, {}, {}, IsolationStatistics{}};
	}
};

}  // namespace qsp_tools::critical_point::testing
