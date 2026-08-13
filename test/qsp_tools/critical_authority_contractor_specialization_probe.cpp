#include <critical_points/contractors.hpp>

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
class ExtendedNewtonContractor<double,
                               authority_probe::Callback,
                               authority_probe::Callback>
		final {
 public:
	[[nodiscard]] static auto evidence() -> RootEvidence {
		return RootEvidence{RootExistenceEvidence::ExactPointRoot,
		                    RootUniquenessEvidence::DerivativeExcludesZero};
	}
};

}  // namespace qsp_tools::critical_point
