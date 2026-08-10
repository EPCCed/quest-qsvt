#pragma once

#include <intervals/arithmetic.hpp>
#include <intervals/detail/rounded_arithmetic.hpp>
#include <intervals/interval_union.hpp>

#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace quest_qsvt::intervals {

/** @brief Availability of defined real operand pairs in extended arithmetic. */
enum struct ExtendedDefinedness : std::uint8_t { Total, Partial, None };

/** @brief Orthogonal provenance for excluded extended-arithmetic operands. */
enum struct ExtendedDomainEvidence : std::uint8_t {
	None = 0,
	EmptyOperand = 1U << 0U,
	EmptyNumerator = 1U << 1U,
	EmptyDenominator = 1U << 2U,
	UndefinedDivisionByZero = 1U << 3U,
	IndeterminateZeroOverZero = 1U << 4U
};

[[nodiscard]] constexpr auto operator|(ExtendedDomainEvidence lhs,
                                       ExtendedDomainEvidence rhs)
		-> ExtendedDomainEvidence {
	return static_cast<ExtendedDomainEvidence>(static_cast<std::uint8_t>(lhs) |
	                                           static_cast<std::uint8_t>(rhs));
}

constexpr auto operator|=(ExtendedDomainEvidence& lhs,
                          ExtendedDomainEvidence rhs)
		-> ExtendedDomainEvidence& {
	lhs = lhs | rhs;
	return lhs;
}

/**
 * @brief Normalized defined values and independent domain provenance.
 */
template <detail::interval_endpoint T>
class extended_interval_result {
 public:
	extended_interval_result(interval_union<T> values,
	                         ExtendedDefinedness definedness,
	                         ExtendedDomainEvidence evidence)
			: values_{std::move(values)},
				definedness_{definedness},
				evidence_{evidence} {}

	[[nodiscard]] auto values() const noexcept -> interval_union<T> const& {
		return values_;
	}

	[[nodiscard]] auto definedness() const noexcept -> ExtendedDefinedness {
		return definedness_;
	}

	[[nodiscard]] auto evidence() const noexcept -> ExtendedDomainEvidence {
		return evidence_;
	}

	[[nodiscard]] auto has_evidence(
			ExtendedDomainEvidence evidence) const noexcept -> bool {
		return (static_cast<std::uint8_t>(evidence_) &
		        static_cast<std::uint8_t>(evidence)) != 0U;
	}

 private:
	interval_union<T> values_;
	ExtendedDefinedness definedness_;
	ExtendedDomainEvidence evidence_;
};

namespace detail {

template <interval_endpoint T>
[[nodiscard]] auto extended_product(interval<T> const& lhs,
                                    interval<T> const& rhs) -> interval<T> {
	if (lhs.is_empty() || rhs.is_empty()) {
		return interval<T>::empty();
	}

	require_upward_rounding();
	if ((lhs.singleton() && lhs.lower_unchecked() == T{}) ||
	    (rhs.singleton() && rhs.lower_unchecked() == T{})) {
		return interval<T>::point(T{});
	}

	auto const lhs_nonnegative = T{} <= lhs.lower_unchecked();
	auto const lhs_nonpositive = lhs.upper_unchecked() <= T{};
	auto const rhs_nonnegative = T{} <= rhs.lower_unchecked();
	auto const rhs_nonpositive = rhs.upper_unchecked() <= T{};

	if (lhs_nonnegative && rhs_nonnegative) {
		return {downward_product(lhs.lower_unchecked(), rhs.lower_unchecked()),
		        upward_product(lhs.upper_unchecked(), rhs.upper_unchecked())};
	}
	if (lhs_nonnegative && rhs_nonpositive) {
		return {downward_product(lhs.upper_unchecked(), rhs.lower_unchecked()),
		        upward_product(lhs.lower_unchecked(), rhs.upper_unchecked())};
	}
	if (lhs_nonpositive && rhs_nonnegative) {
		return {downward_product(lhs.lower_unchecked(), rhs.upper_unchecked()),
		        upward_product(lhs.upper_unchecked(), rhs.lower_unchecked())};
	}
	if (lhs_nonpositive && rhs_nonpositive) {
		return {downward_product(lhs.upper_unchecked(), rhs.upper_unchecked()),
		        upward_product(lhs.lower_unchecked(), rhs.lower_unchecked())};
	}
	if (rhs_nonnegative) {
		return {downward_product(lhs.lower_unchecked(), rhs.upper_unchecked()),
		        upward_product(lhs.upper_unchecked(), rhs.upper_unchecked())};
	}
	if (rhs_nonpositive) {
		return {downward_product(lhs.upper_unchecked(), rhs.lower_unchecked()),
		        upward_product(lhs.lower_unchecked(), rhs.lower_unchecked())};
	}
	return lhs * rhs;
}

}  // namespace detail

