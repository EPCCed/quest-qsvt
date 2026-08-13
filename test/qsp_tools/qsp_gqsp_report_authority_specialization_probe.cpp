#include <qsp_solver.hpp>

namespace qsp_tools::solvers {

template <>
class NLFTSolver<double> final {
 public:
	[[nodiscard]] static auto forge(GQSPControlSequence<double> controls,
	                                NLFTReflectionSolution<double> reflection)
			-> GQSPControlSynthesisReport<double> {
		return GQSPControlSynthesisReport<double>{std::move(controls),
		                                          std::move(reflection), 1.0, 0.0};
	}
};

}  // namespace qsp_tools::solvers
