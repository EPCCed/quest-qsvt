#pragma once

#include <chrono>
#include <new>
#include <qsp_approximation.hpp>
#include <stdexcept>

#include "constrained_minimax.hpp"
#include "native_normalization.hpp"

namespace test::approximation_bench {
inline auto constrained_construction(Request const& request) -> Construction {
	auto rounding = NativeNearestRounding{};
	auto const start = std::chrono::steady_clock::now();
	auto output = Construction{};
	output.target_evaluations = 0;
	auto reject = [&](std::string code, std::optional<Resource> resource = {}) {
		output.failure = Failure{"approximation", std::move(code), 0, resource};
	};
	auto finish = [&] {
		output.elapsed_ns =
		    std::chrono::duration_cast<std::chrono::nanoseconds>(
		        std::chrono::steady_clock::now() - start)
		        .count();
		if (!rounding.restore())
			reject("rounding_mode_failure");
		return std::move(output);
	};
	if (!rounding.admitted()) {
		reject("rounding_mode_failure");
		return finish();
	}
	auto const& controls = request.constructor_parameters;
	auto const& parameters = request.target_parameters;
	auto const inverse = request.target == "inverse";
	auto const sign = request.target == "sign";
	auto const isolated = request.target == "isolated_filter";
	auto const window = request.target == "window";
	auto const cosine =
	    request.target == "cosine" || request.target == "hamiltonian_cosine";
	auto const sine =
	    request.target == "sine" || request.target == "hamiltonian_sine";
	auto const hamiltonian = request.target == "hamiltonian_cosine" ||
	                         request.target == "hamiltonian_sine";
	if (request.degree < 0 || !controls.global_bound ||
	    !std::isfinite(*controls.global_bound) || *controls.global_bound <= 0 ||
	    *controls.global_bound >= 1 ||
	    !std::isfinite(controls.optimizer_tolerance) ||
	    controls.optimizer_tolerance <= 0 ||
	    controls.separation_nodes < 2 || controls.max_optimizer_iterations == 0 ||
	    controls.sampling_nodes == 1 || request.max_iterations == 0 ||
	    !std::isfinite(parameters.map_center) ||
	    !std::isfinite(parameters.map_radius) || parameters.map_radius <= 0 ||
	    request.fitting_set.empty()) {
		reject("invalid_request");
		return finish();
	}
	if (controls.degree_mode != "fixed" ||
	    !(inverse || sign || isolated || window || cosine || sine) ||
	    (request.parity != "even" && request.parity != "odd" &&
	     request.parity != "unrestricted") ||
	    (request.degree == 0 && request.parity == "odd")) {
		reject("unsupported_request");
		return finish();
	}
	if (request.degree > 128) {
		reject("resource_limit",
		       Resource{"degree", static_cast<std::size_t>(request.degree), 128});
		return finish();
	}
	auto const count = static_cast<std::size_t>(request.degree + 1);
	if (count > request.max_coefficients) {
		reject("resource_limit",
		       Resource{"coefficients", count, request.max_coefficients});
		return finish();
	}
	auto const initial_nodes =
	    controls.sampling_nodes == 0 ? 17 : controls.sampling_nodes;
	if (initial_nodes > request.max_grid_size ||
	    controls.separation_nodes > request.max_grid_size) {
		reject("resource_limit",
		       Resource{"grid_entries",
		                std::max(initial_nodes, controls.separation_nodes),
		                request.max_grid_size});
		return finish();
	}
	namespace app = qsp_tools::approximation;
	auto const fitting_bytes = constrained::multiply(
	    request.fitting_set.size(),
	    sizeof(qsp_tools::critical_point::interval_t<double>));
	if (fitting_bytes > request.max_workspace_bytes) {
		reject("resource_limit",
		       Resource{"bytes", fitting_bytes, request.max_workspace_bytes});
		return finish();
	}
	try {
		auto options = app::FixedDegreeOptions<double>{};
		options.degree = request.degree;
		options.physical_domain = {request.physical_domain[0],
		                           request.physical_domain[1]};
		options.fitting_set.reserve(request.fitting_set.size());
		for (auto const& piece : request.fitting_set)
			options.fitting_set.emplace_back(piece[0], piece[1]);
		options.normalization = request.normalization;
		options.strict_slack = request.strict_slack;
		options.required_contractivity_margin = request.required_contractivity_margin;
		options.max_result_bytes = request.max_workspace_bytes;
		options.parity = request.parity == "even"
		                     ? app::ParityRequirement::even
		                     : request.parity == "odd"
		                           ? app::ParityRequirement::odd
		                           : app::ParityRequirement::unrestricted;
		auto fixed = app::FixedDegreeRequest<double>::create(std::move(options));
		if (!fixed || request.output_scale != fixed->output_scale()) {
			reject("invalid_request");
			return finish();
		}
		if (fixed->domain_map().center() != parameters.map_center ||
		    fixed->domain_map().scale() != parameters.map_radius) {
			reject("unsupported_mapping");
			return finish();
		}
		if (inverse || sign) {
			auto const singularity = inverse ? 0.0 : parameters.center;
			if (!std::isfinite(singularity) ||
			    std::ranges::any_of(request.fitting_set,
			                        [singularity](auto const& piece) {
				                        return piece[0] <= singularity &&
				                               piece[1] >= singularity;
			                        })) {
				reject("invalid_fitting_set");
				return finish();
			}
		}
		if (isolated) {
			auto const peak = [center = parameters.center](auto const& piece) {
				return piece[0] == center && piece[1] == center;
			};
			if (!std::isfinite(parameters.center) ||
			    !std::isfinite(parameters.gap) || parameters.gap < 0 ||
			    !std::ranges::any_of(request.fitting_set, peak) ||
			    std::ranges::any_of(request.fitting_set, [&](auto const& piece) {
				    return !peak(piece) &&
				           !((piece[1] < parameters.center &&
				              piece[1] <= parameters.center - parameters.gap) ||
				             (piece[0] > parameters.center &&
				              piece[0] >= parameters.center + parameters.gap));
			    })) {
				reject("invalid_fitting_set");
				return finish();
			}
		}
		auto const lower = parameters.center - parameters.half_width;
		auto const upper = parameters.center + parameters.half_width;
		if (window) {
			if (!std::isfinite(lower) || !std::isfinite(upper) ||
			    parameters.half_width <= 0 ||
			    !std::isfinite(parameters.transition_width) ||
			    parameters.transition_width < 0 ||
			    std::ranges::any_of(request.fitting_set, [&](auto const& piece) {
				    auto const half_transition = parameters.transition_width / 2;
				    auto const pass = piece[0] >= lower + half_transition &&
				                      piece[1] <= upper - half_transition;
				    auto const stop =
				        (piece[1] < lower && piece[1] <= lower - half_transition) ||
				        (piece[0] > upper && piece[0] >= upper + half_transition);
				    return !pass && !stop;
			    })) {
				reject("invalid_fitting_set");
				return finish();
			}
		}
		if ((cosine || sine) && (!std::isfinite(parameters.effective_time) ||
		                        (!hamiltonian && parameters.effective_time != 1))) {
			reject("invalid_request");
			return finish();
		}
		auto invoke = [&]<constrained::Method Selected>() -> Construction {
			if (inverse)
				return constrained::solve<Selected>(request,
				                                    [](double x) { return 1 / x; });
			if (sign)
				return constrained::solve<Selected>(
				    request, [center = parameters.center](double x) {
					    return x < center ? -1.0 : 1.0;
				    });
			if (isolated)
				return constrained::solve<Selected>(
				    request, [center = parameters.center](double x) {
					    return x == center ? 1.0 : 0.0;
				    });
			if (window)
				return constrained::solve<Selected>(request, [lower, upper](double x) {
					return x >= lower && x <= upper ? 1.0 : 0.0;
				});
			if (cosine)
				return constrained::solve<Selected>(
				    request, [time = parameters.effective_time](double x) {
					    return std::cos(time * x);
				    });
			return constrained::solve<Selected>(
			    request, [time = parameters.effective_time](double x) {
				    return std::sin(time * x);
			    });
		};
		output = request.method == "constrained_lp"
		             ? invoke.template operator()<constrained::Method::simplex>()
		             : invoke.template operator()<constrained::Method::exchange>();
	} catch (std::bad_alloc const&) {
		reject("allocation_failure");
	} catch (std::length_error const&) {
		reject("allocation_failure");
	}
	return finish();
}

template <typename Executor>
auto constrained_construction(Request const& request, Executor const& executor)
    -> Construction {
	auto const start = std::chrono::steady_clock::now();
	auto output = hpx::dataflow(
	                  executor, [&] { return constrained_construction(request); })
	                  .get();
	// Include executor submission/wait in construction cost; rounding stays in
	// the worker body and is never held across this asynchronous wait.
	output.elapsed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
	                        std::chrono::steady_clock::now() - start)
	                        .count();
	return output;
}
}  // namespace test::approximation_bench
