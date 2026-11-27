#pragma once
#include "native_construction.hpp"
#include "reciprocal_constructor.hpp"

namespace test::approximation_bench {
template <typename Executor>
auto reciprocal_construction(Request const& input, Executor const& executor)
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
	auto const windowed = input.method == "windowed_inverse";
	if (!windowed && input.method != "sunderhauf_reciprocal")
		return reject("unsupported_method");
	if (input.target != "inverse" || input.degree < 1 || input.degree % 2 != 1 ||
	    !std::isfinite(p.map_radius) || p.map_radius <= 0 ||
	    !std::isfinite(p.gap) || p.gap <= 0 || p.gap >= p.map_radius ||
	    input.strict_slack <= 0 || !normalization_consistent(input))
		return reject("invalid_request");
	if (input.parity != "odd" || p.map_center != 0 || p.center != 0 ||
	    input.constructor_parameters.degree_mode != "fixed")
		return reject("unsupported_request");
	auto const window_degree = input.constructor_parameters.window_degree;
	if ((windowed && (window_degree < 2 || window_degree % 2 != 0 ||
	                  window_degree >= input.degree ||
	                  !std::isfinite(input.constructor_parameters.smoothing) ||
	                  input.constructor_parameters.smoothing <= 0)) ||
	    (!windowed && window_degree != 0))
		return reject("invalid_request");
	if (input.physical_domain != std::array{-p.map_radius, p.map_radius})
		return reject("unsupported_mapping");
	if (input.fitting_set != std::vector<std::array<double, 2>>{
															 {-p.map_radius, -p.gap}, {p.gap, p.map_radius}})
		return reject("invalid_fitting_set");
	if (input.degree > 511)
		return reject(
				"resource_limit",
				Resource{"degree", static_cast<std::size_t>(input.degree), 511});
	auto const count = static_cast<std::size_t>(input.degree) + 1;
	if (count > input.max_coefficients)
		return reject("resource_limit",
		              Resource{"coefficients", count, input.max_coefficients});
	auto const bytes = 16 * (count + 2) * sizeof(double);
	auto const work = 16 * (count + 2) * (count + 2);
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
	options.parity = qsp_tools::approximation::ParityRequirement::odd;
	auto fixed = make_native_fixed_request(std::move(options));
	if (!fixed)
		return reject("invalid_request");
	auto const gap = p.gap / p.map_radius;
	if (!(gap > 0) || !(gap < 1))
		return reject("invalid_request");
	if (windowed &&
	    input.constructor_parameters.smoothing * (1 + 0.75 * gap) > 32)
		return reject("unsupported_request");
	if (!rounding.restore())
		return reject("rounding_mode_failure");
	auto const begin = std::chrono::steady_clock::now();
	auto window_l1 = 0.0;
	auto result = [&] {
		if (windowed)
			return qsp_tools::approximation::approximate(
					executor,
					reciprocal::Windowed{gap, p.map_radius, window_degree,
					                     input.constructor_parameters.smoothing,
					                     &window_l1},
					[](double x) { return 1 / x; }, *fixed);
		return qsp_tools::approximation::approximate(
				executor, reciprocal::Explicit{gap, p.map_radius},
				[](double x) { return 1 / x; }, *fixed);
	}();
	output.elapsed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
													std::chrono::steady_clock::now() - begin)
	                        .count();
	if (!result)
		return reject(approximation_code(result.error().code));
	output.reciprocal = ReciprocalEvidence{
			static_cast<std::size_t>(input.degree - window_degree),
			static_cast<std::size_t>(window_degree),
			windowed ? std::optional{scalar_text(window_l1)} : std::nullopt};
	output.output_owned_bytes = result->modeled_storage_bytes();
	output.coefficients.assign(result->coefficients().begin(),
	                           result->coefficients().end());
	return output;
}
}  // namespace test::approximation_bench
