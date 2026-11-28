#pragma once

#include "function_info.hpp"
#include "polynomial/core.hpp"

#include <intervals.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <new>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace qsp_tools::solvers::direct_certificate {

template <quest_qsvt::intervals::production_interval_endpoint Real>
using LaurentPolynomial =
		polynomial::Polynomial<std::complex<Real>, polynomial::Basis::Laurent>;

/** Failure categories for the independent direct SU(2) certificate. */
enum class Failure : std::uint8_t {
	InvalidInput,
	SupportRange,
	WorkLimit,
	WorkspaceLimit,
	ResourceOverflow,
	FloatingEnvironment,
	OutwardArithmetic,
	AllocationFailure,
};

/** Human-readable label for a direct-certificate failure. */
[[nodiscard]] constexpr auto failure_label(Failure failure) noexcept
		-> std::string_view {
	switch (failure) {
		case Failure::InvalidInput:
			return "invalid direct-certificate input";
		case Failure::SupportRange:
			return "direct-certificate support is not representable";
		case Failure::WorkLimit:
			return "direct-certificate logical-work limit";
		case Failure::WorkspaceLimit:
			return "direct-certificate workspace limit";
		case Failure::ResourceOverflow:
			return "direct-certificate resource accounting overflow";
		case Failure::FloatingEnvironment:
			return "direct-certificate floating-point environment failure";
		case Failure::OutwardArithmetic:
			return "direct-certificate outward arithmetic failure";
		case Failure::AllocationFailure:
			return "direct-certificate allocation failure";
	}
	return "unknown direct-certificate failure";
}

/**
 * Independent direct-certificate resource policy.
 *
 * Logical work counts factor layers, coefficient updates, and comparison
 * unions. Workspace counts only the four ping-pong coefficient arrays; owned
 * reflection/phase and target inputs are deliberately excluded.
 */
struct Options final {
	std::size_t max_work{std::size_t{1} << 33U};
	std::size_t max_workspace_bytes{std::size_t{1} << 30U};
};

namespace details {

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct ComplexRectangle final {
	using interval_type = quest_qsvt::intervals::interval<Real>;

	interval_type real{interval_type::point(Real{})};
	interval_type imaginary{interval_type::point(Real{})};
};

[[nodiscard]] constexpr auto checked_add(std::size_t left,
                                         std::size_t right) noexcept
		-> std::optional<std::size_t> {
	if (right > std::numeric_limits<std::size_t>::max() - left) {
		return std::nullopt;
	}
	return left + right;
}

[[nodiscard]] constexpr auto checked_multiply(std::size_t left,
                                              std::size_t right) noexcept
		-> std::optional<std::size_t> {
	if (left != 0U && right > std::numeric_limits<std::size_t>::max() / left) {
		return std::nullopt;
	}
	return left * right;
}

}  // namespace details

/** Immutable checked resource plan for one direct recurrence. */
class Plan final {
 public:
	template <quest_qsvt::intervals::production_interval_endpoint Real>
	[[nodiscard]] static constexpr auto gamma(std::size_t coefficient_count)
			-> std::expected<Plan, Failure> {
		return make<Real>(coefficient_count, true);
	}

	template <quest_qsvt::intervals::production_interval_endpoint Real>
	[[nodiscard]] static constexpr auto phases(std::size_t coefficient_count)
			-> std::expected<Plan, Failure> {
		return make<Real>(coefficient_count, false);
	}

	[[nodiscard]] constexpr auto factor_layers() const noexcept -> std::size_t {
		return factor_layers_;
	}
	[[nodiscard]] constexpr auto coefficient_updates() const noexcept
			-> std::size_t {
		return coefficient_updates_;
	}
	[[nodiscard]] constexpr auto comparison_unions() const noexcept
			-> std::size_t {
		return comparison_unions_;
	}
	[[nodiscard]] constexpr auto work() const noexcept -> std::size_t {
		return work_;
	}
	[[nodiscard]] constexpr auto workspace_bytes() const noexcept -> std::size_t {
		return workspace_bytes_;
	}
	[[nodiscard]] constexpr auto a_support() const noexcept
			-> std::pair<int, int> {
		return a_support_;
	}
	[[nodiscard]] constexpr auto b_support() const noexcept
			-> std::pair<int, int> {
		return b_support_;
	}
	[[nodiscard]] constexpr auto compares_pair() const noexcept -> bool {
		return compares_pair_;
	}

