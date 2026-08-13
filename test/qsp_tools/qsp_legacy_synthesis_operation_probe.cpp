#include <qsp_solver.hpp>

template <typename Solver, typename Polynomial>
concept HasLegacySynthesizeQsp =
		requires(Solver const& solver, Polynomial const& polynomial) {
			solver.synthesize_qsp(polynomial);
		};

using Polynomial = qsp_tools::polynomial::Chebyshev<std::complex<double>>;
using Solver = qsp_tools::solvers::NLFTSolver<std::complex<double>>;

static_assert(HasLegacySynthesizeQsp<Solver, Polynomial>,
              "synthesize_qsp must remain unavailable");
