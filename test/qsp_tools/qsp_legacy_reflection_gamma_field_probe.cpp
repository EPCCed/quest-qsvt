#include <qsp_solver.hpp>

using ReflectionSolution = qsp_tools::solvers::ReflectionReport<double>;

template <typename Report>
concept HasLegacyGamma = requires { &Report::gamma; };

static_assert(HasLegacyGamma<ReflectionSolution>,
              "legacy public reflection field gamma must remain unavailable");
