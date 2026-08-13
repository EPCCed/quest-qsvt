#include <qsp_solver.hpp>

using ReflectionSolution = qsp_tools::solvers::ReflectionReport<double>;

template <typename Report>
concept HasLegacyA = requires { &Report::a; };

static_assert(HasLegacyA<ReflectionSolution>,
              "legacy public reflection field a must remain unavailable");
