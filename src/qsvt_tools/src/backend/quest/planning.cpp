#include "detail/planning.hpp"

#include <cassert>
#include <expected>
#include <utility>
#include <variant>

namespace qsvt_tools::backend::quest::detail {
namespace {

[[nodiscard]] auto plan_production_native_cache(
		void*,
		ValidatedLoweredProgram const& program) noexcept
		-> std::expected<NativeCachePlan, NativeCachePlanError> {
	return plan_native_cache(program);
}

[[nodiscard]] auto plan_production_structured_scratch(
		void*,
		ValidatedLoweredProgram const& program)
		-> std::expected<ScratchPlan, ScratchIssue> {
	return plan_structured_scratch(program);
}

inline constexpr auto production_planners = ProgramPlannerFunctions{
		.context = nullptr,
		.native_cache = &plan_production_native_cache,
		.structured_scratch = &plan_production_structured_scratch,
};

template <class Error>
[[nodiscard]] auto planning_issue(Error const& error) -> ProgramPlanningIssue {
	return std::visit(
			[](auto const& value) -> ProgramPlanningIssue { return value; }, error);
}

[[nodiscard]] auto plan_validated_program_impl(
		LoweredProgram const& program,
		NumericEnvironmentFingerprint const& fingerprint,
		ProgramPlannerFunctions planners,
		ValidationObserverRef observer = {})
		-> std::expected<ValidatedProgramPlan, ProgramPlanningIssue> {
	assert(planners.native_cache != nullptr);
	assert(planners.structured_scratch != nullptr);
	auto validated = validate_lowered_program(program, fingerprint, observer);
	if (!validated) {
		return std::unexpected(planning_issue(validated.error()));
	}
	auto native_cache = planners.native_cache(planners.context, *validated);
	if (!native_cache) {
		return std::unexpected(planning_issue(native_cache.error()));
	}
	auto structured_scratch =
			planners.structured_scratch(planners.context, *validated);
	if (!structured_scratch) {
		return std::unexpected(ProgramPlanningIssue{structured_scratch.error()});
	}
	return ValidatedProgramPlan{
			.validated = std::move(*validated),
			.native_cache = *native_cache,
			.structured_scratch = std::move(*structured_scratch),
	};
}

}  // namespace

auto plan_validated_program(LoweredProgram const& program,
                            NumericEnvironmentFingerprint const& fingerprint)
		-> std::expected<ValidatedProgramPlan, ProgramPlanningIssue> {
	return plan_validated_program_impl(program, fingerprint, production_planners);
}

auto plan_validated_program(LoweredProgram const& program,
                            NumericEnvironmentFingerprint const& fingerprint,
                            ProgramPlannerFunctions planners,
                            ValidationObserverRef observer)
		-> std::expected<ValidatedProgramPlan, ProgramPlanningIssue> {
	return plan_validated_program_impl(program, fingerprint, planners, observer);
}

namespace testing {

auto plan_validated_program(LoweredProgram const& program,
                            NumericEnvironmentFingerprint const& fingerprint,
                            ProgramPlannerFunctions planners,
                            ValidationObserverRef observer)
		-> std::expected<ValidatedProgramPlan, ProgramPlanningIssue> {
	return ::qsvt_tools::backend::quest::detail::plan_validated_program(
			program, fingerprint, planners, observer);
}

}  // namespace testing
}  // namespace qsvt_tools::backend::quest::detail
