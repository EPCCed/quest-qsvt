#include "admission.hpp"
#include "control_admission_check.hpp"

namespace qsp_admission_consumer {
auto controls(qsp_tools::execution::ScheduledExecutor executor) -> bool {
	return control_detail::check(std::move(executor));
}
}  // namespace qsp_admission_consumer
