#pragma once
#include <chrono>
#include <new>
#include <stdexcept>
#include "barycentric_remez.hpp"
#include "native_normalization.hpp"

namespace test::approximation_bench {
inline auto barycentric_construction(Request const& request) -> Construction {
	auto const begin = std::chrono::steady_clock::now();
	auto rounding = NativeNearestRounding{};
	auto output = Construction{};
	output.target_evaluations = output.target_point_evaluations = 0;
	output.target_interval_evaluations = output.target_dual_evaluations = 0;
	output.charged_work = 0;
	output.barycentric.emplace();
	auto& evidence = *output.barycentric;
	auto reject = [&](std::string code, std::optional<Resource> resource = {}) {
		output.failure = Failure{"approximation", std::move(code), 0, resource};
	};
	auto exhausted_iterations = [&] {
		output.optimizer_termination = "iteration_limit";
		auto const available = request.constructor_parameters.max_optimizer_iterations;
		if (available == std::numeric_limits<std::size_t>::max()) reject("resource_overflow");
		else reject("nonconvergence", Resource{"iterations", available + 1, available});
	};
	auto finish = [&] {
		if (!rounding.restore()) reject("rounding_mode_failure");
		if (output.failure && !request.constructor_parameters.retain_candidate_on_failure) {
			output.coefficients.clear();
			output.output_owned_bytes = 0;
		}
		output.elapsed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
		    std::chrono::steady_clock::now() - begin).count();
		return std::move(output);
	};
	auto charge = [&](std::size_t amount) {
		if (amount > std::numeric_limits<std::size_t>::max() - *output.charged_work) {
			reject("resource_overflow"); return false;
		}
		auto const requested = *output.charged_work + amount;
		if (requested > request.max_work) {
			reject("resource_limit", Resource{"logical_work", requested, request.max_work}); return false;
		}
		output.charged_work = requested; return true;
	};
	auto const& controls = request.constructor_parameters;
	if (!rounding.admitted()) { reject("rounding_mode_failure"); return finish(); }
	if (request.degree < 0 || request.degree == std::numeric_limits<int>::max() ||
	    !normalization_consistent(request) || !std::isfinite(controls.optimizer_tolerance) ||
	    controls.optimizer_tolerance <= 0 || !std::isfinite(controls.conversion_tolerance) ||
	    controls.conversion_tolerance <= 0 || !std::isfinite(controls.max_evaluation_condition) ||
	    controls.max_evaluation_condition < 1 || controls.max_optimizer_iterations == 0 ||
	    !std::isfinite(request.physical_domain[0]) || !std::isfinite(request.physical_domain[1]) ||
	    !(request.physical_domain[0] < request.physical_domain[1])) {
		reject("invalid_request"); return finish();
	}
	if (request.parity != "unrestricted" || controls.degree_mode != "fixed" ||
	    (request.target != "cosine" && request.target != "sine") ||
	    request.fitting_set.size() != 1 || request.fitting_set.front() != request.physical_domain ||
	    request.target_parameters.effective_time != 1 || controls.global_bound) {
		reject("unsupported_request"); return finish();
	}
	auto const count = static_cast<std::size_t>(request.degree) + 1;
	auto const references = count + 1;
	auto const grid = controls.sampling_nodes == 0 ? std::size_t{1025} : controls.sampling_nodes;
	if (count > request.max_coefficients) {
		reject("resource_limit", Resource{"coefficients", count, request.max_coefficients}); return finish();
	}
	if (grid < 3 || grid < references) { reject("incomplete_extrema_search"); return finish(); }
	if (grid > request.max_grid_size) {
		reject("resource_limit", Resource{"grid_entries", grid, request.max_grid_size}); return finish();
	}
	if (!controls.initial_references.empty() && controls.initial_references.size() != references) {
		reject("invalid_references"); return finish();
	}
	// Trial/conversion/derivative/reference vectors, output, and both candidate
	// lists are covered. Allocator metadata and library scratch are not modeled.
	if (grid > (std::numeric_limits<std::size_t>::max() - references * 256 - 96) / 32) {
		reject("resource_overflow"); return finish();
	}
	auto const bytes = references * 256 + (grid + 3) * 32;
	if (bytes > request.max_workspace_bytes) {
		reject("resource_limit", Resource{"bytes", bytes, request.max_workspace_bytes}); return finish();
	}
	output.peak_workspace_bytes = bytes;
	try {
		auto nodes = controls.initial_references;
		if (nodes.empty()) {
			nodes.resize(references);
			for (std::size_t i = 0; i < references; ++i)
				nodes[i] = i == 0 ? -1 : i + 1 == references ? 1
				    : -std::cos(std::numbers::pi * static_cast<double>(i) / static_cast<double>(references - 1));
		}
		if (nodes.size() != references ||
		    !std::ranges::all_of(nodes, [](double x) { return std::isfinite(x) && std::abs(x) <= 1; }) ||
		    std::ranges::adjacent_find(nodes, std::greater_equal{}) != nodes.end()) {
			reject("invalid_references"); return finish();
		}
		auto target = [&](double point) {
			++*output.target_evaluations; ++*output.target_point_evaluations;
			auto const physical = std::lerp(request.physical_domain[0], request.physical_domain[1], (point + 1) / 2);
			return request.output_scale * (request.target == "cosine" ? std::cos(physical) : std::sin(physical));
		};
		auto previous_level = 0.0;
		for (std::size_t iteration = 0; iteration < controls.max_optimizer_iterations; ++iteration) {
			if (!charge(references * references + references)) return finish();
			auto values = std::vector<double>(references);
			std::ranges::transform(nodes, values.begin(), target);
			auto trial = barycentric::level(std::move(nodes), values);
			if (!trial) { reject(barycentric::name(trial.error())); return finish(); }
			if (std::abs(trial->level) + controls.optimizer_tolerance < previous_level) {
				reject("nonmonotonic_exchange"); return finish();
			}
			auto condition = 1.0;
			if (!charge(3 * count * references + count * count)) return finish();
			auto converted = barycentric::convert(*trial, controls.max_evaluation_condition, condition);
			if (!converted) { reject(barycentric::name(converted.error())); return finish(); }
			output.coefficients = std::move(*converted);
			output.output_owned_bytes = output.coefficients.size() * sizeof(double);
			evidence = BarycentricEvidence{};
			evidence.iterations = iteration + 1; evidence.reference_count = references;
			evidence.level_amplitude = scalar_text(trial->level);
			auto const derivative = barycentric::derivative(output.coefficients);
			auto fitting_error = 0.0, conversion_error = 0.0;
			auto strongest = barycentric::Sample{};
			auto sample = [&](double point) -> std::optional<barycentric::Sample> {
				if (!charge(4 * references + 1)) return {};
				auto trial_value = barycentric::evaluate(*trial, point, controls.max_evaluation_condition, condition);
				if (!trial_value) { reject(barycentric::name(trial_value.error())); return {}; }
				auto const stored_value = barycentric::polynomial(output.coefficients, point);
				auto const error = target(point) - stored_value;
				auto const change = std::abs(stored_value - *trial_value);
				if (!std::isfinite(stored_value) || !std::isfinite(error) || !std::isfinite(change)) {
					reject("nonfinite_arithmetic"); return {};
				}
				conversion_error = std::max(conversion_error, change);
				fitting_error = std::max(fitting_error, std::abs(error));
				++evidence.validation_evaluations;
				if (std::abs(error) > std::abs(strongest.error)) strongest = {point, error};
				return barycentric::Sample{point, error};
			};
			auto slope = [&](double point) -> std::optional<double> {
				if (!charge(count + 2)) return {};
				++*output.target_evaluations; ++*output.target_point_evaluations;
				auto const physical = std::lerp(request.physical_domain[0], request.physical_domain[1], (point + 1) / 2);
				auto const radius = request.physical_domain[1] / 2 - request.physical_domain[0] / 2;
				auto const value = request.output_scale * radius *
				    (request.target == "cosine" ? -std::sin(physical) : std::cos(physical)) -
				    barycentric::polynomial(derivative, point);
				if (!std::isfinite(value)) { reject("nonfinite_arithmetic"); return {}; }
				return value;
			};
			auto candidates = std::vector<barycentric::Sample>{};
			candidates.reserve(grid + references + 3);
			auto previous_point = -1.0, previous_slope = 0.0;
			for (std::size_t i = 0; i < grid; ++i) {
				auto const point = -1 + 2 * static_cast<double>(i) / static_cast<double>(grid - 1);
				auto value = sample(point); if (!value) return finish();
				auto gradient = slope(point); if (!gradient) return finish();
				if (i == 0 || i + 1 == grid) candidates.push_back(*value);
				if (*gradient == 0) candidates.push_back(*value);
				else if (i != 0 && previous_slope != 0 && std::signbit(*gradient) != std::signbit(previous_slope)) {
					auto lower = previous_point, upper = point, lower_slope = previous_slope;
					// Bisection refines an observed derivative sign change. It
					// does not prove this finite search found every stationary point.
					for (std::size_t step = 0; step < 64; ++step) {
						auto const middle = std::midpoint(lower, upper);
						if (middle == lower || middle == upper || upper - lower <= 8 * std::numeric_limits<double>::epsilon()) break;
						auto middle_slope = slope(middle); if (!middle_slope) return finish();
						if (*middle_slope == 0) { lower = upper = middle; break; }
						if (std::signbit(*middle_slope) != std::signbit(lower_slope)) upper = middle;
						else { lower = middle; lower_slope = *middle_slope; }
					}
					auto extremum = sample(std::midpoint(lower, upper)); if (!extremum) return finish();
					candidates.push_back(*extremum);
				}
				previous_point = point; previous_slope = *gradient;
			}
			auto reference_minimum = std::numeric_limits<double>::infinity();
			auto alternating = true, previous_sign = false;
			for (std::size_t i = 0; i < references; ++i) {
				auto value = sample(trial->nodes[i]); if (!value) return finish();
				candidates.push_back(*value);
				auto const sign = std::signbit(value->error);
				alternating = alternating && value->error != 0 && (i == 0 || sign != previous_sign);
				previous_sign = sign;
				reference_minimum = std::min(reference_minimum, std::abs(value->error));
			}
			candidates.push_back(strongest);
			evidence.sampled_conversion_error = scalar_text(conversion_error);
			evidence.sampled_fitting_error = scalar_text(fitting_error);
			evidence.observed_max_evaluation_condition = scalar_text(condition);
			auto const gap = std::max(0.0, fitting_error - reference_minimum);
			evidence.stopping_gap = scalar_text(gap);
			if (conversion_error > controls.conversion_tolerance) {
				reject("conversion_validation_failed"); return finish();
			}
			if (fitting_error <= controls.optimizer_tolerance || (alternating && gap <= controls.optimizer_tolerance)) {
				output.optimizer_termination = "numerical_convergence"; return finish();
			}
			if (iteration + 1 == controls.max_optimizer_iterations) {
				exhausted_iterations(); return finish();
			}
			if (!charge(candidates.size() * references + candidates.size())) return finish();
			nodes = barycentric::exchange(std::move(candidates), references,
			    std::max(0.0, std::abs(trial->level) - controls.optimizer_tolerance));
			if (nodes.empty() && std::abs(trial->level) <= controls.optimizer_tolerance)
				nodes = barycentric::seed_exchange(trial->nodes, strongest.point);
			if (nodes.empty()) { reject("incomplete_extrema_search"); return finish(); }
			if (nodes == trial->nodes) { reject("stalled_reference_exchange"); return finish(); }
			previous_level = std::abs(trial->level);
		}
		exhausted_iterations();
	} catch (std::bad_alloc const&) { reject("allocation_failure"); }
	catch (std::length_error const&) { reject("allocation_failure"); }
	return finish();
}

template <typename Executor>
auto barycentric_construction(Request const& request, Executor const& executor) -> Construction {
	auto const begin = std::chrono::steady_clock::now();
	auto output = hpx::dataflow(executor, [&] { return barycentric_construction(request); }).get();
	output.elapsed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
	    std::chrono::steady_clock::now() - begin).count();
	return output;
}
}  // namespace test::approximation_bench
