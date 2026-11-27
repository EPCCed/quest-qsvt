#pragma once
#include <algorithm>
#include <boost/math/policies/policy.hpp>
#include <boost/math/special_functions/bessel.hpp>
#include <cfenv>
#include <chrono>
#include <cmath>
#include <expected>
#include <limits>
#include <new>
#include "native_contract.hpp"

namespace test::approximation_bench {
// Independent integer-order calls retain Boost's stable recurrence selection.
// Explicit binary64 arithmetic: no hidden promotion or precision retry.
using HamiltonianBesselPolicy = boost::math::policies::policy<
		boost::math::policies::promote_float<false>,
		boost::math::policies::promote_double<false>,
		boost::math::policies::max_series_iterations<100000>,
		boost::math::policies::evaluation_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::overflow_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::domain_error<boost::math::policies::throw_on_error>,
		boost::math::policies::underflow_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::denorm_error<boost::math::policies::throw_on_error>>;

class HamiltonianRounding final {
 public:
	HamiltonianRounding()
			: original_{std::fegetround()},
				active_{original_ != -1 && std::fesetround(FE_TONEAREST) == 0} {}
	~HamiltonianRounding() noexcept {
		if (active_)
			static_cast<void>(std::fesetround(original_));
	}
	HamiltonianRounding(HamiltonianRounding const&) = delete;
	auto operator=(HamiltonianRounding const&) -> HamiltonianRounding& = delete;
	[[nodiscard]] auto admitted() const noexcept -> bool { return active_; }
	[[nodiscard]] auto restore() noexcept -> bool {
		if (active_ && std::fesetround(original_) != 0)
			return false;
		active_ = false;
		return true;
	}

