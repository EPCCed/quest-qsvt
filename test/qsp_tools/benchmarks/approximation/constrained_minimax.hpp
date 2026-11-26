#pragma once

#include <Eigen/Core>
#include <Eigen/QR>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <new>
#include <numbers>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <vector>

#include "native_contract.hpp"

namespace test::approximation_bench::constrained {
// Build-tree prototypes. All feasibility and stopping tests below are numerical.
// Neither a finite LP objective nor a separation grid is a continuum certificate.
enum class Method { simplex, exchange };
using Matrix =
    Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;
using Vector = Eigen::VectorXd;
struct Sample final {
	double y{}, target{};
	bool fitting{};
};
struct Model final {
	Matrix a;
	Vector b;
	double initial_error{};
};
inline auto add(std::size_t a, std::size_t b) -> std::size_t {
	return a > std::numeric_limits<std::size_t>::max() - b
	           ? std::numeric_limits<std::size_t>::max()
	           : a + b;
}
inline auto multiply(std::size_t a, std::size_t b) -> std::size_t {
	return b != 0 && a > std::numeric_limits<std::size_t>::max() / b
	           ? std::numeric_limits<std::size_t>::max()
	           : a * b;
}
struct Budget final {
	Request const& request;
	Construction& output;
	std::size_t work{}, peak{}, retained_bytes{};
	auto stop(std::string code, std::string termination,
	          std::optional<Resource> exhausted = {}) -> bool {
		output.failure = Failure{"approximation", std::move(code), 0, exhausted};
		output.optimizer_termination = std::move(termination);
		return false;
	}
	auto charge(std::size_t amount) -> bool {
		auto const requested = add(work, amount);
		if (requested > request.max_work)
			return stop("resource_limit", "logical_work_limit",
			            Resource{"logical_work", requested, request.max_work});
		work = requested;
		output.charged_work = work;
		return true;
	}
	auto admit(std::size_t bytes) -> bool {
		if (bytes > request.max_workspace_bytes)
			return stop("resource_limit", "workspace_limit",
			            Resource{"bytes", bytes, request.max_workspace_bytes});
		peak = std::max(peak, bytes);
		output.peak_workspace_bytes = peak;
		return true;
	}
	auto iteration() -> bool {
		auto& count = output.constrained->optimizer_iterations;
		if (count == request.constructor_parameters.max_optimizer_iterations)
			return stop("nonconvergence", "optimizer_iteration_limit",
			            Resource{"optimizer_iterations", add(count, 1), count});
		++count;
		return true;
	}
};
inline auto basis(double y, int degree) -> std::array<double, 129> {
	auto result = std::array<double, 129>{};
	result[0] = 1;
	if (degree > 0)
		result[1] = y;
	for (int j = 2; j <= degree; ++j)
		result[static_cast<std::size_t>(j)] =
				2 * y * result[static_cast<std::size_t>(j - 1)] -
				result[static_cast<std::size_t>(j - 2)];
	return result;
}
inline auto evaluate(std::vector<double> const& coefficients, double y) -> double {
	double first{}, second{};
	for (std::size_t j = coefficients.size(); j-- > 1;) {
		auto const next = coefficients[j] + 2 * y * first - second;
		second = first;
		first = next;
	}
	return coefficients[0] + y * first - second;
}
inline auto node(double lo, double hi, std::size_t j, std::size_t count) -> double {
	if (j == 0)
		return lo;
	if (j + 1 == count)
		return hi;
	auto const fraction =
	    (1 - std::cos(std::numbers::pi * static_cast<double>(j) /
	                  static_cast<double>(count - 1))) /
	    2;
	return std::lerp(lo, hi, fraction);
}
inline auto model(std::vector<Sample> const& samples,
                  std::span<int const> indices, int degree, double beta) -> Model {
	auto const rows = static_cast<Eigen::Index>(2 * samples.size() + 1);
	auto const columns = static_cast<Eigen::Index>(indices.size() + 1);
	auto result = Model{Matrix::Zero(rows, columns), Vector::Zero(rows), 0};
	for (std::size_t i = 0; i < samples.size(); ++i) {
		auto const& sample = samples[i];
		auto const phi = basis(sample.y, degree);
		auto const row = static_cast<Eigen::Index>(2 * i);
		for (std::size_t k = 0; k < indices.size(); ++k) {
			result.a(row, static_cast<Eigen::Index>(k)) = phi[static_cast<std::size_t>(indices[k])];
			result.a(row + 1, static_cast<Eigen::Index>(k)) = -phi[static_cast<std::size_t>(indices[k])];
		}
		if (sample.fitting) {
			result.a(row, columns - 1) = result.a(row + 1, columns - 1) = -1;
			result.b[row] = sample.target;
			result.b[row + 1] = -sample.target;
			result.initial_error = std::max(result.initial_error, std::abs(sample.target));
		} else {
			result.b[row] = result.b[row + 1] = beta;
		}
	}
	result.a(rows - 1, columns - 1) = -1;
	return result;
}
inline auto simplex(Model const& finite, Budget& budget) -> std::optional<Vector> {
	auto const rows = finite.a.rows(), coefficients = finite.a.cols() - 1;
	auto const variables = 2 * coefficients + 1;
	auto const columns = variables + rows + 1;
	auto tableau = Matrix::Zero(rows + 1, columns).eval();
	auto basic = std::vector<Eigen::Index>(static_cast<std::size_t>(rows));
	for (Eigen::Index i = 0; i < rows; ++i) {
		for (Eigen::Index j = 0; j < coefficients; ++j) {
			tableau(i, j) = finite.a(i, j);
			tableau(i, coefficients + j) = -finite.a(i, j);
		}
		// Free c=u-v; t=M-z. Restricting t<=M preserves the optimum because
		// c=0,t=M is feasible. All initial right sides are nonnegative.
		tableau(i, variables - 1) = -finite.a(i, coefficients);
		tableau(i, columns - 1) = finite.b[i] - finite.a(i, coefficients) * finite.initial_error;
		tableau(i, variables + i) = 1;
		basic[static_cast<std::size_t>(i)] = variables + i;
	}
	tableau(rows, variables - 1) = -1;
	auto const tolerance = budget.request.constructor_parameters.optimizer_tolerance;
	while (true) {
		if (!budget.iteration() || !budget.charge(multiply(
		        static_cast<std::size_t>(rows + 1), static_cast<std::size_t>(columns))))
			return {};
		Eigen::Index entering = -1;
		// Bland entering and leaving ties are stable in declared row order.
		for (Eigen::Index j = 0; j + 1 < columns; ++j)
			if (tableau(rows, j) < -tolerance) {
				entering = j;
				break;
			}
		if (entering < 0)
			break;
		Eigen::Index leaving = -1;
		double ratio = std::numeric_limits<double>::infinity();
		for (Eigen::Index i = 0; i < rows; ++i) {
			if (tableau(i, entering) <= tolerance)
				continue;
			auto const candidate = tableau(i, columns - 1) / tableau(i, entering);
			if (candidate < ratio - tolerance ||
			    (std::abs(candidate - ratio) <= tolerance &&
			     (leaving < 0 || basic[static_cast<std::size_t>(i)] < basic[static_cast<std::size_t>(leaving)]))) {
				ratio = candidate;
				leaving = i;
			}
		}
		if (leaving < 0 || ratio < -tolerance) {
			budget.stop("nonconvergence", "simplex_numerical_breakdown");
			return {};
		}
		if (!budget.charge(multiply(2, multiply(static_cast<std::size_t>(rows + 1),
		                                      static_cast<std::size_t>(columns))))) return {};
		auto const pivot = tableau(leaving, entering);
		tableau.row(leaving) /= pivot;
		for (Eigen::Index i = 0; i <= rows; ++i) {
			if (i == leaving)
				continue;
			auto const factor = tableau(i, entering);
			tableau.row(i) -= factor * tableau.row(leaving);
			tableau(i, entering) = 0;
		}
		basic[static_cast<std::size_t>(leaving)] = entering;
		if (!tableau.allFinite()) {
			budget.stop("nonconvergence", "simplex_nonfinite_iterate");
			return {};
		}
	}
	auto values = Vector::Zero(variables).eval();
	for (Eigen::Index i = 0; i < rows; ++i)
		if (basic[static_cast<std::size_t>(i)] < variables)
			values[basic[static_cast<std::size_t>(i)]] = tableau(i, columns - 1);
	auto result = Vector(coefficients + 1);
	result.head(coefficients) = values.head(coefficients) - values.segment(coefficients, coefficients);
	result[coefficients] = finite.initial_error - values[variables - 1];
	return result;
}
inline auto exchange(Model const& finite, Budget& budget) -> std::optional<Vector> {
	auto const n = finite.a.cols(), rows = finite.a.rows();
	auto point = Vector::Zero(n).eval();
	point[n - 1] = finite.initial_error;
	auto objective = Vector::Zero(n).eval();
	objective[n - 1] = 1;
	auto active = std::vector<Eigen::Index>{};
	active.reserve(static_cast<std::size_t>(n));
	auto const tolerance = budget.request.constructor_parameters.optimizer_tolerance;
	auto const rank_threshold = 64 * std::numeric_limits<double>::epsilon() * static_cast<double>(n);
	while (true) {
		if (!budget.iteration() || !budget.charge(add(
		        multiply(16, multiply(static_cast<std::size_t>(n), multiply(static_cast<std::size_t>(n), static_cast<std::size_t>(n)))),
		        multiply(4, multiply(static_cast<std::size_t>(rows), static_cast<std::size_t>(n)))))) return {};
		auto direction = (-objective).eval();
		auto multipliers = Vector{};
		if (!active.empty()) {
			auto transposed = Eigen::MatrixXd(n, static_cast<Eigen::Index>(active.size()));
			for (std::size_t j = 0; j < active.size(); ++j)
				transposed.col(static_cast<Eigen::Index>(j)) = finite.a.row(active[j]).transpose();
			auto qr = Eigen::ColPivHouseholderQR<Eigen::MatrixXd>{transposed};
			qr.setThreshold(rank_threshold);
			if (qr.rank() != static_cast<Eigen::Index>(active.size())) {
				budget.stop("nonconvergence", "exchange_rank_deficient");
				return {};
			}
			multipliers = qr.solve(-objective);
			direction -= transposed * multipliers;
		}
		if (!direction.allFinite() || !point.allFinite()) {
			budget.stop("nonconvergence", "exchange_nonfinite_iterate");
			return {};
		}
		if (direction.norm() <= tolerance) {
			auto remove = active.size();
			for (std::size_t j = 0; j < active.size(); ++j)
				if (multipliers[static_cast<Eigen::Index>(j)] < -tolerance &&
				    (remove == active.size() || active[j] < active[remove])) remove = j;
			if (remove == active.size())
				return point;
			active.erase(active.begin() + static_cast<std::ptrdiff_t>(remove));
			continue;
		}
		double step = std::numeric_limits<double>::infinity();
		Eigen::Index blocker = -1;
		for (Eigen::Index i = 0; i < rows; ++i) {
			if (std::ranges::find(active, i) != active.end())
				continue;
			auto const slope = finite.a.row(i).dot(direction);
			if (slope <= tolerance)
				continue;
			auto const distance = (finite.b[i] - finite.a.row(i).dot(point)) / slope;
			if (distance < step - tolerance) {
				step = distance;
				blocker = i;
			}
		}
		if (blocker < 0 || step < -tolerance || active.size() >= static_cast<std::size_t>(n)) {
			budget.stop("nonconvergence", "exchange_numerical_breakdown");
			return {};
		}
		point += std::max(0.0, step) * direction;
		active.push_back(blocker);
	}
}

template <Method Selected, typename Target>
auto solve(Request const& request, Target const& target) -> Construction {
	auto output = Construction{};
	output.constrained.emplace();
	output.target_evaluations = 0;
	output.target_point_evaluations = 0;
	output.target_interval_evaluations = 0;
	output.target_dual_evaluations = 0;
	output.charged_work = 0;
	auto budget = Budget{request, output};
	try {
		auto const& controls = request.constructor_parameters;
		auto index_storage = std::array<int, 129>{};
		std::size_t index_count{};
		for (int j = 0; j <= request.degree; ++j)
			if (request.parity == "unrestricted" || (j % 2 == 0) == (request.parity == "even")) index_storage[index_count++] = j;
		auto const indices = std::span<int const>{index_storage}.first(index_count);
		auto const dimension = indices.size() + 1;
		auto const initial_nodes = controls.sampling_nodes == 0 ? 17 : controls.sampling_nodes;
		auto const pieces = request.fitting_set.size() + 1;
		auto const maximum_samples = multiply(pieces, add(initial_nodes, request.max_iterations));
		auto const coefficient_bytes = multiply(static_cast<std::size_t>(request.degree + 1), sizeof(double));
		// This model counts live scalar payload, not allocator metadata or RSS.
		budget.retained_bytes = add(multiply(maximum_samples, sizeof(Sample)),
		                            multiply(controls.retain_candidate_on_failure ? 3 : 2, coefficient_bytes));
		budget.retained_bytes = add(budget.retained_bytes,
		    add(multiply(indices.size(), sizeof(int)), multiply(4 * sizeof(double), pieces)));
		if (!budget.admit(budget.retained_bytes)) return output;
		auto samples = std::vector<Sample>{};
		samples.reserve(maximum_samples);
		auto append = [&](Sample sample) -> bool {
			if (!budget.charge(samples.size())) return false;
			if (std::ranges::none_of(samples, [&](auto const& old) {
				return old.y == sample.y && old.fitting == sample.fitting;
			})) samples.push_back(sample);
			return true;
		};
		auto scaled_target = [&](double physical_point) {
			++*output.target_evaluations;
			++*output.target_point_evaluations;
			return request.output_scale * target(physical_point);
		};
		// Evaluate fitting targets at their declared physical nodes. Rebuilding
		// a physical singleton from its rounded standard coordinate can erase
		// an isolated target or change a discontinuous endpoint's value.
		for (std::size_t piece = 0; piece < pieces; ++piece) {
			auto const fitting = piece < request.fitting_set.size();
			auto const lo = fitting ? request.fitting_set[piece][0] : -1;
			auto const hi = fitting ? request.fitting_set[piece][1] : 1;
			auto const count = lo == hi ? std::size_t{1} : initial_nodes;
			for (std::size_t j = 0; j < count; ++j) {
				if (!budget.charge(static_cast<std::size_t>(request.degree + 2))) return output;
				auto const point = node(lo, hi, j, count);
				auto const y = fitting
				                   ? (point - request.target_parameters.map_center) /
				                         request.target_parameters.map_radius
				                   : point;
				auto const value = fitting ? scaled_target(point) : 0;
				if (!std::isfinite(value)) { budget.stop("invalid_request", "nonfinite_target"); return output; }
				if (!append({y, value, fitting})) return output;
			}
		}
		for (std::size_t outer = 0; outer < request.max_iterations; ++outer) {
			auto const rows = 2 * samples.size() + 1;
			auto const model_scalars = multiply(rows, dimension + 1);
			auto const solver_scalars = Selected == Method::simplex
			    ? multiply(rows + 1, 2 * (dimension - 1) + rows + 2)
			    : multiply(16, multiply(dimension, dimension));
			auto const scalars = add(add(model_scalars, solver_scalars), add(multiply(12, dimension), multiply(4, rows)));
			if (!budget.admit(add(budget.retained_bytes, multiply(scalars, sizeof(double)))) ||
			    !budget.charge(multiply(rows, static_cast<std::size_t>(request.degree + 2)))) return output;
			auto const finite = model(samples, indices, request.degree, *controls.global_bound);
			output.constrained->constraint_rows = rows;
			++output.constrained->outer_iterations;
			auto solved = [&] {
				if constexpr (Selected == Method::simplex) return simplex(finite, budget);
				else return exchange(finite, budget);
			}();
			if (!solved) return output;
			auto const residual = std::max(0.0, (finite.a * *solved - finite.b).maxCoeff());
			if (!solved->allFinite() || !std::isfinite(residual) ||
			    residual > 32 * controls.optimizer_tolerance * (1 + finite.initial_error)) {
				budget.stop("nonconvergence", "finite_primal_residual"); return output;
			}
			auto candidate = std::vector<double>(static_cast<std::size_t>(request.degree + 1), 0);
			for (std::size_t k = 0; k < indices.size(); ++k)
				candidate[static_cast<std::size_t>(indices[k])] = (*solved)[static_cast<Eigen::Index>(k)];
			auto const objective = (*solved)[static_cast<Eigen::Index>(indices.size())];
			auto objective_text = scalar_text(objective);
			auto residual_text = scalar_text(residual);
			if (controls.retain_candidate_on_failure) {
				output.coefficients = std::move(candidate);
				output.output_owned_bytes = coefficient_bytes;
			}
			output.constrained->finite_objective = std::move(objective_text);
			output.constrained->primal_residual = std::move(residual_text);
			// These observations must never be inherited from a different candidate
			// if the following separation pass stops partway through its budget.
			output.constrained->sampled_fitting_error.reset();
			output.constrained->sampled_global_max.reset();
			auto const& evaluated = controls.retain_candidate_on_failure ? output.coefficients : candidate;
			double fitting_max{}, global_max{};
			bool violated{};
			for (std::size_t piece = 0; piece < pieces; ++piece) {
				auto const fitting = piece < request.fitting_set.size();
				auto const lo = fitting ? request.fitting_set[piece][0] : -1;
				auto const hi = fitting ? request.fitting_set[piece][1] : 1;
				auto const count = lo == hi ? std::size_t{1} : controls.separation_nodes;
				auto witness = Sample{};
				double maximum = -1;
				for (std::size_t j = 0; j < count; ++j) {
					if (!budget.charge(static_cast<std::size_t>(request.degree + 2))) return output;
					auto const point = node(lo, hi, j, count);
					auto const y = fitting
					                   ? (point - request.target_parameters.map_center) /
					                         request.target_parameters.map_radius
					                   : point;
					auto const value = fitting ? scaled_target(point) : 0;
					auto const error = std::abs(evaluate(evaluated, y) - value);
					++output.constrained->separation_evaluations;
					if (!std::isfinite(error)) { budget.stop("nonconvergence", "nonfinite_separation"); return output; }
					if (error > maximum) { maximum = error; witness = {y, value, fitting}; }
				}
				if (fitting) fitting_max = std::max(fitting_max, maximum);
				else global_max = maximum;
				auto const allowed = fitting ? objective : *controls.global_bound;
				if (maximum > allowed + controls.optimizer_tolerance * (1 + std::abs(allowed))) {
					violated = true;
					if (!append(witness)) return output;
				}
			}
			output.constrained->sampled_fitting_error = scalar_text(fitting_max);
			output.constrained->sampled_global_max = scalar_text(global_max);
			if (!violated) {
				if (!controls.retain_candidate_on_failure) output.coefficients = std::move(candidate);
				output.output_owned_bytes = coefficient_bytes;
				output.optimizer_termination = "separation_grid_stationary";
				return output;
			}
			// A cold restart restores finite feasibility after inserting constraints.
			// The completed old candidate is retained only when explicitly requested.
		}
		budget.stop("nonconvergence", "constraint_generation_iteration_limit",
		            Resource{"outer_iterations", add(request.max_iterations, 1), request.max_iterations});
		return output;
	} catch (std::bad_alloc const&) {
		budget.stop("allocation_failure", "allocation_failure");
		return output;
	} catch (std::length_error const&) {
		budget.stop("allocation_failure", "allocation_failure");
		return output;
	}
}
}  // namespace test::approximation_bench::constrained
