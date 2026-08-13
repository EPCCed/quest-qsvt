#include <qsp_solver.hpp>

#include <type_traits>

using ReflectionSolution = qsp_tools::solvers::NLFTReflectionSolution<double>;

static_assert(std::is_member_object_pointer_v<decltype(&ReflectionSolution::b)>,
              "legacy public reflection field b must remain unavailable");
