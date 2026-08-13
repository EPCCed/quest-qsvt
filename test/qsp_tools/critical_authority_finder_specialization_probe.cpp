#include <critical_points/finder.hpp>

namespace authority_probe {

struct Callback final {
	[[nodiscard]] auto operator()(
			qsp_tools::critical_point::interval_t<double> const&) const
			-> qsp_tools::critical_point::interval_t<double> {
		return qsp_tools::critical_point::interval_t<double>::point(0.0);
	}
};

using Derivatives =
		decltype(qsp_tools::critical_point::make_shared_interval_derivatives<1, 2>(
				Callback{},
				Callback{}));

}  // namespace authority_probe

namespace qsp_tools::critical_point {

template <>
class CriticalPointFinder<double, authority_probe::Derivatives> final {
 public:
	[[nodiscard]] static auto evidence()
			-> OneSidedClassificationEvidence<double> {
		auto const point = interval_t<double>::point(0.0);
		return OneSidedClassificationEvidence<double>{
				point,
				point,
				point,
				point,
				point,
				point,
				point,
				point,
				point,
				point,
				point,
				point,
				point,
				point,
				std::nullopt,
				std::nullopt,
				ClassificationProofKind::ExactStationaryMonotonicity,
				std::nullopt};
	}
};

}  // namespace qsp_tools::critical_point
