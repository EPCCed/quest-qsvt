#include <qsp_solver.hpp>

namespace qsp_tools::solvers {

template <>
class NLFTSolver<double> final {
 public:
	using complex_type = std::complex<double>;
	using polynomial_type = polynomial::Laurent<complex_type>;

	[[nodiscard]] static auto forge(
			weiss::WeissCompletionReport<complex_type> completion,
			polynomial_type target,
			std::vector<complex_type> gamma) -> NLFTReflectionSolution<double> {
		return NLFTReflectionSolution<double>{std::move(completion),
		                                      std::move(target),
		                                      std::move(gamma),
		                                      0.0,
		                                      0.0,
		                                      0};
	}
};

}  // namespace qsp_tools::solvers