 private:
	int original_{};
	bool active_{};
};

// Numerical evaluations of exact-arithmetic tail theorems, never certificates
// for rounded coefficients. d is FIRST OMITTED order; retained degree is d-1.
[[nodiscard]] inline auto hamiltonian_log_tail(double u,
                                               std::size_t d,
                                               bool kapteyn)
		-> std::expected<double, Failure> {
	auto const order = static_cast<double>(d);
	if (!(u > 0) || !std::isfinite(u) || d == 0 ||
	    (kapteyn ? order <= u : order < u))
		return std::unexpected{
				Failure{"approximation", "invalid_tail_domain", 0, {}}};
	double logarithm{};
	if (!kapteyn) {
		// Conservative factorial majorant 4 (u/2)^d / d!, d>=max(1,u).
		logarithm = std::log(4.0) + order * (std::log(u) - std::log(2.0)) -
		            std::lgamma(order + 1);
	} else {
		auto const ratio = u / order;
		auto const v = std::sqrt((order - u) / order) * std::sqrt(1 + ratio);
		double difference{};
		if (v < 0.25) {
			// atanh(v)-v = v^3/3+v^5/5+..., with positive terms.
			// At v<1/4, 32 terms leave an exact remainder below 2^-139.
			// This avoids subtracting near-equal theta and tanh(theta).
			auto power = v * v * v;
			for (unsigned k = 1; k <= 32; ++k) {
				difference += power / static_cast<double>(2 * k + 1);
				power *= v * v;
			}
		} else {
			// acosh(d/u)=log(d)-log(u)+log1p(v), without overflowing d/u.
			difference = std::log(order) - std::log(u) + std::log1p(v) - v;
		}
		auto const denominator_log = std::log(2 * v) - std::log1p(v + ratio);
		logarithm = std::log(2.0) - order * difference - denominator_log;
	}
	if (!std::isfinite(logarithm))
		return std::unexpected{
				Failure{"approximation", "unresolved_tail_precision", 0, {}}};
	return logarithm;
}

[[nodiscard]] inline auto hamiltonian_construction(Request const& input)
		-> Construction {
	auto result = Construction{};
	result.target_evaluations = 0;
	auto const begin = std::chrono::steady_clock::now();
	auto rounding = HamiltonianRounding{};
	auto finish = [&]() -> Construction {
		if (!rounding.restore()) {
			result.coefficients.clear();
			result.failure = Failure{"approximation", "rounding_mode_failure", 0, {}};
		}
		result.elapsed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
														std::chrono::steady_clock::now() - begin)
		                        .count();
		return std::move(result);
	};
	auto fail = [&](std::string code, std::optional<Resource> resource = {}) {
		result.failure = Failure{"approximation", std::move(code), 0, resource};
	};
	if (!rounding.admitted()) {
		fail("rounding_mode_failure");
		return finish();
	}
	bool const cosine =
			input.target == "cosine" || input.target == "hamiltonian_cosine";
	bool const sine =
			input.target == "sine" || input.target == "hamiltonian_sine";
	bool const kapteyn = input.method == "jacobi_anger_kapteyn";
	bool const factorial = input.method == "jacobi_anger_factorial";
	bool const tolerance =
			input.constructor_parameters.degree_mode == "tolerance";
	auto const tau = input.target_parameters.effective_time;
	if ((!kapteyn && !factorial && input.method != "jacobi_anger_fixed") ||
	    (!cosine && !sine) || input.physical_domain != std::array{-1.0, 1.0} ||
	    input.target_parameters.map_center != 0 ||
	    input.target_parameters.map_radius != 1 ||
	    (cosine && input.parity != "even" && input.parity != "unrestricted") ||
	    (sine && input.parity != "odd" && input.parity != "unrestricted") ||
	    (tolerance && !kapteyn && !factorial)) {
		fail("unsupported_request");
		return finish();
	}
	if (!std::isfinite(tau) || input.degree < 0 ||
	    !std::isfinite(input.output_scale) ||
	    !std::isfinite(input.normalization) || !(input.normalization > 0) ||
	    !std::isfinite(input.strict_slack) || input.strict_slack < 0 ||
	    input.strict_slack >= 1 ||
	    input.output_scale != (1 - input.strict_slack) / input.normalization ||
	    (!tolerance && input.constructor_parameters.degree_mode != "fixed") ||
	    (tolerance &&
	     (input.constructor_parameters.max_degree < 0 ||
	      !std::isfinite(input.constructor_parameters.approximation_tolerance) ||
	      !(input.constructor_parameters.approximation_tolerance > 0)))) {
		fail("invalid_request");
		return finish();
	}
	// The prototype does not promise accurate binary64 argument reduction for
	// arbitrarily large times. This is an explicit precision boundary, not retry.
	if (std::abs(tau) > 1048576.0) {
		fail("unresolved_time_precision");
		return finish();
	}
	auto degree = static_cast<std::size_t>(input.degree);
	auto tail_work = std::size_t{0};
	if (kapteyn || factorial) {
		auto const u = std::abs(tau);
		if (tolerance && input.constructor_parameters.approximation_tolerance <
		                     64 * std::numeric_limits<double>::epsilon()) {
			fail("unresolved_requested_accuracy");
			return finish();
		}
		if (u == 0) {
			if (tolerance)
				degree = 0;
			result.first_omitted_order = degree + 1;
		} else {
			auto d = degree + 1;
			auto const cap =
					static_cast<std::size_t>(input.constructor_parameters.max_degree) + 1;
			if (tolerance) {
				// Compare before integer conversion, including astronomical finite
				// time.
				if (u >= static_cast<double>(cap)) {
					fail("resource_limit",
					     Resource{"degree", static_cast<std::size_t>(std::floor(u)),
					              cap - 1});
					return finish();
				}
				d = static_cast<std::size_t>(std::floor(u)) + 1;
			}
			auto const attempts = tolerance ? input.max_iterations : std::size_t{1};
			auto accepted = false;
			for (std::size_t attempt = 0; attempt < attempts; ++attempt) {
				if (tolerance && d > cap) {
					fail("resource_limit", Resource{"degree", d - 1, cap - 1});
					return finish();
				}
				if (128 > input.max_work - tail_work) {
					fail("resource_limit",
					     Resource{"logical_work", tail_work + 128, input.max_work});
					return finish();
				}
				tail_work +=
						128;  // 32 bounded positive-series terms and scalar operations.
				result.charged_work = tail_work;
				auto estimate = hamiltonian_log_tail(u, d, kapteyn);
				if (!estimate) {
					result.failure = estimate.error();
					return finish();
				}
				result.numerical_tail_log_estimate = scalar_text(*estimate);
				result.first_omitted_order = d;
				if (!tolerance ||
				    *estimate <=
				        std::log(
										input.constructor_parameters.approximation_tolerance)) {
					degree = d - 1;
					accepted = true;
					break;
				}
				++d;
			}
			if (!accepted) {
				fail("nonconvergence", Resource{"iterations", attempts + 1, attempts});
				return finish();
			}
			// A conservative numerical resolution floor; not a forward-error proof.
			if (tolerance && input.constructor_parameters.approximation_tolerance <
			                     64 * std::numeric_limits<double>::epsilon() *
			                         static_cast<double>(degree + 1)) {
				fail("unresolved_requested_accuracy");
				return finish();
			}
		}
	}
	auto const count = degree + 1;
	if (count > input.max_coefficients) {
		fail("resource_limit",
		     Resource{"coefficients", count, input.max_coefficients});
		return finish();
	}
	if (count > std::numeric_limits<std::size_t>::max() / sizeof(double)) {
		fail("resource_overflow");
		return finish();
	}
	auto const bytes = count * sizeof(double);
	// Reservation units are special-function iterations, not measured FLOPs.
	// Each call admits two capped iterations plus the integer recurrence.
	auto const per_call = 200000U + 2 * count;
	auto const calls =
			tau == 0 ? std::size_t{0} : (count + (cosine ? 1U : 0U)) / 2;
	if (calls > std::numeric_limits<std::size_t>::max() / per_call) {
		fail("resource_overflow");
		return finish();
	}
	auto const coefficient_work = calls * per_call;
	if (bytes > input.max_workspace_bytes) {
		fail("resource_limit", Resource{"bytes", bytes, input.max_workspace_bytes});
		return finish();
	}
	if (coefficient_work > input.max_work - tail_work) {
		auto const requested =
				coefficient_work > std::numeric_limits<std::size_t>::max() - tail_work
		        ? std::numeric_limits<std::size_t>::max()
		        : coefficient_work + tail_work;
		fail("resource_limit", Resource{"logical_work", requested, input.max_work});
		return finish();
	}
	result.charged_work = coefficient_work + tail_work;
	result.peak_workspace_bytes = bytes;
	result.output_owned_bytes = bytes;
	try {
		result.coefficients.assign(count, 0.0);
		if (tau == 0) {
			if (cosine)
				result.coefficients[0] = input.output_scale;
			return finish();
		}
		for (std::size_t n = cosine ? 0U : 1U; n < count; n += 2) {
			auto const bessel = boost::math::cyl_bessel_j(
					static_cast<int>(n), std::abs(tau), HamiltonianBesselPolicy{});
			auto const sign =
					((n / 2) % 2 == 0 ? 1.0 : -1.0) * (sine && tau < 0 ? -1.0 : 1.0);
			auto const value =
					input.output_scale * (n == 0 ? 1.0 : 2.0) * sign * bessel;
			// The library can return an underflowed zero before consulting policy.
			if (!std::isfinite(value) || bessel == 0 || value == 0 ||
			    std::fpclassify(value) == FP_SUBNORMAL) {
				result.coefficients.clear();
				fail("unresolved_coefficient_precision");
				return finish();
			}
			result.coefficients[n] = value;
		}
	} catch (std::bad_alloc const&) {
		result.coefficients.clear();
		fail("allocation_failure");
	} catch (std::exception const&) {
		result.coefficients.clear();
		fail("coefficient_evaluation_failure");
	}
	return finish();
}
}  // namespace test::approximation_bench
