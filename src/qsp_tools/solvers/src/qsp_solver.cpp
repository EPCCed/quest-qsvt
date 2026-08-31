#include "qsp_solver.hpp"

namespace qsp_tools::solvers::detail {

// The numerical pipeline is intentionally header-defined so request and
// executor types remain statically dispatched. Keep one compiled anchor to
// preserve the established qsp_solver library artifact and link language.
auto qsp_solver_link_anchor() noexcept -> void {}

}  // namespace qsp_tools::solvers::detail
