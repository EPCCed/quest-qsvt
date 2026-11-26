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
	auto finish = [&] {
		if (output.failure && !request.constructor_parameters.retain_candidate_on_failure) {
			output.coefficients.clear();
			output.output_owned_bytes = 0;
		}
		if (!rounding.restore()) reject("rounding_mode_failure");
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
	// Explicit vectors, returned polynomial and a future reference update are
	// covered. Allocator metadata and native-library scratch are not modeled.
	auto const bytes = references * sizeof(double) * 16;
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
		if (nodes.size() != references) { reject("invalid_references"); return finish(); }
		auto target = [&](double point) {
			++*output.target_evaluations; ++*output.target_point_evaluations;
			auto const physical = std::lerp(request.physical_domain[0], request.physical_domain[1], (point + 1) / 2);
			return request.output_scale * (request.target == "cosine" ? std::cos(physical) : std::sin(physical));
		};
		if (!charge(references * references + references)) return finish();
		auto values = std::vector<double>(references);
		std::ranges::transform(nodes, values.begin(), target);
		auto trial = barycentric::level(std::move(nodes), values);
		if (!trial) { reject(barycentric::name(trial.error())); return finish(); }
		evidence.iterations = 1; evidence.reference_count = references;
		evidence.level_amplitude = scalar_text(trial->level);
		auto condition = 1.0;
		if (!charge(3 * count * references + count * count)) return finish();
		auto converted = barycentric::convert(*trial, controls.max_evaluation_condition, condition);
		if (!converted) { reject(barycentric::name(converted.error())); return finish(); }
		output.coefficients = std::move(*converted);
		output.output_owned_bytes = output.coefficients.size() * sizeof(double);
		auto fitting_error = 0.0, conversion_error = 0.0;
		for (std::size_t i = 0; i < grid; ++i) {
			if (!charge(4 * references + 1)) return finish();
			auto const point = -1 + 2 * static_cast<double>(i) / static_cast<double>(grid - 1);
			auto trial_value = barycentric::evaluate(*trial, point, controls.max_evaluation_condition, condition);
			if (!trial_value) { reject(barycentric::name(trial_value.error())); return finish(); }
			auto const stored_value = barycentric::polynomial(output.coefficients, point);
			conversion_error = std::max(conversion_error, std::abs(stored_value - *trial_value));
			fitting_error = std::max(fitting_error, std::abs(target(point) - stored_value));
			++evidence.validation_evaluations;
		}
		evidence.sampled_conversion_error = scalar_text(conversion_error);
		evidence.sampled_fitting_error = scalar_text(fitting_error);
		evidence.observed_max_evaluation_condition = scalar_text(condition);
		auto const gap = std::max(0.0, fitting_error - std::abs(trial->level));
		evidence.stopping_gap = scalar_text(gap);
		if (conversion_error > controls.conversion_tolerance) reject("conversion_validation_failed");
		else if (gap <= controls.optimizer_tolerance) output.optimizer_termination = "numerical_convergence";
		else {
			output.optimizer_termination = "iteration_limit";
			reject("nonconvergence");
		}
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
