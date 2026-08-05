#pragma once

#include <circuit/circuit.hpp>
#include <circuit/expression.hpp>
#include <gates/registry.hpp>

#include <boost/mp11/algorithm.hpp>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::circuit::detail {

using ErasedPayload = std::variant<UnitaryHandle,
                                   IsometryHandle,
                                   DiagonalHandle,
                                   PauliHandle,
                                   DenseProjectorHandle,
                                   ProjectorHandle>;

struct ErasedGate final {
	std::uint16_t ordinal{};
	std::string_view name{};
	std::vector<Qubit> targets;
	std::vector<double> scalars;
	std::vector<ErasedPayload> payloads;
	std::optional<BuildError> validation_error;
};

struct SharedExpressionToken final {
	void const* value{};
	auto operator==(SharedExpressionToken const&) const -> bool = default;
};

static_assert(boost::mp11::mp_size<gates::gate_registry>::value <=
              std::size_t{std::numeric_limits<std::uint16_t>::max()} + 1U);

template <gates::UnitaryGate G>
consteval auto gate_ordinal() -> std::uint16_t {
	constexpr auto index = boost::mp11::mp_find<gates::gate_registry, G>::value;
	static_assert(index < boost::mp11::mp_size<gates::gate_registry>::value);
	static_assert(index <= std::numeric_limits<std::uint16_t>::max());
	return static_cast<std::uint16_t>(index);
}

class FreezePlanner final {
 public:
	explicit FreezePlanner(RegisterShape shape);
	~FreezePlanner();
	FreezePlanner(FreezePlanner const&) = delete;
	auto operator=(FreezePlanner const&) -> FreezePlanner& = delete;
	FreezePlanner(FreezePlanner&&) noexcept;
	auto operator=(FreezePlanner&&) noexcept -> FreezePlanner&;

	[[nodiscard]] auto gate(ErasedGate gate, ExpressionPath path)
			-> std::expected<void, FreezeError>;
	void begin_sequence(std::size_t child_count);
	void end_sequence_child();
	[[nodiscard]] auto end_sequence(ExpressionPath path)
			-> std::expected<void, FreezeError>;
	[[nodiscard]] auto adjoint(ExpressionPath path)
			-> std::expected<void, FreezeError>;
	[[nodiscard]] auto begin_control(std::span<Control const> controls,
	                                 ExpressionPath path)
			-> std::expected<void, FreezeError>;
	[[nodiscard]] auto end_control(std::span<Control const> controls,
	                               ExpressionPath path)
			-> std::expected<void, FreezeError>;
	[[nodiscard]] auto begin_shift(QubitOffset offset, ExpressionPath path)
			-> std::expected<void, FreezeError>;
	[[nodiscard]] auto end_shift(QubitOffset offset, ExpressionPath path)
			-> std::expected<void, FreezeError>;
	[[nodiscard]] auto begin_shared(SharedExpressionToken identity,
	                                ExpressionPath path)
			-> std::expected<bool, FreezeError>;
	[[nodiscard]] auto end_shared(SharedExpressionToken identity,
	                              ExpressionPath path)
			-> std::expected<void, FreezeError>;
	[[nodiscard]] auto imported(std::shared_ptr<FrozenGraph const> graph,
	                            ExpressionPath path)
			-> std::expected<void, FreezeError>;
	[[nodiscard]] auto finish()
			-> std::expected<std::shared_ptr<FrozenGraph const>, FreezeError>;

 private:
	class Impl;
	std::unique_ptr<Impl> impl_;
};

inline auto child_path(ExpressionPath path, std::uint32_t child)
		-> ExpressionPath {
	path.elements.push_back(child);
	return path;
}

