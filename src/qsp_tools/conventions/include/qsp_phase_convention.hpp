#pragma once

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <numbers>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace qsp_tools::solvers {

/** Observable used to interpret a py-qsp Wx response. */
enum class QSPResponse : std::uint8_t {
	ImagU00,
	XBasisExpectation,
};

/** Validation errors at the classic phase-convention boundary. */
enum class QSPPhaseError : std::uint8_t {
	Empty,
	NonFinite,
	InvalidTolerance,
	NotSymmetric,
};

[[nodiscard]] constexpr auto qsp_phase_error_label(QSPPhaseError error)
		-> std::string_view {
	switch (error) {
		case QSPPhaseError::Empty:
			return "phase sequence is empty";
		case QSPPhaseError::NonFinite:
			return "phase sequence contains a non-finite value";
		case QSPPhaseError::InvalidTolerance:
			return "symmetry tolerance must be finite and non-negative";
		case QSPPhaseError::NotSymmetric:
			return "phase sequence is not symmetric modulo 2pi";
	}
	return "unknown phase error";
}

template <typename T>
/** Strong phase types accepted by convention-aware QSP APIs. */
concept QSPPhaseConvention = requires(T const& phases) {
	typename T::value_type;
	requires std::floating_point<typename T::value_type>;
	{ T::convention } -> std::convertible_to<std::string_view>;
	{ T::response } -> std::convertible_to<QSPResponse>;
	{ phases.values() } -> std::same_as<std::span<typename T::value_type const>>;
};

template <std::floating_point Real>
class WxSymmetricPhases;

template <std::floating_point Real>
class WxLaurentPhases;

template <std::floating_point Real>
class CanonicalWxImagU00Phases;

template <std::floating_point Real>
[[nodiscard]] auto canonical_wx_conjugate_response(
		CanonicalWxImagU00Phases<Real> const& phases)
		-> CanonicalWxImagU00Phases<Real>;

template <std::floating_point Real>
[[nodiscard]] auto make_pyqsp_wx_symmetric_phases(
		std::span<Real const> values,
		Real symmetry_tolerance = Real{64} * std::numeric_limits<Real>::epsilon())
		-> std::expected<WxSymmetricPhases<Real>, QSPPhaseError>;

template <std::floating_point Real>
[[nodiscard]] auto make_pyqsp_wx_laurent_phases(std::span<Real const> values)
		-> std::expected<WxLaurentPhases<Real>, QSPPhaseError>;

template <std::floating_point Real>
/** Full py-qsp symmetric Wx phases with imag(U00) response semantics. */
class WxSymmetricPhases {
 public:
	using value_type = Real;
	static constexpr std::string_view convention = "pyqsp-wx-symmetric";
	static constexpr QSPResponse response = QSPResponse::ImagU00;

	WxSymmetricPhases(WxSymmetricPhases const&) = default;
	/** Preserve both immutable values across a move. */
	WxSymmetricPhases(WxSymmetricPhases&& other) noexcept
			: values_(other.values_) {}
	auto operator=(WxSymmetricPhases const&) -> WxSymmetricPhases& = default;
	auto operator=(WxSymmetricPhases&& other) noexcept -> WxSymmetricPhases& {
		values_ = other.values_;
		return *this;
	}

	[[nodiscard]] auto values() const -> std::span<Real const> {
		return *values_;
	}

 private:
	explicit WxSymmetricPhases(std::vector<Real> values)
			: values_(std::make_shared<std::vector<Real> const>(std::move(values))) {}

	template <std::floating_point T>
	friend auto make_pyqsp_wx_symmetric_phases(std::span<T const>, T)
			-> std::expected<WxSymmetricPhases<T>, QSPPhaseError>;

	std::shared_ptr<std::vector<Real> const> values_;
};

template <std::floating_point Real>
/** Full py-qsp Laurent Wx phases with X-basis expectation semantics. */
class WxLaurentPhases {
 public:
	using value_type = Real;
	static constexpr std::string_view convention = "pyqsp-wx-laurent";
	static constexpr QSPResponse response = QSPResponse::XBasisExpectation;

	WxLaurentPhases(WxLaurentPhases const&) = default;
	/** Preserve both immutable values across a move. */
	WxLaurentPhases(WxLaurentPhases&& other) noexcept : values_(other.values_) {}
	auto operator=(WxLaurentPhases const&) -> WxLaurentPhases& = default;
	auto operator=(WxLaurentPhases&& other) noexcept -> WxLaurentPhases& {
		values_ = other.values_;
		return *this;
	}

	[[nodiscard]] auto values() const -> std::span<Real const> {
		return *values_;
	}

 private:
	explicit WxLaurentPhases(std::vector<Real> values)
			: values_(std::make_shared<std::vector<Real> const>(std::move(values))) {}

	template <std::floating_point T>
	friend auto make_pyqsp_wx_laurent_phases(std::span<T const>)
			-> std::expected<WxLaurentPhases<T>, QSPPhaseError>;

	std::shared_ptr<std::vector<Real> const> values_;
};

template <std::floating_point Real>
/** Internal canonical Wx phases; deliberately not JSON-constructible. */
class CanonicalWxImagU00Phases {
 public:
	using value_type = Real;
	static constexpr std::string_view convention = "canonical-wx-imag-u00";
	static constexpr QSPResponse response = QSPResponse::ImagU00;

	CanonicalWxImagU00Phases(CanonicalWxImagU00Phases const&) = default;
	/** Preserve both immutable values across a move. */
	CanonicalWxImagU00Phases(CanonicalWxImagU00Phases&& other) noexcept
			: values_(other.values_) {}
	auto operator=(CanonicalWxImagU00Phases const&)
			-> CanonicalWxImagU00Phases& = default;
	auto operator=(CanonicalWxImagU00Phases&& other) noexcept
			-> CanonicalWxImagU00Phases& {
		values_ = other.values_;
		return *this;
	}

	[[nodiscard]] auto values() const -> std::span<Real const> {
		return *values_;
	}

 private:
	explicit CanonicalWxImagU00Phases(std::vector<Real> values)
			: values_(std::make_shared<std::vector<Real> const>(std::move(values))) {}

	template <std::floating_point T>
	friend auto lower_to_canonical(WxSymmetricPhases<T> const&)
			-> CanonicalWxImagU00Phases<T>;
	template <std::floating_point T>
	friend auto lower_to_canonical(WxLaurentPhases<T> const&)
			-> CanonicalWxImagU00Phases<T>;
	template <std::floating_point T>
	friend auto canonical_wx_conjugate_response(
			CanonicalWxImagU00Phases<T> const&) -> CanonicalWxImagU00Phases<T>;

	std::shared_ptr<std::vector<Real> const> values_;
};

namespace detail {

template <std::floating_point Real>
[[nodiscard]] auto gauge_argument(Real phase) -> Real {
	if (std::abs(phase) <= Real{2} * std::numbers::pi_v<Real>) {
		return phase;
	}
	// Let the trigonometric functions reduce large arguments before adding a
	// small gauge correction; remainder against rounded 2pi loses the action.
	return std::atan2(std::sin(phase), std::cos(phase));
}

template <std::floating_point Real>
[[nodiscard]] auto validate_phase_values(std::span<Real const> values)
		-> std::expected<void, QSPPhaseError> {
	if (values.empty()) {
		return std::unexpected(QSPPhaseError::Empty);
	}
	if (!std::ranges::all_of(values,
	                         [](Real value) { return std::isfinite(value); })) {
		return std::unexpected(QSPPhaseError::NonFinite);
	}
	return {};
}

template <std::floating_point Real>
[[nodiscard]] auto phase_equivalent(Real lhs, Real rhs, Real tolerance)
		-> bool {
	auto const two_pi = Real{2} * std::numbers::pi_v<Real>;
	return std::abs(std::remainder(lhs - rhs, two_pi)) <= tolerance;
}

}  // namespace detail

template <std::floating_point Real>
[[nodiscard]] auto make_pyqsp_wx_symmetric_phases(std::span<Real const> values,
                                                  Real symmetry_tolerance)
		-> std::expected<WxSymmetricPhases<Real>, QSPPhaseError> {
	if (auto valid = detail::validate_phase_values(values); !valid) {
		return std::unexpected(valid.error());
	}
	if (!std::isfinite(symmetry_tolerance) || symmetry_tolerance < Real{0}) {
		return std::unexpected(QSPPhaseError::InvalidTolerance);
	}

	auto const indices = std::views::iota(std::size_t{0}, values.size() / 2U);
	if (!std::ranges::all_of(indices, [&](std::size_t index) {
				return detail::phase_equivalent(values[index],
		                                    values[values.size() - index - 1U],
		                                    symmetry_tolerance);
			})) {
		return std::unexpected(QSPPhaseError::NotSymmetric);
	}
	return WxSymmetricPhases<Real>{
			std::vector<Real>{values.begin(), values.end()}};
}

template <std::floating_point Real>
[[nodiscard]] auto make_pyqsp_wx_laurent_phases(std::span<Real const> values)
		-> std::expected<WxLaurentPhases<Real>, QSPPhaseError> {
	if (auto valid = detail::validate_phase_values(values); !valid) {
		return std::unexpected(valid.error());
	}
	return WxLaurentPhases<Real>{std::vector<Real>{values.begin(), values.end()}};
}

template <std::floating_point Real>
[[nodiscard]] auto lower_to_canonical(WxSymmetricPhases<Real> const& phases)
		-> CanonicalWxImagU00Phases<Real> {
	auto const values = phases.values();
	return CanonicalWxImagU00Phases<Real>{
			std::vector<Real>{values.begin(), values.end()}};
}

template <std::floating_point Real>
[[nodiscard]] auto lower_to_canonical(WxLaurentPhases<Real> const& phases)
		-> CanonicalWxImagU00Phases<Real> {
	auto const source = phases.values();
	std::vector<Real> values{source.begin(), source.end()};
	values.front() = detail::gauge_argument(values.front()) +
	                 std::numbers::pi_v<Real> / Real{2};
	return CanonicalWxImagU00Phases<Real>{std::move(values)};
}

template <std::floating_point Real>
[[nodiscard]] auto wx_to_projector_phases(
		CanonicalWxImagU00Phases<Real> const& phases) -> std::vector<Real> {
	auto const source = phases.values();
	std::vector<Real> shifted{source.begin(), source.end()};
	std::ranges::transform(shifted, shifted.begin(), detail::gauge_argument<Real>);
	shifted.front() -= std::numbers::pi_v<Real> / Real{4};
	if (shifted.size() == 1U) {
		shifted.front() -= std::numbers::pi_v<Real> / Real{4};
		return shifted;
	}
	auto const interior = std::span{shifted}.subspan(1U, shifted.size() - 2U);
	std::ranges::transform(interior, interior.begin(), [](Real phase) {
		return phase - std::numbers::pi_v<Real> / Real{2};
	});
	shifted.back() -= std::numbers::pi_v<Real> / Real{4};
	return shifted;
}

template <std::floating_point Real>
[[nodiscard]] auto canonical_wx_conjugate_response(
		CanonicalWxImagU00Phases<Real> const& phases)
		-> CanonicalWxImagU00Phases<Real> {
	auto const source = phases.values();
	std::vector<Real> values{source.begin(), source.end()};
	std::ranges::transform(values, values.begin(), detail::gauge_argument<Real>);
	if (values.size() == 1U) {
		values.front() = std::numbers::pi_v<Real> - values.front();
		return CanonicalWxImagU00Phases<Real>{std::move(values)};
	}
	values.front() = std::numbers::pi_v<Real> / Real{2} - values.front();
	auto const interior = std::span{values}.subspan(1U, values.size() - 2U);
	std::ranges::transform(interior, interior.begin(), [](Real phase) {
		return std::numbers::pi_v<Real> - phase;
	});
	values.back() = std::numbers::pi_v<Real> / Real{2} - values.back();
	return CanonicalWxImagU00Phases<Real>{std::move(values)};
}

}  // namespace qsp_tools::solvers
