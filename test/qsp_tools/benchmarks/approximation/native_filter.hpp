#pragma once
#include "analytic_filter_constructor.hpp"
#include "native_construction.hpp"

namespace test::approximation_bench {
template <typename Executor>
auto filter_construction(Request const& input, Executor const& executor)
		-> Construction {
	auto output = Construction{};
	output.target_evaluations = 0;
	auto rounding = NativeNearestRounding{};
	auto reject = [&](std::string code, std::optional<Resource> resource = {}) {
		output.failure = Failure{"approximation", std::move(code), 0, resource};
		return output;
	};
	if (!rounding.admitted())
		return reject("rounding_mode_failure");
	auto const& p = input.target_parameters;
	auto const isolated = input.method == "lin_tong_isolated";
	auto const window =
			input.method == "erf_window" || input.method == "rule_gaussian_window";
	auto const erf = input.method == "erf_window" || input.method == "erf_sign";
	auto const even = isolated || window;
	auto const centered = p.center == p.map_center;
	if (!isolated && !erf && input.method != "rule_gaussian_sign" &&
	    input.method != "rule_gaussian_window")
		return reject("unsupported_method");
	if (input.target != (isolated ? "isolated_filter"
	                     : window ? "window"
	                              : "sign") ||
	    input.degree < (even ? 2 : 1) || input.degree % 2 != (even ? 0 : 1) ||
	    !std::isfinite(p.map_center) || !std::isfinite(p.center) ||
	    !std::isfinite(p.map_radius) || !(p.map_radius > 0) ||
	    input.strict_slack <= 0 || !normalization_consistent(input))
		return reject("invalid_request");
	auto const family_radius = p.map_radius + std::abs(p.map_center - p.center);
	if (!std::isfinite(family_radius))
		return reject("invalid_request");
	if ((isolated &&
	     (!std::isfinite(p.gap) || !(p.gap > 0) || !(p.gap < family_radius))) ||
	    (!isolated &&
	     (!std::isfinite(p.transition_width) || !(p.transition_width > 0) ||
	      !(p.transition_width < family_radius) ||
	      !std::isfinite(input.constructor_parameters.smoothing) ||
	      !(input.constructor_parameters.smoothing > 0) ||
	      input.constructor_parameters.smoothing > 64)))
		return reject("invalid_request");
	if (window &&
	    (!std::isfinite(p.half_width) || p.half_width <= p.transition_width / 2 ||
	     p.half_width >= family_radius - p.transition_width / 2))
		return reject("invalid_request");
	if (erf && input.constructor_parameters.smoothing *
	                   (window ? 1 + p.half_width / family_radius : 1) >
	               32)
		return reject("unsupported_request");
	if (input.parity != (centered ? (even ? "even" : "odd") : "unrestricted") ||
	    input.constructor_parameters.degree_mode != "fixed")
		return reject("unsupported_request");
	if (input.degree > 512)
		return reject(
				"resource_limit",
				Resource{"degree", static_cast<std::size_t>(input.degree), 512});
	auto const count = static_cast<std::size_t>(input.degree) + 1;
	if (count > input.max_coefficients)
		return reject("resource_limit",
		              Resource{"coefficients", count, input.max_coefficients});
	// Conservative live scalar payload, separate from measured process RSS.
	auto const bytes = 8 * count * sizeof(double);
	auto const work = 8 * count * count;
	if (bytes > input.max_workspace_bytes)
		return reject("resource_limit",
		              Resource{"bytes", bytes, input.max_workspace_bytes});
	if (work > input.max_work)
		return reject("resource_limit",
		              Resource{"logical_work", work, input.max_work});
	output.peak_workspace_bytes = bytes;
	output.charged_work = work;
	auto options = qsp_tools::approximation::FixedDegreeOptions<double>{};
	options.degree = input.degree;
	options.physical_domain = {input.physical_domain[0],
	                           input.physical_domain[1]};
	for (auto const& interval : input.fitting_set)
		options.fitting_set.emplace_back(interval[0], interval[1]);
	options.normalization = input.normalization;
	options.strict_slack = input.strict_slack;
	options.required_contractivity_margin = input.required_contractivity_margin;
	options.max_result_bytes = input.max_workspace_bytes;
	options.parity =
			!centered ? qsp_tools::approximation::ParityRequirement::unrestricted
			: even    ? qsp_tools::approximation::ParityRequirement::even
			          : qsp_tools::approximation::ParityRequirement::odd;
	auto fixed = make_native_fixed_request(std::move(options));
	if (!fixed)
		return reject("invalid_request");
	if (fixed->domain_map().center() != p.map_center ||
	    fixed->domain_map().scale() != p.map_radius)
		return reject("unsupported_mapping");
	if (isolated ? (input.fitting_set.size() != 3 ||
	                input.fitting_set[0][1] > p.center - p.gap ||
	                input.fitting_set[1] != std::array{p.center, p.center} ||
	                input.fitting_set[2][0] < p.center + p.gap)
	    : window ? (input.fitting_set.size() != 3 ||
	                input.fitting_set[0][1] >
	                    p.center - p.half_width - p.transition_width / 2 ||
	                input.fitting_set[1][0] <
	                    p.center - p.half_width + p.transition_width / 2 ||
	                input.fitting_set[1][1] >
	                    p.center + p.half_width - p.transition_width / 2 ||
	                input.fitting_set[2][0] <
	                    p.center + p.half_width + p.transition_width / 2)
	             : (input.fitting_set.size() != 2 ||
	                input.fitting_set[0][1] > p.center - p.transition_width / 2 ||
	                input.fitting_set[1][0] < p.center + p.transition_width / 2))
		return reject("invalid_fitting_set");
	auto const mapped_gap = p.gap / family_radius;
	auto const mapped_half_width = p.half_width / family_radius;
	auto const slope = p.map_radius / family_radius;
	auto const offset = (p.map_center - p.center) / family_radius;
	if (!rounding.restore())
		return reject("rounding_mode_failure");
	auto const begin = std::chrono::steady_clock::now();
	auto target = [center = p.center, half_width = p.half_width, isolated,
	               window](double x) {
		return isolated ? (x == center ? 1.0 : 0.0)
		       : window ? (std::abs(x - center) < half_width ? 1.0 : 0.0)
		                : (x < center ? -1.0 : 1.0);
	};
	auto result = [&] {
		if (isolated)
			return qsp_tools::approximation::approximate(
					executor, filters::LinTongIsolated{mapped_gap, slope, offset}, target,
					*fixed);
		if (window && !erf)
			return qsp_tools::approximation::approximate(
					executor,
					filters::RuleGaussianWindow{input.constructor_parameters.smoothing,
					                            mapped_half_width, slope, offset},
					target, *fixed);
		if (window)
			return qsp_tools::approximation::approximate(
					executor,
					filters::ErfFilter<true>{input.constructor_parameters.smoothing,
					                         mapped_half_width, slope, offset},
					target, *fixed);
		if (erf)
			return qsp_tools::approximation::approximate(
					executor,
					filters::ErfFilter<false>{input.constructor_parameters.smoothing, 0,
					                          slope, offset},
					target, *fixed);
		return qsp_tools::approximation::approximate(
				executor,
				filters::RuleGaussianSign{input.constructor_parameters.smoothing, 0,
				                          slope, offset},
				target, *fixed);
	}();
	output.elapsed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
													std::chrono::steady_clock::now() - begin)
	                        .count();
	if (!result) {
		output.failure = Failure{
				"approximation", approximation_code(result.error().code), 0, {}};
		return output;
	}
	output.output_owned_bytes = result->modeled_storage_bytes();
	output.coefficients.assign(result->coefficients().begin(),
	                           result->coefficients().end());
	return output;
}
}  // namespace test::approximation_bench