 private:
	template <quest_qsvt::intervals::production_interval_endpoint Real>
	[[nodiscard]] static constexpr auto make(std::size_t coefficient_count,
	                                         bool compares_pair)
			-> std::expected<Plan, Failure> {
		if (coefficient_count == 0U) {
			return std::unexpected(Failure::InvalidInput);
		}
		// Laurent storage exposes an int coefficient count as well as int
		// exponents, so INT_MAX is the largest jointly representable support.
		auto const maximum_count =
				static_cast<std::size_t>(std::numeric_limits<int>::max());
		if (coefficient_count > maximum_count) {
			return std::unexpected(Failure::SupportRange);
		}

		auto const successor = details::checked_add(coefficient_count, 1U);
		auto const updates =
				successor ? details::checked_multiply(coefficient_count, *successor)
				          : std::nullopt;
		auto const comparisons = details::checked_multiply(
				coefficient_count, compares_pair ? std::size_t{2} : std::size_t{1});
		if (!updates || !comparisons) {
			return std::unexpected(Failure::ResourceOverflow);
		}
		auto const layers_and_updates =
				details::checked_add(coefficient_count, *updates);
		auto const work =
				layers_and_updates
		        ? details::checked_add(*layers_and_updates, *comparisons)
		        : std::nullopt;
		if (!work) {
			return std::unexpected(Failure::ResourceOverflow);
		}

		auto const coefficient_slots =
				details::checked_multiply(coefficient_count, std::size_t{4});
		auto const workspace =
				coefficient_slots
		        ? details::checked_multiply(*coefficient_slots,
		                                    sizeof(details::ComplexRectangle<Real>))
		        : std::nullopt;
		if (!workspace) {
			return std::unexpected(Failure::ResourceOverflow);
		}

		auto const last = static_cast<int>(coefficient_count - 1U);
		return Plan{coefficient_count, *updates,   *comparisons, *work,
		            *workspace,        {-last, 0}, {0, last},    compares_pair};
	}

	constexpr Plan(std::size_t factor_layers,
	               std::size_t coefficient_updates,
	               std::size_t comparison_unions,
	               std::size_t work,
	               std::size_t workspace_bytes,
	               std::pair<int, int> a_support,
	               std::pair<int, int> b_support,
	               bool compares_pair) noexcept
			: factor_layers_{factor_layers},
				coefficient_updates_{coefficient_updates},
				comparison_unions_{comparison_unions},
				work_{work},
				workspace_bytes_{workspace_bytes},
				a_support_{a_support},
				b_support_{b_support},
				compares_pair_{compares_pair} {}

	std::size_t factor_layers_{};
	std::size_t coefficient_updates_{};
	std::size_t comparison_unions_{};
	std::size_t work_{};
	std::size_t workspace_bytes_{};
	std::pair<int, int> a_support_{};
	std::pair<int, int> b_support_{};
	bool compares_pair_{};
};

/** Outward coefficient-l1 evidence and the exact admitted plan. */
template <quest_qsvt::intervals::production_interval_endpoint Real>
class Report final {
 public:
	Report(Plan plan,
	       std::optional<Real> reconstruction_upper_bound,
	       Real response_upper_bound) noexcept
			: plan_{std::move(plan)},
				reconstruction_upper_bound_{reconstruction_upper_bound},
				response_upper_bound_{response_upper_bound} {}

