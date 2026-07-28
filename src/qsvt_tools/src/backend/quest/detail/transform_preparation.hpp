#pragma once

#include "transform_transaction.hpp"

#include <gqsvt.hpp>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

namespace qsvt_tools::backend::quest::detail {

struct PreparedTransformLayout final {
	std::shared_ptr<LogicalSubspaceLayout const> layout;
	std::size_t native_projector{};
	std::vector<int> query;
	std::vector<int> ancillas;
	std::vector<int> states;
};

/**
 * Transactional result of compiling every identity-distinct layout in one
 * postselection contract. Destruction rolls back every compiled projector.
 */
template <TransformNativeApi Api>
struct PreparedTransformLayouts final {
	std::vector<PreparedLogicalProjector<Api>> projectors;
	std::vector<PreparedTransformLayout> layouts;
	std::optional<std::size_t> input_layout;
	std::optional<std::size_t> bridge_layout;
	std::optional<std::size_t> output_layout;
	std::size_t projector_cache_hits{};
};

[[nodiscard]] constexpr auto increment_saturating(std::size_t value) noexcept
		-> std::size_t {
	return value == std::numeric_limits<std::size_t>::max() ? value : value + 1U;
}

/**
 * Compile input, bridge, and output layouts as one all-or-nothing transaction.
 * Production preparation and failure-injection tests share this worker.
 */
template <TransformNativeApi Api>
[[nodiscard]] auto prepare_transform_layouts(
		Api& api,
		PostselectionContract const& contract)
		-> std::expected<PreparedTransformLayouts<Api>, TransformExecutionError> {
	auto prepared = PreparedTransformLayouts<Api>{};
	prepared.projectors.reserve(3U);
	prepared.layouts.reserve(3U);

	auto ensure_layout =
			[&](std::shared_ptr<LogicalSubspaceLayout const> const& layout)
			-> std::expected<std::size_t, TransformExecutionError> {
		if (!layout || !layout->projector()) {
			return std::unexpected(transform_execution_error(
					TransformExecutionErrorCode::invalid_layout,
					"postselection layout has no projector descriptor"));
		}
		auto const found_layout =
				std::ranges::find(prepared.layouts, layout.get(),
		                      [](PreparedTransformLayout const& value) {
														return value.layout.get();
													});
		if (found_layout != prepared.layouts.end()) {
			prepared.projector_cache_hits =
					increment_saturating(prepared.projector_cache_hits);
			return static_cast<std::size_t>(found_layout - prepared.layouts.begin());
		}

		auto const& descriptor = layout->projector();
		auto const found_projector =
				std::ranges::find(prepared.projectors, descriptor.get(),
		                      [](PreparedLogicalProjector<Api> const& projector) {
														return projector.descriptor().get();
													});
		auto projector_index = std::size_t{};
		if (found_projector == prepared.projectors.end()) {
			auto projector = prepare_postselection_projector(api, descriptor);
			if (!projector) {
				return std::unexpected(projector.error());
			}
			projector_index = prepared.projectors.size();
			prepared.projectors.emplace_back(std::move(*projector));
		} else {
			projector_index = static_cast<std::size_t>(found_projector -
			                                           prepared.projectors.begin());
			prepared.projector_cache_hits =
					increment_saturating(prepared.projector_cache_hits);
		}

		auto value = PreparedTransformLayout{
				.layout = layout,
				.native_projector = projector_index,
				.query = {},
				.ancillas = {},
				.states = {},
		};
		value.query.reserve(layout->query().size());
		std::ranges::transform(
				layout->query(), std::back_inserter(value.query),
				[](circuit::Qubit qubit) { return static_cast<int>(qubit.value); });
		value.ancillas.reserve(layout->ancillas().size());
		value.states.reserve(layout->ancillas().size());
		std::ranges::transform(layout->ancillas().values(),
		                       std::back_inserter(value.ancillas),
		                       [](circuit::Control control) {
														 return static_cast<int>(control.qubit.value);
													 });
		std::ranges::transform(
				layout->ancillas().values(), std::back_inserter(value.states),
				[](circuit::Control control) { return control.on ? 1 : 0; });
		prepared.layouts.push_back(std::move(value));
		return prepared.layouts.size() - 1U;
	};

	if (contract.requested() != GQSVTPostselection::None) {
		auto input = ensure_layout(contract.input());
		if (!input) {
			return std::unexpected(input.error());
		}
		prepared.input_layout = *input;
	}
	if (contract.continuation()) {
		auto bridge = ensure_layout(contract.continuation()->layout());
		if (!bridge) {
			return std::unexpected(bridge.error());
		}
		prepared.bridge_layout = *bridge;
	}
	if (contract.output()) {
		auto output = ensure_layout(*contract.output());
		if (!output) {
			return std::unexpected(output.error());
		}
		prepared.output_layout = *output;
	}
	return prepared;
}

}  // namespace qsvt_tools::backend::quest::detail
