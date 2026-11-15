#include "admission.hpp"
#include "phase_admission_check.hpp"

namespace qsp_admission_consumer {
auto phases(qsp_tools::execution::ScheduledExecutor executor) -> bool {
	return phase_detail::check(std::move(executor));
}
}  // namespace qsp_admission_consumer
