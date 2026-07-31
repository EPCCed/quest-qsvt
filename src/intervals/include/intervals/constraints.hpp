#pragma once

#include <intervals/core.hpp>
#include <intervals/detail/scalar.hpp>
#include <intervals/logic.hpp>
#include <intervals/set.hpp>
#include <intervals/set_ops.hpp>

#include <type_traits>

namespace quest_qsvt::intervals {

enum class constraint_status { unchanged, narrowed, unsatisfiable };

template <detail::interval_endpoint T>
struct constraint_result {
	interval<T> value{};
	constraint_status status{constraint_status::unsatisfiable};

	[[nodiscard]] constexpr auto satisfiable() const -> bool {
		return status != constraint_status::unsatisfiable;
	}
};

template <detail::interval_endpoint T>
struct constraint_results {
	constraint_result<T> left{};
	constraint_result<T> right{};
};

namespace detail {

enum class relation_kind {
	equal,
	not_equal,
	less,
	less_equal,
	greater,
	greater_equal
};

[[nodiscard]] constexpr auto bool_truth(bool possible_false, bool possible_true)
		-> set<bool> {
	auto bits = set<bool>::bits_type{0};
	if (possible_false) {
		bits |= finite_set_bit(false);
	}
	if (possible_true) {
		bits |= finite_set_bit(true);
	}
	return set<bool>::from_bits(bits);
}

template <interval_endpoint T>
[[nodiscard]] constexpr auto relation_truth(interval<T> const& left,
                                            interval<T> const& right,
                                            relation_kind kind) -> set<bool> {
	if (left.is_empty() || right.is_empty()) {
		return {};
	}

	switch (kind) {
		case relation_kind::equal:
			return bool_truth(!(left.singleton() && right.singleton() &&
			                    left.lower_unchecked() == right.lower_unchecked()),
			                  left.overlaps(right));
		case relation_kind::not_equal: {
			auto const equal = relation_truth(left, right, relation_kind::equal);
			return !equal;
		}
		case relation_kind::less:
			return bool_truth(left.upper_unchecked() >= right.lower_unchecked(),
			                  left.lower_unchecked() < right.upper_unchecked());
		case relation_kind::less_equal:
			return bool_truth(left.upper_unchecked() > right.lower_unchecked(),
			                  left.lower_unchecked() <= right.upper_unchecked());
		case relation_kind::greater:
			return relation_truth(right, left, relation_kind::less);
		case relation_kind::greater_equal:
			return relation_truth(right, left, relation_kind::less_equal);
	}

	return {};
}

template <interval_endpoint T>
[[nodiscard]] constexpr auto make_constraint_result(interval<T> original,
                                                    interval<T> narrowed)
		-> constraint_result<T> {
	if (narrowed.is_empty()) {
		return {interval<T>::empty(), constraint_status::unsatisfiable};
	}
	if (same_interval(original, narrowed)) {
		return {narrowed, constraint_status::unchanged};
	}
	return {narrowed, constraint_status::narrowed};
}

template <interval_endpoint T>
[[nodiscard]] constexpr auto unsatisfiable_constraint()
		-> constraint_result<T> {
	return {interval<T>::empty(), constraint_status::unsatisfiable};
}

template <interval_endpoint T>
[[nodiscard]] constexpr auto unchanged_constraint(interval<T> value)
		-> constraint_result<T> {
	return {value, constraint_status::unchanged};
}

template <interval_endpoint T>
[[nodiscard]] constexpr auto point_interval(T value) -> interval<T> {
	return interval<T>::point(value);
}

}  // namespace detail

template <detail::interval_endpoint T>
class interval_relation {
 public:
	using endpoint_type = T;

	constexpr interval_relation(interval<T> left,
	                            interval<T> right,
	                            detail::relation_kind relation)
			: left_{left}, right_{right}, relation_{relation} {}

	[[nodiscard]] constexpr auto left() const -> interval<T> { return left_; }

	[[nodiscard]] constexpr auto right() const -> interval<T> { return right_; }

	[[nodiscard]] constexpr auto relation() const -> detail::relation_kind {
		return relation_;
	}

	[[nodiscard]] constexpr auto truth() const -> set<bool> {
		return detail::relation_truth(left_, right_, relation_);
	}

	[[nodiscard]] constexpr operator set<bool>() const { return truth(); }

