#pragma once

#include "native_cache.hpp"
#include "structured_scratch.hpp"

#include <cstdint>
#include <expected>
#include <variant>

namespace qsvt_tools::backend::quest::detail {

enum class ProgramPlanningStage : std::uint8_t {
	native_cache,
	structured_scratch,
};

struct ProgramPlanningObserver final {
	void* context{};
	void (*record)(void*, ProgramPlanningStage) noexcept {};
};

template <class... Issue>
using PlanningIssueVariant = std::variant<Issue...>;

using ProgramPlanningIssue = PlanningIssueVariant<InstructionIssue,
                                                  PayloadIssue,
                                                  NativeCacheIssue,
                                                  ScratchIssue>;

struct ValidatedProgramPlan final {
	ValidatedLoweredProgram validated;
	NativeCachePlan native_cache;
	ScratchPlan structured_scratch;
};

[[nodiscard]] auto plan_validated_program(LoweredProgram const&,
                                          NumericEnvironmentFingerprint const&)
		-> std::expected<ValidatedProgramPlan, ProgramPlanningIssue>;

namespace testing {

[[nodiscard]] auto plan_validated_program(LoweredProgram const&,
                                          NumericEnvironmentFingerprint const&,
                                          ProgramPlanningObserver)
		-> std::expected<ValidatedProgramPlan, ProgramPlanningIssue>;

}  // namespace testing
}  // namespace qsvt_tools::backend::quest::detail
