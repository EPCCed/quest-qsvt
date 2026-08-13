#include <critical_points/contractors.hpp>

namespace authority_probe {

using Box = qsp_tools::critical_point::IntervalBox<double, 2>;
using Matrix = qsp_tools::critical_point::IntervalMatrix<double, 2>;

struct Function final {
	[[nodiscard]] auto operator()(Box const& value) const
			-> qsp_tools::critical_point::VectorContractorEvaluation<double, 2> {
		return value;
	}
};

struct Jacobian final {
	[[nodiscard]] auto operator()(Box const&) const
			-> qsp_tools::critical_point::JacobianContractorEvaluation<double, 2> {
		return Matrix{};
	}
};

}  // namespace authority_probe

namespace qsp_tools::critical_point {

template <>
class VectorHansenSenguptaContractor<double,
                                     2,
                                     authority_probe::Function,
                                     authority_probe::Jacobian>
		final {
 public:
	[[nodiscard]] static auto evidence() -> RootEvidence {
		return RootEvidence{RootExistenceEvidence::ExactPointRoot,
		                    RootUniquenessEvidence::StrictContractorInclusion};
	}
};

}  // namespace qsp_tools::critical_point