 private:
	interval<T> left_{};
	interval<T> right_{};
	detail::relation_kind relation_{detail::relation_kind::equal};
};

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto possibly(interval_relation<T> const& value)
		-> bool {
	return possibly(value.truth());
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto possibly_not(interval_relation<T> const& value)
		-> bool {
	return possibly_not(value.truth());
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto always(interval_relation<T> const& value) -> bool {
	return always(value.truth());
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto never(interval_relation<T> const& value) -> bool {
	return never(value.truth());
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto contingent(interval_relation<T> const& value)
		-> bool {
	return contingent(value.truth());
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto vacuous(interval_relation<T> const& value)
		-> bool {
	return vacuous(value.truth());
}

template <detail::interval_endpoint Endpoint, typename T>
[[nodiscard]] constexpr auto if_else(
		interval_relation<Endpoint> const& condition,
		set<T> when_true,
		set<T> when_false) -> set<T> {
	return if_else(condition.truth(), when_true, when_false);
}

template <detail::interval_endpoint Endpoint, typename T>
[[nodiscard]] constexpr auto if_else(
		interval_relation<Endpoint> const& condition,
		T when_true,
		set<T> when_false) -> set<T> {
	return if_else(condition.truth(), when_true, when_false);
}

template <detail::interval_endpoint Endpoint, typename T>
[[nodiscard]] constexpr auto if_else(
		interval_relation<Endpoint> const& condition,
		set<T> when_true,
		T when_false) -> set<T> {
	return if_else(condition.truth(), when_true, when_false);
}

template <detail::interval_endpoint Endpoint, typename T>
[[nodiscard]] constexpr auto
if_else(interval_relation<Endpoint> const& condition, T when_true, T when_false)
		-> set<T> {
	return if_else(condition.truth(), when_true, when_false);
}

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires detail::common_interval_endpoint<T, U>
[[nodiscard]] constexpr auto make_relation(interval<T> const& left,
                                           interval<U> const& right,
                                           detail::relation_kind kind) {
	using common_type = detail::common_endpoint_t<T, U>;
	return interval_relation<common_type>{
			detail::convert_interval<common_type>(left),
			detail::convert_interval<common_type>(right), kind};
}

template <detail::interval_endpoint T, typename U>
	requires(detail::production_scalar_operand<U> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto make_relation(interval<T> const& left,
                                 U const& right,
                                 detail::relation_kind kind) {
	using common_type = detail::common_endpoint_t<T, U>;
	return interval_relation<common_type>{
			detail::convert_interval<common_type>(left),
			detail::scalar_interval<common_type>(right), kind};
}

template <typename T, detail::interval_endpoint U>
	requires(detail::production_scalar_operand<T> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto make_relation(T const& left,
                                 interval<U> const& right,
                                 detail::relation_kind kind) {
	using common_type = detail::common_endpoint_t<T, U>;
	return interval_relation<common_type>{
			detail::scalar_interval<common_type>(left),
			detail::convert_interval<common_type>(right), kind};
}

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires detail::common_interval_endpoint<T, U>
[[nodiscard]] constexpr auto operator==(interval<T> const& left,
                                        interval<U> const& right) {
	return make_relation(left, right, detail::relation_kind::equal);
}

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires detail::common_interval_endpoint<T, U>
[[nodiscard]] constexpr auto operator!=(interval<T> const& left,
                                        interval<U> const& right) {
	return make_relation(left, right, detail::relation_kind::not_equal);
}

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires detail::common_interval_endpoint<T, U>
[[nodiscard]] constexpr auto operator<(interval<T> const& left,
                                       interval<U> const& right) {
	return make_relation(left, right, detail::relation_kind::less);
}

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires detail::common_interval_endpoint<T, U>
[[nodiscard]] constexpr auto operator<=(interval<T> const& left,
                                        interval<U> const& right) {
	return make_relation(left, right, detail::relation_kind::less_equal);
}

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires detail::common_interval_endpoint<T, U>
[[nodiscard]] constexpr auto operator>(interval<T> const& left,
                                       interval<U> const& right) {
	return make_relation(left, right, detail::relation_kind::greater);
}

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires detail::common_interval_endpoint<T, U>
[[nodiscard]] constexpr auto operator>=(interval<T> const& left,
                                        interval<U> const& right) {
	return make_relation(left, right, detail::relation_kind::greater_equal);
}

template <detail::interval_endpoint T, typename U>
	requires(detail::production_scalar_operand<U> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator==(interval<T> const& left, U const& right) {
	return make_relation(left, right, detail::relation_kind::equal);
}

template <typename T, detail::interval_endpoint U>
	requires(detail::production_scalar_operand<T> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator==(T const& left, interval<U> const& right) {
	return make_relation(left, right, detail::relation_kind::equal);
}

template <detail::interval_endpoint T, typename U>
	requires(detail::production_scalar_operand<U> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator!=(interval<T> const& left, U const& right) {
	return make_relation(left, right, detail::relation_kind::not_equal);
}

template <typename T, detail::interval_endpoint U>
	requires(detail::production_scalar_operand<T> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator!=(T const& left, interval<U> const& right) {
	return make_relation(left, right, detail::relation_kind::not_equal);
}

template <detail::interval_endpoint T, typename U>
	requires(detail::production_scalar_operand<U> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator<(interval<T> const& left, U const& right) {
	return make_relation(left, right, detail::relation_kind::less);
}

template <typename T, detail::interval_endpoint U>
	requires(detail::production_scalar_operand<T> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator<(T const& left, interval<U> const& right) {
	return make_relation(left, right, detail::relation_kind::less);
}

template <detail::interval_endpoint T, typename U>
	requires(detail::production_scalar_operand<U> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator<=(interval<T> const& left, U const& right) {
	return make_relation(left, right, detail::relation_kind::less_equal);
}

template <typename T, detail::interval_endpoint U>
	requires(detail::production_scalar_operand<T> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator<=(T const& left, interval<U> const& right) {
	return make_relation(left, right, detail::relation_kind::less_equal);
}

template <detail::interval_endpoint T, typename U>
	requires(detail::production_scalar_operand<U> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator>(interval<T> const& left, U const& right) {
	return make_relation(left, right, detail::relation_kind::greater);
}

template <typename T, detail::interval_endpoint U>
	requires(detail::production_scalar_operand<T> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator>(T const& left, interval<U> const& right) {
	return make_relation(left, right, detail::relation_kind::greater);
}

template <detail::interval_endpoint T, typename U>
	requires(detail::production_scalar_operand<U> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator>=(interval<T> const& left, U const& right) {
	return make_relation(left, right, detail::relation_kind::greater_equal);
}

template <typename T, detail::interval_endpoint U>
	requires(detail::production_scalar_operand<T> &&
           detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator>=(T const& left, interval<U> const& right) {
	return make_relation(left, right, detail::relation_kind::greater_equal);
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto constrain(interval_relation<T> const& relation)
		-> constraint_results<T> {
	auto const truth = relation.truth();
	if (vacuous(truth) || never(truth)) {
		auto const unsatisfiable = detail::unsatisfiable_constraint<T>();
		return {unsatisfiable, unsatisfiable};
	}
	if (always(truth)) {
		return {detail::unchanged_constraint(relation.left()),
		        detail::unchanged_constraint(relation.right())};
	}

	auto left = relation.left();
	auto right = relation.right();

	switch (relation.relation()) {
		case detail::relation_kind::equal: {
			auto const narrowed = intersection(left, right);
			if (narrowed.is_empty()) {
				auto const unsatisfiable = detail::unsatisfiable_constraint<T>();
				return {unsatisfiable, unsatisfiable};
			}
			return {detail::make_constraint_result(left, narrowed),
			        detail::make_constraint_result(right, narrowed)};
		}
		case detail::relation_kind::not_equal:
			return {detail::unchanged_constraint(left),
			        detail::unchanged_constraint(right)};
		case detail::relation_kind::less:
		case detail::relation_kind::less_equal: {
			auto const narrowed_left =
					interval<T>{left.lower_unchecked(),
			                left.upper_unchecked() < right.upper_unchecked()
			                    ? left.upper_unchecked()
			                    : right.upper_unchecked()};
			auto const narrowed_right =
					interval<T>{right.lower_unchecked() < left.lower_unchecked()
			                    ? left.lower_unchecked()
			                    : right.lower_unchecked(),
			                right.upper_unchecked()};
			return {detail::make_constraint_result(left, narrowed_left),
			        detail::make_constraint_result(right, narrowed_right)};
		}
		case detail::relation_kind::greater:
		case detail::relation_kind::greater_equal: {
			auto const reversed = constrain(interval_relation<T>{
					right, left,
					relation.relation() == detail::relation_kind::greater
							? detail::relation_kind::less
							: detail::relation_kind::less_equal});
			return {reversed.right, reversed.left};
		}
	}

	auto const unsatisfiable = detail::unsatisfiable_constraint<T>();
	return {unsatisfiable, unsatisfiable};
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto constrain_left(
		interval_relation<T> const& relation) -> constraint_result<T> {
	return constrain(relation).left;
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto constrain_right(
		interval_relation<T> const& relation) -> constraint_result<T> {
	return constrain(relation).right;
}

}  // namespace quest_qsvt::intervals
