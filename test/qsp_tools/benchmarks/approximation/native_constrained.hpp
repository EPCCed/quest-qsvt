#pragma once
#include <cfenv>
#include <chrono>
#include <new>
#include <qsp_approximation.hpp>
#include <stdexcept>
#include "constrained_minimax.hpp"

namespace test::approximation_bench {
struct ConstrainedRounding final {
	int previous{std::fegetround()};
	bool active{previous != -1 && std::fesetround(FE_TONEAREST) == 0};
	~ConstrainedRounding() { if (active) static_cast<void>(std::fesetround(previous)); }
	auto restore() -> bool {
		if (!active || std::fesetround(previous) != 0) return false;
		active = false;
		return true;
	}
};
inline auto constrained_construction(Request const& request) -> Construction {
	auto rounding = ConstrainedRounding{};
	auto const start = std::chrono::steady_clock::now();
	auto output = Construction{};
	output.target_evaluations = 0;
	auto reject = [&](std::string code, std::optional<Resource> resource = {}) {
		output.failure = Failure{"approximation", std::move(code), 0, resource};
	};
	auto finish = [&] {
		output.elapsed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
		    std::chrono::steady_clock::now() - start).count();
		if (!rounding.restore()) reject("rounding_mode_failure");
		return std::move(output);
	};
	if (!rounding.active) { reject("rounding_mode_failure"); return finish(); }
	auto const& controls = request.constructor_parameters;
	auto const& parameters = request.target_parameters;
	if (request.degree < 0 || !controls.global_bound ||
	    !std::isfinite(*controls.global_bound) || *controls.global_bound <= 0 || *controls.global_bound >= 1 ||
	    !std::isfinite(controls.optimizer_tolerance) || controls.optimizer_tolerance <= 0 ||
	    controls.separation_nodes < 2 || controls.max_optimizer_iterations == 0 ||
	    controls.sampling_nodes == 1 || request.max_iterations == 0 ||
	    !std::isfinite(parameters.map_center) || !std::isfinite(parameters.map_radius) || parameters.map_radius <= 0 ||
	    request.fitting_set.empty()) {
		reject("invalid_request"); return finish();
	}
	if (controls.degree_mode != "fixed" || (request.target != "inverse" && request.target != "sign") ||
	    (request.parity != "even" && request.parity != "odd" && request.parity != "unrestricted") ||
	    (request.degree == 0 && request.parity == "odd")) {
		reject("unsupported_request"); return finish();
	}
	if (request.degree > 128) {
		reject("resource_limit", Resource{"degree", static_cast<std::size_t>(request.degree), 128}); return finish();
	}
	auto const count = static_cast<std::size_t>(request.degree + 1);
	if (count > request.max_coefficients) {
		reject("resource_limit", Resource{"coefficients", count, request.max_coefficients}); return finish();
	}
	auto const initial_nodes = controls.sampling_nodes == 0 ? 17 : controls.sampling_nodes;
	if (initial_nodes > request.max_grid_size || controls.separation_nodes > request.max_grid_size) {
		reject("resource_limit", Resource{"grid_entries", std::max(initial_nodes, controls.separation_nodes), request.max_grid_size}); return finish();
	}
	namespace app = qsp_tools::approximation;
	auto options = app::FixedDegreeOptions<double>{};
	options.degree = request.degree;
	options.physical_domain = {request.physical_domain[0], request.physical_domain[1]};
	for (auto const& piece : request.fitting_set) options.fitting_set.emplace_back(piece[0], piece[1]);
	options.normalization = request.normalization;
	options.strict_slack = request.strict_slack;
	options.required_contractivity_margin = request.required_contractivity_margin;
	options.max_result_bytes = request.max_workspace_bytes;
	options.parity = request.parity == "even" ? app::ParityRequirement::even
	    : request.parity == "odd" ? app::ParityRequirement::odd : app::ParityRequirement::unrestricted;
	auto fixed = app::FixedDegreeRequest<double>::create(std::move(options));
	if (!fixed || request.output_scale != fixed->output_scale()) {
		reject("invalid_request"); return finish();
	}
	if (fixed->domain_map().center() != parameters.map_center ||
	    fixed->domain_map().scale() != parameters.map_radius) {
		reject("unsupported_mapping"); return finish();
	}
	auto const singularity = request.target == "inverse" ? 0.0 : parameters.center;
	if (!std::isfinite(singularity) || std::ranges::any_of(request.fitting_set, [singularity](auto const& piece) {
		return piece[0] <= singularity && piece[1] >= singularity;
	})) { reject("invalid_fitting_set"); return finish(); }
	try {
		auto const method = request.method == "constrained_lp"
		    ? constrained::Method::simplex : constrained::Method::exchange;
		if (request.target == "inverse")
			output = constrained::solve(request, method, [](double x) { return 1 / x; });
		else
			output = constrained::solve(request, method,
			    [center = parameters.center](double x) { return x < center ? -1.0 : 1.0; });
	} catch (std::bad_alloc const&) { reject("allocation_failure"); }
	catch (std::length_error const&) { reject("allocation_failure"); }
	return finish();
}
template <typename Executor>
auto constrained_construction(Request const& request, Executor const& executor) -> Construction {
	auto const start = std::chrono::steady_clock::now();
	auto output = hpx::dataflow(executor, [&] { return constrained_construction(request); }).get();
	// Include executor submission/wait in construction cost; rounding stays in
	// the worker body and is never held across this asynchronous wait.
	output.elapsed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
	    std::chrono::steady_clock::now() - start).count();
	return output;
}
}  // namespace test::approximation_bench
