#pragma once

#include <qsp_executor.hpp>

namespace qsp_reciprocal_consumer {
auto verify(qsp_tools::execution::SequencedExecutor executor) -> bool;
auto verify(qsp_tools::execution::ScheduledExecutor executor) -> bool;
}  // namespace qsp_reciprocal_consumer
