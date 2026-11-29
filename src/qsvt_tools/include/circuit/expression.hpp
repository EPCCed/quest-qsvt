#pragma once

#include <circuit/detail/expression_traits.hpp>
#include <circuit/values.hpp>

#include <concepts>
#include <cstddef>
#include <memory>
#include <ranges>
#include <span>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace qsvt_tools::circuit {

template <gates::UnitaryGate G>
class GateExpr final {
	static_assert(std::same_as<G, std::remove_cvref_t<G>>);

 public:
	explicit constexpr GateExpr(G value) noexcept(
			std::is_nothrow_move_constructible_v<G>)
			: value_(std::move(value)) {}

	[[nodiscard]] constexpr auto value() const& noexcept -> G const& {
		return value_;
	}
	[[nodiscard]] auto value() && -> G const& = delete;
	[[nodiscard]] auto value() const&& -> G const& = delete;

 private:
	G value_;
};

template <Expression... E>
class StaticSequence final {
	static_assert((std::same_as<E, std::remove_cvref_t<E>> && ...));

 public:
	explicit constexpr StaticSequence(E... expressions) noexcept(
			(std::is_nothrow_move_constructible_v<E> && ...))
			: expressions_(std::move(expressions)...) {}

	[[nodiscard]] constexpr auto expressions() const& noexcept
			-> std::tuple<E...> const& {
		return expressions_;
	}
	[[nodiscard]] auto expressions() && -> std::tuple<E...> const& = delete;
	[[nodiscard]] auto expressions() const&& -> std::tuple<E...> const& = delete;

 private:
	std::tuple<E...> expressions_;
};

template <Expression Round>
class DynSeq final {
	static_assert(std::same_as<Round, std::remove_cvref_t<Round>>);

 public:
	explicit DynSeq(std::vector<Round> expressions) noexcept
			: expressions_(std::move(expressions)) {}

	[[nodiscard]] auto expressions() const& noexcept -> std::span<Round const> {
		return expressions_;
	}
	[[nodiscard]] auto expressions() && -> std::span<Round const> = delete;
	[[nodiscard]] auto expressions() const&& -> std::span<Round const> = delete;

 private:
	std::vector<Round> expressions_;
};

template <Adjointable E>
class AdjointExpr final {
	static_assert(std::same_as<E, std::remove_cvref_t<E>>);

 public:
	explicit constexpr AdjointExpr(E expression) noexcept(
			std::is_nothrow_move_constructible_v<E>)
			: expression_(std::move(expression)) {}

	[[nodiscard]] constexpr auto expression() const& noexcept -> E const& {
		return expression_;
	}
	[[nodiscard]] auto expression() && -> E const& = delete;
	[[nodiscard]] auto expression() const&& -> E const& = delete;

 private:
	E expression_;
};

template <Controllable E>
class ControlExpr final {
	static_assert(std::same_as<E, std::remove_cvref_t<E>>);

 public:
	ControlExpr(E expression, Controls controls) noexcept(
			std::is_nothrow_move_constructible_v<E>)
			: expression_(std::move(expression)), controls_(std::move(controls)) {}

	[[nodiscard]] auto expression() const& noexcept -> E const& {
		return expression_;
	}
	[[nodiscard]] auto expression() && -> E const& = delete;
	[[nodiscard]] auto expression() const&& -> E const& = delete;

	[[nodiscard]] auto controls() const& noexcept -> Controls const& {
		return controls_;
	}
	[[nodiscard]] auto controls() && -> Controls const& = delete;
	[[nodiscard]] auto controls() const&& -> Controls const& = delete;

 private:
	E expression_;
	Controls controls_;
};

template <Relocatable E>
class ShiftExpr final {
	static_assert(std::same_as<E, std::remove_cvref_t<E>>);

 public:
	constexpr ShiftExpr(E expression, QubitOffset offset) noexcept(
			std::is_nothrow_move_constructible_v<E>)
			: expression_(std::move(expression)), offset_(offset) {}

	[[nodiscard]] constexpr auto expression() const& noexcept -> E const& {
		return expression_;
	}
	[[nodiscard]] auto expression() && -> E const& = delete;
	[[nodiscard]] auto expression() const&& -> E const& = delete;

	[[nodiscard]] constexpr auto offset() const noexcept -> QubitOffset {
		return offset_;
	}

 private:
	E expression_;
	QubitOffset offset_;
};

/** @brief Shared immutable expression; copies and moves preserve both values
 * and their shared identity.
 */
template <Expression E>
class SharedExpr final {
	static_assert(std::same_as<E, std::remove_cvref_t<E>>);

 public:
	explicit SharedExpr(E expression)
			: expression_(std::make_shared<E const>(std::move(expression))) {}

