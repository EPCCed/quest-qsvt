#include <qsp_solver.hpp>

namespace qsp_tools::solvers {

template <>
class NLFTSolver<double> final {
 public:
	[[nodiscard]] static auto forge(WxSymmetricPhases<double> phases,
	                                ReflectionReport<double> reflection)
			-> PhaseSynthesisReport<double> {
		return PhaseSynthesisReport<double>{std::move(phases),
		                                    std::move(reflection), 1.0, 0.0, 0.0};
	}
};

}  // namespace qsp_tools::solvers
