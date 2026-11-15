#pragma once

#include <qsp_executor.hpp>

namespace qsp_admission_consumer {
[[nodiscard]] auto phases(qsp_tools::execution::SequencedExecutor executor)
		-> bool;
[[nodiscard]] auto phases(qsp_tools::execution::ScheduledExecutor executor)
		-> bool;
[[nodiscard]] auto controls(qsp_tools::execution::SequencedExecutor executor)
		-> bool;
[[nodiscard]] auto controls(qsp_tools::execution::ScheduledExecutor executor)
		-> bool;
}  // namespace qsp_admission_consumer
