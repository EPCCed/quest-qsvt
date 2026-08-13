#include <critical_points/root_isolation.hpp>

namespace authority_probe {

struct Callback final {
	[[nodiscard]] auto operator()(
			qsp_tools::critical_point::interval_t<double> const& value) const
			-> qsp_tools::critical_point::ContractorEvaluation<double> {
		return value;
	}
};

}  // namespace authority_probe

namespace qsp_tools::critical_point {

template <>
auto isolate_roots<double,
                   authority_probe::Callback,
                   authority_probe::Callback>(
		interval_t<double> const&,
		authority_probe::Callback,
		authority_probe::Callback,
		RootIsolationConfig<double> const&)
		-> std::expected<RootIsolationReport<double>, CriticalPointError> {
	return RootIsolationReport<double>{{}, {}, {}, IsolationStatistics{}};
}

}  // namespace qsp_tools::critical_point
