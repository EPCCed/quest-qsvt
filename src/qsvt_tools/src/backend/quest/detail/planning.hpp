#pragma once

#include "native_cache.hpp"
#include "structured_scratch.hpp"

#include <expected>
#include <variant>

namespace qsvt_tools::backend::quest::detail {

struct ProgramPlannerFunctions final {
	void* context{};
	std::expected<NativeCachePlan, NativeCachePlanError> (
			*native_cache)(void*, ValidatedLoweredProgram const&){};
	std::expected<ScratchPlan, ScratchIssue> (
			*structured_scratch)(void*, ValidatedLoweredProgram const&){};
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
[[nodiscard]] auto plan_validated_program(LoweredProgram const&,
                                          NumericEnvironmentFingerprint const&,
                                          ProgramPlannerFunctions,
                                          ValidationObserverRef = {})
		-> std::expected<ValidatedProgramPlan, ProgramPlanningIssue>;
auto plan_validated_program(LoweredProgram&&,
                            NumericEnvironmentFingerprint const&) = delete;
auto plan_validated_program(LoweredProgram const&&,
                            NumericEnvironmentFingerprint const&) = delete;

namespace testing {

[[nodiscard]] auto plan_validated_program(LoweredProgram const&,
                                          NumericEnvironmentFingerprint const&,
                                          ProgramPlannerFunctions,
                                          ValidationObserverRef = {})
		-> std::expected<ValidatedProgramPlan, ProgramPlanningIssue>;
auto plan_validated_program(LoweredProgram&&,
                            NumericEnvironmentFingerprint const&,
                            ProgramPlannerFunctions) = delete;
auto plan_validated_program(LoweredProgram const&&,
                            NumericEnvironmentFingerprint const&,
                            ProgramPlannerFunctions) = delete;

}  // namespace testing
}  // namespace qsvt_tools::backend::quest::detail
