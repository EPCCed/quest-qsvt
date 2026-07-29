#pragma once

#include "logical_projector.hpp"

#include <backend/quest_transforms.hpp>

#include <algorithm>
#include <cmath>
#include <expected>
#include <span>
#include <string>
#include <utility>

namespace qsvt_tools::backend::quest::detail {

[[nodiscard]] inline auto transform_execution_error(
		TransformExecutionErrorCode code,
		std::string detail) -> QuestTransformError {
	return {
			.context = {.code = code, .detail = std::move(detail)},
			.cause = {},
	};
}

[[nodiscard]] inline auto probabilities_agree(double current,
                                              double recorded,
                                              double tolerance) noexcept
		-> bool {
	auto const difference = std::abs(current - recorded);
	if (difference <= tolerance) {
		return true;
	}
	auto const scale = std::max(current, recorded);
	return scale > 0.0 && difference / scale <= tolerance;
}

template <TransformNativeApi Api>
[[nodiscard]] auto prepare_postselection_projector(
		Api& api,
		circuit::ProjectorHandle descriptor)
		-> std::expected<PreparedLogicalProjector<Api>, QuestTransformError> {
	auto prepared =
			PreparedLogicalProjector<Api>::prepare(api, std::move(descriptor));
	if (!prepared) {
		return std::unexpected(transform_execution_error(
				TransformExecutionErrorCode::resource_preparation_failed,
				"native logical projector compilation failed"));
	}
	return std::move(*prepared);
}

template <TransformNativeApi Api>
[[nodiscard]] auto apply_postselection_projector(
		Api& api,
		PreparedLogicalProjector<Api>& projector,
		Qureg qureg,
		std::span<int> ancillas,
		std::span<int> states,
		std::span<int> query,
		TransformExecutionErrorCode error_code,
		std::string stage) -> std::expected<void, QuestTransformError> {
	if (auto applied = projector.apply(api, qureg, ancillas, states, query);
	    !applied) {
		return std::unexpected(transform_execution_error(
				error_code, std::move(stage) + " projection failed"));
	}
	return {};
}

template <BranchNativeApi Api>
[[nodiscard]] auto apply_branch_postselection_projector(
		Api& api,
		PreparedLogicalProjector<Api>& projector,
		Qureg target,
		Qureg active_scratch,
		Qureg inactive_scratch,
		int outer_qubit,
		bool active_state,
		std::span<int> ancillas,
		std::span<int> states,
		std::span<int> query,
		TransformExecutionErrorCode error_code,
		std::string stage) -> std::expected<void, QuestTransformError> {
	auto applied = apply_branch_preserving_logical_projector(
			api, projector, target, active_scratch, inactive_scratch, outer_qubit,
			active_state, ancillas, states, query);
	if (!applied) {
		return std::unexpected(transform_execution_error(
				error_code, std::move(stage) + " branch " +
												std::string{to_string(applied.error().step)} +
												" failed"));
	}
	return {};
}

template <TransformNativeApi Api>
[[nodiscard]] auto read_postselection_probability(Api& api,
                                                  Qureg qureg,
                                                  std::string stage)
		-> std::expected<double, QuestTransformError> {
	auto probability = api.total_probability(qureg);
	if (!probability) {
		return std::unexpected(transform_execution_error(
				TransformExecutionErrorCode::probability_read_failed,
				std::move(stage) + " probability read failed"));
	}
	if (!std::isfinite(*probability) || *probability < 0.0) {
		return std::unexpected(transform_execution_error(
				TransformExecutionErrorCode::invalid_probability,
				std::move(stage) + " probability is not finite and nonnegative"));
	}
	return *probability;
}

template <TransformNativeApi Api>
[[nodiscard]] auto condition_postselected_state(
		Api& api,
		Qureg qureg,
		PostselectionResult const& result,
		double tolerance) -> std::expected<void, QuestTransformError> {
	if (!std::isfinite(tolerance) || tolerance < 0.0 ||
	    !std::isfinite(result.input_probability) ||
	    result.input_probability < 0.0 ||
	    !std::isfinite(result.output_probability) ||
	    result.output_probability < 0.0) {
		return std::unexpected(transform_execution_error(
				TransformExecutionErrorCode::invalid_probability,
				"conditioning probabilities and tolerance must be finite and "
				"nonnegative"));
	}
	if (result.output_probability <= tolerance) {
		return std::unexpected(transform_execution_error(
				TransformExecutionErrorCode::zero_success_probability,
				"postselection success probability is zero or below tolerance"));
	}
	auto current = read_postselection_probability(api, qureg, "conditioning");
	if (!current) {
		return std::unexpected(current.error());
	}
	if (!probabilities_agree(*current, result.output_probability, tolerance)) {
		return std::unexpected(transform_execution_error(
				TransformExecutionErrorCode::stale_postselection_result,
				"recorded output probability no longer matches the register"));
	}
	auto const factor = 1.0 / std::sqrt(result.output_probability);
	if (!std::isfinite(factor)) {
		return std::unexpected(transform_execution_error(
				TransformExecutionErrorCode::invalid_probability,
				"conditioning factor is not finite"));
	}
	if (auto scaled = api.scale_statevector(qureg, factor); !scaled) {
		return std::unexpected(transform_execution_error(
				TransformExecutionErrorCode::conditioning_failed,
				"native statevector scaling failed"));
	}
	return {};
}

}  // namespace qsvt_tools::backend::quest::detail