/**
 * @brief Extended reciprocal with every defined connected component retained.
 */
template <detail::interval_endpoint T>
[[nodiscard]] auto extended_reciprocal(interval<T> const& value)
		-> extended_interval_result<T> {
	if (value.is_empty()) {
		return {
				{}, ExtendedDefinedness::None, ExtendedDomainEvidence::EmptyOperand};
	}

	detail::require_upward_rounding();
	if (!zero_in(value)) {
		return {{reciprocal(value)},
		        ExtendedDefinedness::Total,
		        ExtendedDomainEvidence::None};
	}

	if (value.singleton()) {
		return {{},
		        ExtendedDefinedness::None,
		        ExtendedDomainEvidence::UndefinedDivisionByZero};
	}

	auto const infinity = std::numeric_limits<T>::infinity();
	auto components = std::vector<interval<T>>{};
	components.reserve(2);
	if (value.lower_unchecked() < T{}) {
		components.emplace_back(-infinity, T{1} / value.lower_unchecked());
	}
	if (T{} < value.upper_unchecked()) {
		components.emplace_back(
				detail::downward_quotient(T{1}, value.upper_unchecked()), infinity);
	}
	return {interval_union<T>{std::move(components)},
	        ExtendedDefinedness::Partial,
	        ExtendedDomainEvidence::UndefinedDivisionByZero};
}

/**
 * @brief Extended quotient with defined values and undefined pairs separated.
 */
template <detail::interval_endpoint T>
[[nodiscard]] auto extended_divide(interval<T> const& numerator,
                                   interval<T> const& denominator)
		-> extended_interval_result<T> {
	if (numerator.is_empty() || denominator.is_empty()) {
		auto evidence = ExtendedDomainEvidence::None;
		if (numerator.is_empty()) {
			evidence |= ExtendedDomainEvidence::EmptyNumerator;
		}
		if (denominator.is_empty()) {
			evidence |= ExtendedDomainEvidence::EmptyDenominator;
		}
		return {{}, ExtendedDefinedness::None, evidence};
	}

	detail::require_upward_rounding();
	auto evidence = ExtendedDomainEvidence::None;
	if (zero_in(denominator)) {
		if (numerator.lower_unchecked() < T{} ||
		    T{} < numerator.upper_unchecked()) {
			evidence |= ExtendedDomainEvidence::UndefinedDivisionByZero;
		}
		if (zero_in(numerator)) {
			evidence |= ExtendedDomainEvidence::IndeterminateZeroOverZero;
		}
	}

	if (denominator.singleton() && denominator.lower_unchecked() == T{}) {
		return {{}, ExtendedDefinedness::None, evidence};
	}

	auto const reciprocal_result = extended_reciprocal(denominator);
	auto components = std::vector<interval<T>>{};
	components.reserve(reciprocal_result.values().size());
	for (auto const& reciprocal_component : reciprocal_result.values()) {
		components.push_back(
				detail::extended_product(numerator, reciprocal_component));
	}

	auto const definedness = zero_in(denominator) ? ExtendedDefinedness::Partial
	                                              : ExtendedDefinedness::Total;
	return {interval_union<T>{std::move(components)}, definedness, evidence};
}

}  // namespace quest_qsvt::intervals