template <Expression E, class CircuitGraphAccessor>
[[nodiscard]] auto dispatch_freeze(E const& expression,
                                   FreezePlanner& planner,
                                   ExpressionPath path,
                                   CircuitGraphAccessor const& graph_accessor)
		-> std::expected<void, FreezeError> {
	using expression_type = std::remove_cvref_t<E>;
	using category = typename expression_traits<expression_type>::category;

	if constexpr (std::same_as<category, gate_category>) {
		using gate_type = std::remove_cvref_t<decltype(expression.value())>;
		using traits = gates::gate_traits<gate_type>;
		auto erased = ErasedGate{.ordinal = gate_ordinal<gate_type>(),
		                         .name = traits::name,
		                         .targets = {},
		                         .scalars = {},
		                         .payloads = {},
		                         .validation_error = std::nullopt};
		auto const targets = traits::targets(expression.value());
		erased.targets.assign(targets.begin(), targets.end());
		auto const scalars = traits::scalar_values(expression.value());
		erased.scalars.assign(scalars.begin(), scalars.end());
		traits::visit_payloads(expression.value(),
		                       [&erased](std::string_view, auto const& handle) {
														 erased.payloads.emplace_back(handle);
													 });
		if (auto const validation = traits::validate(expression.value());
		    !validation) {
			erased.validation_error = validation.error();
		}
		return planner.gate(std::move(erased), std::move(path));
	} else if constexpr (std::same_as<category, static_sequence_category>) {
		planner.begin_sequence(
				std::tuple_size_v<
						std::remove_cvref_t<decltype(expression.expressions())>>);
		auto result = std::expected<void, FreezeError>{};
		std::size_t index{};
		auto dispatch_child = [&](auto const& child) {
			if (!result) {
				return;
			}
			result = dispatch_freeze(
					child, planner, child_path(path, static_cast<std::uint32_t>(index++)),
					graph_accessor);
			if (result) {
				planner.end_sequence_child();
			}
		};
		std::apply([&](auto const&... child) { (dispatch_child(child), ...); },
		           expression.expressions());
		if (!result) {
			return result;
		}
		return planner.end_sequence(std::move(path));
	} else if constexpr (std::same_as<category, dynamic_sequence_category>) {
		planner.begin_sequence(expression.expressions().size());
		std::uint32_t index{};
		for (auto const& child : expression.expressions()) {
			if (auto result = dispatch_freeze(
							child, planner, child_path(path, index++), graph_accessor);
			    !result) {
				return result;
			}
			planner.end_sequence_child();
		}
		return planner.end_sequence(std::move(path));
	} else if constexpr (std::same_as<category, adjoint_category>) {
		if (auto result = dispatch_freeze(expression.expression(), planner,
		                                  child_path(path, 0U), graph_accessor);
		    !result) {
			return result;
		}
		return planner.adjoint(std::move(path));
	} else if constexpr (std::same_as<category, control_category>) {
		if (auto begin =
		        planner.begin_control(expression.controls().values(), path);
		    !begin) {
			return begin;
		}
		if (auto result = dispatch_freeze(expression.expression(), planner,
		                                  child_path(path, 0U), graph_accessor);
		    !result) {
			return result;
		}
		return planner.end_control(expression.controls().values(), std::move(path));
	} else if constexpr (std::same_as<category, shift_category>) {
		if (auto begin = planner.begin_shift(expression.offset(), path); !begin) {
			return begin;
		}
		if (auto result = dispatch_freeze(expression.expression(), planner,
		                                  child_path(path, 0U), graph_accessor);
		    !result) {
			return result;
		}
		return planner.end_shift(expression.offset(), std::move(path));
	} else if constexpr (std::same_as<category, shared_category>) {
		auto const identity = SharedExpressionToken{expression.identity()};
		auto descend = planner.begin_shared(identity, path);
		if (!descend) {
			return std::unexpected(descend.error());
		}
		if (*descend) {
			if (auto result = dispatch_freeze(expression.expression(), planner,
			                                  child_path(path, 0U), graph_accessor);
			    !result) {
				return result;
			}
			return planner.end_shared(identity, std::move(path));
		}
		return {};
	} else if constexpr (std::same_as<category, weakened_category>) {
		return dispatch_freeze(expression.expression(), planner, std::move(path),
		                       graph_accessor);
	} else {
		static_assert(std::same_as<category, frozen_expression_category>);
		return planner.imported(graph_accessor(expression), std::move(path));
	}
}

}  // namespace qsvt_tools::circuit::detail
