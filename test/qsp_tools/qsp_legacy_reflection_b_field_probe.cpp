#include <qsp_solver.hpp>

using ReflectionSolution = qsp_tools::solvers::ReflectionReport<double>;

template <typename Report>
concept HasLegacyB = requires { &Report::b; };

static_assert(HasLegacyB<ReflectionSolution>,
              "legacy public reflection field b must remain unavailable");