	SharedExpr(SharedExpr const&) noexcept = default;
	SharedExpr(SharedExpr&& other) noexcept : expression_(other.expression_) {}
	auto operator=(SharedExpr const&) noexcept -> SharedExpr& = default;
	auto operator=(SharedExpr&& other) noexcept -> SharedExpr& {
		expression_ = other.expression_;
		return *this;
	}

	[[nodiscard]] auto expression() const& noexcept -> E const& {
		return *expression_;
	}
	[[nodiscard]] auto expression() && -> E const& = delete;
	[[nodiscard]] auto expression() const&& -> E const& = delete;

	[[nodiscard]] auto identity() const& noexcept -> E const* {
		return expression_.get();
	}
	[[nodiscard]] auto identity() && -> E const* = delete;
	[[nodiscard]] auto identity() const&& -> E const* = delete;

 private:
	std::shared_ptr<E const> expression_;
};

template <class Caps, Expression E>
class WeakenedExpr final {
	static_assert(std::same_as<E, std::remove_cvref_t<E>>);

 public:
	explicit constexpr WeakenedExpr(E expression) noexcept(
			std::is_nothrow_move_constructible_v<E>)
			: expression_(std::move(expression)) {}

	[[nodiscard]] constexpr auto expression() const& noexcept -> E const& {
		return expression_;
	}
	[[nodiscard]] auto expression() && -> E const& = delete;
	[[nodiscard]] auto expression() const&& -> E const& = delete;

 private:
	E expression_;
};

namespace detail {

template <class Round, std::ranges::input_range R>
[[nodiscard]] auto materialize_expressions(R&& range) -> std::vector<Round> {
	auto expressions = std::vector<Round>{};
	if constexpr (std::ranges::sized_range<R>) {
		expressions.reserve(static_cast<std::size_t>(std::ranges::size(range)));
	} else if constexpr (std::ranges::forward_range<R>) {
		expressions.reserve(static_cast<std::size_t>(std::ranges::distance(range)));
	}

	for (auto&& expression : range) {
		expressions.emplace_back(std::forward<decltype(expression)>(expression));
	}
	return expressions;
}

}  // namespace detail

template <gates::UnitaryGate G>
[[nodiscard]] constexpr auto gate(G&& value)
		-> GateExpr<std::remove_cvref_t<G>> {
	return GateExpr<std::remove_cvref_t<G>>{std::forward<G>(value)};
}

template <Expression... E>
[[nodiscard]] constexpr auto sequence(E&&... expressions)
		-> StaticSequence<std::remove_cvref_t<E>...> {
	return StaticSequence<std::remove_cvref_t<E>...>{
			std::forward<E>(expressions)...};
}

template <std::ranges::input_range R>
	requires Expression<std::remove_cvref_t<std::ranges::range_value_t<R>>>
[[nodiscard]] auto sequence(R&& expressions)
		-> DynSeq<std::remove_cvref_t<std::ranges::range_value_t<R>>> {
	using round_type = std::remove_cvref_t<std::ranges::range_value_t<R>>;
	if constexpr (std::same_as<R, std::vector<round_type>>) {
		return DynSeq<round_type>{std::forward<R>(expressions)};
	} else {
		return DynSeq<round_type>{detail::materialize_expressions<round_type>(
				std::forward<R>(expressions))};
	}
}

template <Adjointable E>
[[nodiscard]] constexpr auto adjoint(E&& expression)
		-> AdjointExpr<std::remove_cvref_t<E>> {
	return AdjointExpr<std::remove_cvref_t<E>>{std::forward<E>(expression)};
}

template <Controllable E>
[[nodiscard]] auto control(E&& expression, Controls controls)
		-> ControlExpr<std::remove_cvref_t<E>> {
	return ControlExpr<std::remove_cvref_t<E>>{std::forward<E>(expression),
	                                           std::move(controls)};
}

template <Relocatable E>
[[nodiscard]] constexpr auto shift(E&& expression, QubitOffset offset)
		-> ShiftExpr<std::remove_cvref_t<E>> {
	return ShiftExpr<std::remove_cvref_t<E>>{std::forward<E>(expression), offset};
}

template <Expression E>
[[nodiscard]] auto share(E&& expression) -> SharedExpr<std::remove_cvref_t<E>> {
	return SharedExpr<std::remove_cvref_t<E>>{std::forward<E>(expression)};
}

template <class Caps, Expression E>
	requires CapabilitySubset<Caps, capabilities_t<E>>
[[nodiscard]] constexpr auto weaken(E&& expression)
		-> WeakenedExpr<Caps, std::remove_cvref_t<E>> {
	return WeakenedExpr<Caps, std::remove_cvref_t<E>>{
			std::forward<E>(expression)};
}

}  // namespace qsvt_tools::circuit
