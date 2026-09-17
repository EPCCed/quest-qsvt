#pragma once

#include <algorithm>
#include <cmath>
#include <expected>
#include <limits>
#include <numbers>
#include <numeric>
#include <ranges>
#include <utility>
#include <vector>

#include "nlft_bench_models.hpp"

namespace test::nlft_bench {

/** A validated scattering pair retained for an inverse-only benchmark row. */
struct PreparedInverseFixture {
	laurent_poly target;
	laurent_poly factor;
};

struct MeasuredForwardInverseFixture {
	PreparedInverseFixture fixture;
	double maximum_component_error = 0.0;
};

inline auto validate_weiss_completion(
		qsp_tools::weiss::CompletionReport<scalar_type> const& completion,
		double tolerance,
		qsp_tools::weiss::Options const& options)
		-> std::expected<void, StageError> {
	if (completion.termination() !=
	        qsp_tools::weiss::Termination::ExactConstant &&
	    completion.termination() !=
	        qsp_tools::weiss::Termination::CertifiedResidual) {
		return std::unexpected(stage_error("setup", "invalid_termination"));
	}
	if (!(completion.admission().gap_lower_bound() > tolerance)) {
		return std::unexpected(stage_error("setup", "insufficient_gap"));
	}
	if (completion.residual().upper_bound() > tolerance) {
		return std::unexpected(stage_error("setup", "residual_above_tolerance"));
	}

	auto const& resources = completion.resources();
	if (resources.iterations() > options.max_iterations ||
	    resources.final_grid_size() > options.max_grid_size ||
	    resources.peak_grid_size() > options.max_grid_size ||
	    resources.final_workspace_bytes() > options.max_workspace_bytes ||
	    resources.peak_workspace_bytes() > options.max_workspace_bytes ||
	    resources.work() > options.max_work) {
		return std::unexpected(stage_error("setup", "resource_limit_exceeded"));
	}
	return {};
}

/**
 * Run the inverse once outside timing and require a finite, size-preserving
 * reflection sequence before a benchmark fixture is admitted.
 */
inline auto validate_inverse_preflight(laurent_poly const& factor,
                                       laurent_poly const& target)
		-> std::expected<void, StageError> {
	auto inverse = qsp_tools::nlft::inverse_transform(factor, target);
	if (!inverse) {
		return std::unexpected(stage_error(
				"setup", "inverse_transform:" + nlft_error_to_string(inverse.error())));
	}
	if (inverse->reflection_coefficients.size() !=
	    static_cast<std::size_t>(target.size())) {
		return std::unexpected(stage_error("setup", "inverse_size_mismatch"));
	}
	if (!std::ranges::all_of(
					inverse->reflection_coefficients, [](scalar_type const& value) {
						return std::isfinite(value.real()) && std::isfinite(value.imag());
					})) {
		return std::unexpected(
				stage_error("setup", "non_finite_inverse_coefficients"));
	}
	return {};
}

/**
 * Return the finite maximum componentwise recovery error, or reject malformed
 * recovery data before an unordered floating-point comparison can admit it.
 */
inline auto componentwise_recovery_error(
		std::vector<scalar_type> const& actual,
		std::vector<scalar_type> const& expected)
		-> std::expected<double, StageError> {
	if (actual.size() != expected.size()) {
		return std::unexpected(stage_error("setup", "inverse_size_mismatch"));
	}
	auto const finite = [](scalar_type const& value) {
		return std::isfinite(value.real()) && std::isfinite(value.imag());
	};
	if (!std::ranges::all_of(actual, finite) ||
	    !std::ranges::all_of(expected, finite)) {
		return std::unexpected(
				stage_error("setup", "non_finite_inverse_coefficients"));
	}
	auto const maximum_component_error = std::transform_reduce(
			actual.begin(), actual.end(), expected.begin(), 0.0,
			[](double current, double candidate) {
				return std::max(current, candidate);
			},
			[](scalar_type const& recovered, scalar_type const& source) {
				return std::abs(recovered - source);
			});
	if (!std::isfinite(maximum_component_error)) {
		return std::unexpected(stage_error("setup", "non_finite_inverse_error"));
	}
	return maximum_component_error;
}

inline auto prepare_weiss_inverse_fixture(
		laurent_poly target,
		double tolerance,
		qsp_tools::weiss::Options const& options = {})
		-> std::expected<PreparedInverseFixture, StageError> {
	auto completion = qsp_tools::weiss::complete(target, tolerance, options);
	if (!completion) {
		return std::unexpected(
				stage_error("setup", weiss_error_to_string(completion.error())));
	}
	if (auto validation =
	        validate_weiss_completion(*completion, tolerance, options);
	    !validation) {
		return std::unexpected(validation.error());
	}
	auto fixture = PreparedInverseFixture{.target = std::move(target),
	                                      .factor = completion->factor()};
	if (auto preflight =
	        validate_inverse_preflight(fixture.factor, fixture.target);
	    !preflight) {
		return std::unexpected(preflight.error());
	}
	return std::move(fixture);
}

/**
 * Size-aware componentwise inverse-round-trip allowance for the bounded
 * forward-prepared sequence. The logarithmic factor is a conservative
 * cross-backend benchmark-oracle allowance for the inverse recursion and its
 * polynomial products; it remains far below the 1e-3 l2 envelope.
 */
inline auto forward_fixture_component_tolerance(std::size_t coefficient_count)
		-> double {
	return 4096.0 * std::numeric_limits<double>::epsilon() *
	       (1.0 + std::log2(static_cast<double>(
										std::max(coefficient_count, std::size_t{1}))));
}

inline auto make_forward_fixture_coefficients(int degree)
		-> std::expected<std::vector<scalar_type>, StageError> {
	if (degree < 0) {
		return std::unexpected(stage_error("setup", "negative_degree"));
	}
	auto const count = static_cast<std::size_t>(degree) + 1U;
	auto coefficients = std::vector<scalar_type>(count);
	// This 1e-3 O(1/sqrt(N)) envelope keeps the full sequence l2-bounded and
	// avoids the high-order inverse-recursion conditioning loss observed for
	// the former 0.125 envelope, without a second allocation.
	auto const amplitude = 1.0e-3 / std::sqrt(static_cast<double>(count));
	std::ranges::transform(
			std::views::iota(std::size_t{0}, count), coefficients.begin(),
			[count, amplitude](std::size_t index) {
				auto const position =
						static_cast<double>(index + 1U) / static_cast<double>(count);
				auto const phase = 2.0 * std::numbers::pi_v<double> * position;
				return scalar_type{amplitude * std::sin(phase),
		                       amplitude * std::cos(3.0 * phase)};
			});
	if (!std::ranges::all_of(coefficients, [](scalar_type const& value) {
				return std::isfinite(value.real()) && std::isfinite(value.imag());
			})) {
		return std::unexpected(stage_error("setup", "non_finite_coefficients"));
	}
	return coefficients;
}

inline auto measure_forward_inverse_fixture(int degree)
		-> std::expected<MeasuredForwardInverseFixture, StageError> {
	auto coefficients = make_forward_fixture_coefficients(degree);
	if (!coefficients) {
		return std::unexpected(coefficients.error());
	}
	auto forward = qsp_tools::nlft::forward_transform(*coefficients);
	if (!forward) {
		return std::unexpected(stage_error(
				"setup", "forward_transform:" + nlft_error_to_string(forward.error())));
	}
	auto const expected_size = static_cast<Eigen::Index>(coefficients->size());
	if (forward->a.offset() != -degree || forward->b.offset() != 0 ||
	    forward->a.size() != expected_size ||
	    forward->b.size() != expected_size ||
	    !forward->a.coeffs_dense().allFinite() ||
	    !forward->b.coeffs_dense().allFinite()) {
		return std::unexpected(stage_error("setup", "invalid_forward_fixture"));
	}

	auto inverse = qsp_tools::nlft::inverse_transform(forward->a, forward->b);
	if (!inverse) {
		return std::unexpected(stage_error(
				"setup", "inverse_transform:" + nlft_error_to_string(inverse.error())));
	}
	auto maximum_component_error = componentwise_recovery_error(
			inverse->reflection_coefficients, *coefficients);
	if (!maximum_component_error) {
		return std::unexpected(maximum_component_error.error());
	}
	return MeasuredForwardInverseFixture{
			.fixture = {.target = std::move(forward->b),
	                .factor = std::move(forward->a)},
			.maximum_component_error = *maximum_component_error};
}

inline auto prepare_forward_inverse_fixture(int degree)
		-> std::expected<PreparedInverseFixture, StageError> {
	auto measured = measure_forward_inverse_fixture(degree);
	if (!measured) {
		return std::unexpected(measured.error());
	}
	auto const tolerance =
			forward_fixture_component_tolerance(measured->fixture.target.size());
	if (!(measured->maximum_component_error <= tolerance)) {
		return std::unexpected(
				stage_error("setup", "inverse_roundtrip_outside_tolerance"));
	}
	return std::move(measured->fixture);
}

}  // namespace test::nlft_bench
