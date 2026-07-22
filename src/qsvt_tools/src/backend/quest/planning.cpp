#include "detail/planning.hpp"

#include <expected>
#include <utility>
#include <variant>

namespace qsvt_tools::backend::quest::detail {
namespace {

void observe(ProgramPlanningObserver observer,
             ProgramPlanningStage stage) noexcept {
	if (observer.record != nullptr) {
		observer.record(observer.context, stage);
	}
}

template <class Error>
[[nodiscard]] auto planning_issue(Error const& error) -> ProgramPlanningIssue {
	return std::visit(
			[](auto const& value) -> ProgramPlanningIssue { return value; }, error);
}

[[nodiscard]] auto plan_validated_program_impl(
		LoweredProgram const& program,
		NumericEnvironmentFingerprint const& fingerprint,
		ProgramPlanningObserver observer)
		-> std::expected<ValidatedProgramPlan, ProgramPlanningIssue> {
	auto validated = validate_lowered_program(program, fingerprint);
	if (!validated) {
		return std::unexpected(planning_issue(validated.error()));
	}
	observe(observer, ProgramPlanningStage::native_cache);
	auto native_cache = plan_native_cache(*validated);
	if (!native_cache) {
		return std::unexpected(planning_issue(native_cache.error()));
	}
	observe(observer, ProgramPlanningStage::structured_scratch);
	auto structured_scratch = plan_structured_scratch(*validated);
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
	return plan_validated_program_impl(program, fingerprint, {});
}

namespace testing {

auto plan_validated_program(LoweredProgram const& program,
                            NumericEnvironmentFingerprint const& fingerprint,
                            ProgramPlanningObserver observer)
		-> std::expected<ValidatedProgramPlan, ProgramPlanningIssue> {
	return plan_validated_program_impl(program, fingerprint, observer);
}

}  // namespace testing
}  // namespace qsvt_tools::backend::quest::detail