	[[nodiscard]] auto plan() const noexcept -> Plan const& { return plan_; }
	[[nodiscard]] auto reconstruction_upper_bound() const noexcept
			-> std::optional<Real> {
		return reconstruction_upper_bound_;
	}
	[[nodiscard]] auto response_upper_bound() const noexcept -> Real {
		return response_upper_bound_;
	}

 private:
	Plan plan_;
	std::optional<Real> reconstruction_upper_bound_;
	Real response_upper_bound_{};
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
using Result = std::expected<Report<Real>, Failure>;

namespace details {

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct Factor final {
	using interval_type = quest_qsvt::intervals::interval<Real>;
	interval_type c;
	ComplexRectangle<Real> d;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct CoefficientState final {
	std::vector<ComplexRectangle<Real>> a;
	std::vector<ComplexRectangle<Real>> b;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finite(quest_qsvt::intervals::interval<Real> const& value)
		-> bool {
	return !value.is_empty() && std::isfinite(value.lower_unchecked()) &&
	       std::isfinite(value.upper_unchecked());
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finite(ComplexRectangle<Real> const& value) -> bool {
	return finite(value.real) && finite(value.imaginary);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto point(std::complex<Real> value) -> ComplexRectangle<Real> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	return {.real = Interval::point(value.real()),
	        .imaginary = Interval::point(value.imag())};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto add(ComplexRectangle<Real> const& left,
                       ComplexRectangle<Real> const& right)
		-> ComplexRectangle<Real> {
	return {.real = left.real + right.real,
	        .imaginary = left.imaginary + right.imaginary};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto subtract(ComplexRectangle<Real> const& left,
                            ComplexRectangle<Real> const& right)
		-> ComplexRectangle<Real> {
	return {.real = left.real - right.real,
	        .imaginary = left.imaginary - right.imaginary};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto multiply(ComplexRectangle<Real> const& left,
                            ComplexRectangle<Real> const& right)
		-> ComplexRectangle<Real> {
	return {.real = (left.real * right.real) - (left.imaginary * right.imaginary),
	        .imaginary =
	            (left.real * right.imaginary) + (left.imaginary * right.real)};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto multiply(quest_qsvt::intervals::interval<Real> const& scale,
                            ComplexRectangle<Real> const& value)
		-> ComplexRectangle<Real> {
	return {.real = scale * value.real, .imaginary = scale * value.imaginary};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto conjugate(ComplexRectangle<Real> const& value)
		-> ComplexRectangle<Real> {
	return {.real = value.real, .imaginary = -value.imaginary};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto gamma_factor(std::complex<Real> gamma)
		-> std::expected<Factor<Real>, Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (!std::isfinite(gamma.real()) || !std::isfinite(gamma.imag())) {
		return std::unexpected(Failure::InvalidInput);
	}

	auto const scale_value =
			std::max({Real{1}, std::abs(gamma.real()), std::abs(gamma.imag())});
	auto const scale = Interval::point(scale_value);
	auto const inverse_scale = Interval::point(Real{1}) / scale;
	auto const scaled_real = Interval::point(gamma.real()) / scale;
	auto const scaled_imaginary = Interval::point(gamma.imag()) / scale;
	auto const denominator = quest_qsvt::intervals::sqrt(
			quest_qsvt::intervals::square(inverse_scale) +
			quest_qsvt::intervals::square(scaled_real) +
			quest_qsvt::intervals::square(scaled_imaginary));
	auto const c = inverse_scale / denominator;
	auto const d =
			ComplexRectangle<Real>{.real = Interval::point(gamma.real()) * c,
			                       .imaginary = Interval::point(gamma.imag()) * c};
	if (!finite(c) || c.lower_unchecked() <= Real{} || !finite(d)) {
		return std::unexpected(Failure::OutwardArithmetic);
	}
	return Factor<Real>{.c = c, .d = d};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto half_pi_lower_bound() noexcept -> Real {
	if constexpr (std::numeric_limits<Real>::digits <= 24) {
		return static_cast<Real>(0x1.921fb4p+0F);
	} else if constexpr (std::numeric_limits<Real>::digits <= 53) {
		return static_cast<Real>(0x1.921fb54442d18p+0);
	} else {
		static_assert(std::numeric_limits<Real>::digits <= 64);
		return static_cast<Real>(0x1.921fb54442d18468p+0L);
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto widen_by(
		quest_qsvt::intervals::interval<Real> value,
		quest_qsvt::intervals::interval<Real> nonnegative_remainder)
		-> quest_qsvt::intervals::interval<Real> {
	auto const radius = nonnegative_remainder.upper_unchecked();
	return value + quest_qsvt::intervals::interval<Real>{-radius, radius};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto phase_factor(Real phase)
		-> std::expected<Factor<Real>, Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (!std::isfinite(phase) || std::abs(phase) > half_pi_lower_bound<Real>()) {
		return std::unexpected(Failure::InvalidInput);
	}

	// The input is the exact stored phase bit pattern. On the principal range,
	// both alternating recurrences have decreasing tails after their first
	// non-constant term. Use the shortest precision-specific depth whose next
	// term is already far below the endpoint epsilon. Continuing after that
	// point only adds directed-rounding width to every subsequent QSP layer;
	// the explicit next-term remainder below still proves the truncated tail.
	constexpr auto terms = [] {
		if constexpr (std::numeric_limits<Real>::digits <= 24) {
			return std::size_t{8};
		} else if constexpr (std::numeric_limits<Real>::digits <= 53) {
			return std::size_t{12};
		} else {
			static_assert(std::numeric_limits<Real>::digits <= 64);
			return std::size_t{13};
		}
	}();
	auto const magnitude = std::abs(phase);
	auto const x = Interval::point(magnitude);
	auto const x_squared = quest_qsvt::intervals::square(x);

	auto sine_term = x;
	auto sine_sum = x;
	for (auto index = std::size_t{1}; index <= terms; ++index) {
		auto const even = Real{2} * static_cast<Real>(index);
		auto const denominator = Interval::point(even * (even + Real{1}));
		sine_term = -(sine_term * x_squared / denominator);
		sine_sum += sine_term;
	}
	auto const sine_next_index = Real{2} * static_cast<Real>(terms + 1U);
	auto const sine_remainder = quest_qsvt::intervals::abs(
			sine_term * x_squared /
			Interval::point(sine_next_index * (sine_next_index + Real{1})));
	auto sine = widen_by(sine_sum, sine_remainder);
	if (phase < Real{}) {
		sine = -sine;
	}

	auto cosine_term = Interval::point(Real{1});
	auto cosine_sum = cosine_term;
	for (auto index = std::size_t{1}; index <= terms; ++index) {
		auto const odd = Real{2} * static_cast<Real>(index) - Real{1};
		auto const denominator = Interval::point(odd * (odd + Real{1}));
		cosine_term = -(cosine_term * x_squared / denominator);
		cosine_sum += cosine_term;
	}
	auto const cosine_next_odd = Real{2} * static_cast<Real>(terms) + Real{1};
	auto const cosine_remainder = quest_qsvt::intervals::abs(
			cosine_term * x_squared /
			Interval::point(cosine_next_odd * (cosine_next_odd + Real{1})));
	auto const cosine = widen_by(cosine_sum, cosine_remainder);
	auto const d = ComplexRectangle<Real>{.real = sine,
	                                      .imaginary = Interval::point(Real{})};
	if (!finite(cosine) || !finite(d)) {
		return std::unexpected(Failure::OutwardArithmetic);
	}
	return Factor<Real>{.c = cosine, .d = d};
}

template <quest_qsvt::intervals::production_interval_endpoint Real,
          typename FactorAt>
[[nodiscard]] auto reconstruct(std::size_t coefficient_count,
                               FactorAt&& factor_at)
		-> std::expected<CoefficientState<Real>, Failure> {
	using Rectangle = ComplexRectangle<Real>;
	try {
		auto a_current = std::vector<Rectangle>(coefficient_count);
		auto a_next = std::vector<Rectangle>(coefficient_count);
		auto b_current = std::vector<Rectangle>(coefficient_count);
		auto b_next = std::vector<Rectangle>(coefficient_count);
		a_current.front() = point(std::complex<Real>{Real{1}, Real{}});

		for (auto layer = std::size_t{}; layer < coefficient_count; ++layer) {
			auto factor = factor_at(layer);
			if (!factor) {
				return std::unexpected(factor.error());
			}
			if (layer == 0U) {
				a_next[0] = subtract(multiply(factor->c, a_current[0]),
				                     multiply(conjugate(factor->d), b_current[0]));
				b_next[0] = add(multiply(factor->d, a_current[0]),
				                multiply(factor->c, b_current[0]));
			} else {
				for (auto index = std::size_t{}; index <= layer; ++index) {
					auto const a_term = index == 0U
					                        ? Rectangle{}
					                        : multiply(factor->c, a_current[index - 1U]);
					auto const shifted_b =
							index == layer ? Rectangle{}
							               : multiply(conjugate(factor->d), b_current[index]);
					a_next[index] = subtract(a_term, shifted_b);

					auto const shifted_a =
							index == 0U ? Rectangle{}
							            : multiply(factor->d, a_current[index - 1U]);
					auto const b_term = index == layer
					                        ? Rectangle{}
					                        : multiply(factor->c, b_current[index]);
					b_next[index] = add(shifted_a, b_term);
				}
			}
			if (!std::ranges::all_of(
							std::span{a_next}.first(layer + 1U),
							[](auto const& value) { return finite(value); }) ||
			    !std::ranges::all_of(
							std::span{b_next}.first(layer + 1U),
							[](auto const& value) { return finite(value); })) {
				return std::unexpected(Failure::OutwardArithmetic);
			}
			a_current.swap(a_next);
			b_current.swap(b_next);
		}
		return CoefficientState<Real>{.a = std::move(a_current),
		                              .b = std::move(b_current)};
	} catch (std::bad_alloc const&) {
		return std::unexpected(Failure::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(Failure::AllocationFailure);
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto reconstruct_gamma(
		std::span<std::complex<Real> const> reflection_coefficients)
		-> std::expected<CoefficientState<Real>, Failure> {
	if (reflection_coefficients.empty() ||
	    !std::ranges::all_of(reflection_coefficients, [](auto const& value) {
				return std::isfinite(value.real()) && std::isfinite(value.imag());
			})) {
		return std::unexpected(Failure::InvalidInput);
	}
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(Failure::FloatingEnvironment);
	}
	return reconstruct<Real>(
			reflection_coefficients.size(), [&](std::size_t index) {
				return gamma_factor(reflection_coefficients[index]);
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto reconstruct_phases(std::span<Real const> phases)
		-> std::expected<CoefficientState<Real>, Failure> {
	if (phases.empty() || !std::ranges::all_of(phases, [](Real value) {
				return std::isfinite(value) &&
				       std::abs(value) <= half_pi_lower_bound<Real>();
			})) {
		return std::unexpected(Failure::InvalidInput);
	}
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(Failure::FloatingEnvironment);
	}
	return reconstruct<Real>(phases.size(), [&](std::size_t index) {
		return phase_factor(phases[index]);
	});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto coefficient_magnitude(
		ComplexRectangle<Real> const& reconstructed,
		std::complex<Real> expected)
		-> std::expected<quest_qsvt::intervals::interval<Real>, Failure> {
	auto const difference = subtract(reconstructed, point(expected));
	auto const magnitude = quest_qsvt::intervals::sqrt(
			quest_qsvt::intervals::square(difference.real) +
			quest_qsvt::intervals::square(difference.imaginary));
	if (!finite(magnitude) || magnitude.lower_unchecked() < Real{}) {
		return std::unexpected(Failure::OutwardArithmetic);
	}
	return magnitude;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto compare_gamma(CoefficientState<Real> const& reconstructed,
                                 LaurentPolynomial<Real> const& expected_a,
                                 LaurentPolynomial<Real> const& expected_b)
		-> std::expected<std::pair<Real, Real>, Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(Failure::FloatingEnvironment);
	}
	auto reconstruction_sum = Interval::point(Real{});
	auto response_sum = Interval::point(Real{});
	for (auto index = std::size_t{}; index < reconstructed.a.size(); ++index) {
		auto const magnitude = coefficient_magnitude(
				reconstructed.a[index],
				expected_a.coeffs_dense()[static_cast<Eigen::Index>(index)]);
		if (!magnitude) {
			return std::unexpected(magnitude.error());
		}
		reconstruction_sum += *magnitude;
	}
	for (auto index = std::size_t{}; index < reconstructed.b.size(); ++index) {
		auto const magnitude = coefficient_magnitude(
				reconstructed.b[index],
				expected_b.coeffs_dense()[static_cast<Eigen::Index>(index)]);
		if (!magnitude) {
			return std::unexpected(magnitude.error());
		}
		response_sum += *magnitude;
		reconstruction_sum += *magnitude;
	}
	if (!finite(reconstruction_sum) || !finite(response_sum)) {
		return std::unexpected(Failure::OutwardArithmetic);
	}
	return std::pair{reconstruction_sum.upper_unchecked(),
	                 response_sum.upper_unchecked()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto compare_phases(CoefficientState<Real> const& reconstructed,
                                  LaurentPolynomial<Real> const& expected_b)
		-> std::expected<Real, Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(Failure::FloatingEnvironment);
	}
	auto response_sum = Interval::point(Real{});
	for (auto index = std::size_t{}; index < reconstructed.b.size(); ++index) {
		auto const magnitude = coefficient_magnitude(
				reconstructed.b[index],
				expected_b.coeffs_dense()[static_cast<Eigen::Index>(index)]);
		if (!magnitude) {
			return std::unexpected(magnitude.error());
		}
		response_sum += *magnitude;
	}
	if (!finite(response_sum)) {
		return std::unexpected(Failure::OutwardArithmetic);
	}
	return response_sum.upper_unchecked();
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto target_support_matches(LaurentPolynomial<Real> const& target,
                                          std::size_t coefficient_count,
                                          std::pair<int, int> support) -> bool {
	return target.size() > 0 &&
	       static_cast<std::size_t>(target.size()) == coefficient_count &&
	       target.allocated_range() == support;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finite_target(LaurentPolynomial<Real> const& target)
		-> bool {
	return target.coeffs_dense().allFinite();
}

[[nodiscard]] constexpr auto admit(Plan const& plan,
                                   Options const& options) noexcept
		-> std::optional<Failure> {
	if (plan.work() > options.max_work) {
		return Failure::WorkLimit;
	}
	if (plan.workspace_bytes() > options.max_workspace_bytes) {
		return Failure::WorkspaceLimit;
	}
	return std::nullopt;
}

}  // namespace details

/**
 * Certify exact stored reflection bits against both scattering components.
 *
 * The report's reconstruction bound is the A-plus-B coefficient-l1 bound; its
 * response bound is the B-only coefficient-l1 bound.
 */
template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto certify_gamma(
		std::span<std::complex<Real> const> reflection_coefficients,
		LaurentPolynomial<Real> const& expected_a,
		LaurentPolynomial<Real> const& expected_b,
		Options options = {}) -> Result<Real> {
	try {
		auto plan = Plan::gamma<Real>(reflection_coefficients.size());
		if (!plan) {
			return std::unexpected(plan.error());
		}
		if (!details::target_support_matches(
						expected_a, reflection_coefficients.size(), plan->a_support()) ||
		    !details::target_support_matches(
						expected_b, reflection_coefficients.size(), plan->b_support())) {
			return std::unexpected(Failure::SupportRange);
		}
		if (!details::finite_target(expected_a) ||
		    !details::finite_target(expected_b) ||
		    !std::ranges::all_of(reflection_coefficients, [](auto const& value) {
					return std::isfinite(value.real()) && std::isfinite(value.imag());
				})) {
			return std::unexpected(Failure::InvalidInput);
		}
		if (auto failure = details::admit(*plan, options)) {
			return std::unexpected(*failure);
		}
		auto reconstructed =
				details::reconstruct_gamma<Real>(reflection_coefficients);
		if (!reconstructed) {
			return std::unexpected(reconstructed.error());
		}
		auto bounds =
				details::compare_gamma(*reconstructed, expected_a, expected_b);
		if (!bounds) {
			return std::unexpected(bounds.error());
		}
		return Report<Real>{std::move(*plan), bounds->first, bounds->second};
	} catch (std::bad_alloc const&) {
		return std::unexpected(Failure::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(Failure::AllocationFailure);
	}
}

/**
 * Certify exact stored principal-range phase bits against the B response.
 *
 * Sine and cosine are enclosed directly by interval Taylor recurrences with
 * explicit alternating-series remainders; a rounded tangent is never treated
 * as an exact reflection coefficient.
 */
template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto certify_phases(std::span<Real const> phases,
                                  LaurentPolynomial<Real> const& expected_b,
                                  Options options = {}) -> Result<Real> {
	try {
		auto plan = Plan::phases<Real>(phases.size());
		if (!plan) {
			return std::unexpected(plan.error());
		}
		if (!details::target_support_matches(expected_b, phases.size(),
		                                     plan->b_support())) {
			return std::unexpected(Failure::SupportRange);
		}
		if (!details::finite_target(expected_b) ||
		    !std::ranges::all_of(phases, [](Real value) {
					return std::isfinite(value) &&
					       std::abs(value) <= details::half_pi_lower_bound<Real>();
				})) {
			return std::unexpected(Failure::InvalidInput);
		}
		if (auto failure = details::admit(*plan, options)) {
			return std::unexpected(*failure);
		}
		auto reconstructed = details::reconstruct_phases<Real>(phases);
		if (!reconstructed) {
			return std::unexpected(reconstructed.error());
		}
		auto bound = details::compare_phases(*reconstructed, expected_b);
		if (!bound) {
			return std::unexpected(bound.error());
		}
		return Report<Real>{std::move(*plan), std::nullopt, *bound};
	} catch (std::bad_alloc const&) {
		return std::unexpected(Failure::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(Failure::AllocationFailure);
	}
}

/** @cond INTERNAL */
#ifndef QUEST_QSVT_QSP_DEFINING_DIRECT_CERTIFICATE
extern template auto details::reconstruct_gamma<double>(
		std::span<std::complex<double> const>)
		-> std::expected<details::CoefficientState<double>, Failure>;

extern template auto details::reconstruct_phases<double>(
		std::span<double const>)
		-> std::expected<details::CoefficientState<double>, Failure>;

extern template auto details::compare_gamma<double>(
		details::CoefficientState<double> const&,
		LaurentPolynomial<double> const&,
		LaurentPolynomial<double> const&)
		-> std::expected<std::pair<double, double>, Failure>;

extern template auto details::compare_phases<double>(
		details::CoefficientState<double> const&,
		LaurentPolynomial<double> const&) -> std::expected<double, Failure>;

extern template auto certify_gamma<double>(std::span<std::complex<double> const>,
                                           LaurentPolynomial<double> const&,
                                           LaurentPolynomial<double> const&,
                                           Options) -> Result<double>;

extern template auto certify_phases<double>(std::span<double const>,
                                            LaurentPolynomial<double> const&,
                                            Options) -> Result<double>;
#endif
/** @endcond */

}  // namespace qsp_tools::solvers::direct_certificate
