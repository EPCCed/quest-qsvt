#pragma once

#include "qsp_approximation_search.hpp"

#include <array>
#include <Eigen/QR>
#include <numbers>

namespace qsp_tools::approximation {

/** Explicit finite constrained optimizers; neither establishes a uniform bound.
 */
enum class ConstrainedMethod : std::uint8_t { simplex, active_set };

/** Numerical constrained-construction controls and producer-only budgets. */
struct ConstrainedOptions final {
	/** Bound on the stored polynomial, independent of target normalization. */
	double global_bound{0.9375};
	/** Absolute numerical optimizer/separation tolerance; not fitting accuracy.
	 */
	double optimizer_tolerance{1e-10};
	std::size_t sampling_nodes{17};
	std::size_t separation_nodes{1025};
	std::size_t max_separation_iterations{10};
	/** Cumulative across all finite models, including cold restarts. */
	std::size_t max_optimizer_iterations{4096};
	std::size_t max_work{std::size_t{1} << 40U};
	std::size_t max_workspace_bytes{std::size_t{1} << 30U};
};

/** @cond INTERNAL */
namespace detail::constrained {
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
	ConstrainedOptions const& options;
	std::size_t work{}, iterations{};
	std::optional<Failure> failure;
	auto stop(FailureCode code) -> bool {
		failure = Failure{.code = code};
		return false;
	}
	auto charge(std::size_t amount) -> bool {
		auto requested = remez::detail::checked_size_sum(work, amount);
		if (!requested)
			return stop(FailureCode::resource_overflow);
		if (*requested > options.max_work) {
			failure = search_resource_failure(Resource::logical_work, *requested,
			                                  options.max_work);
			return false;
		}
		work = *requested;
		return true;
	}
	auto iteration() -> bool {
		if (iterations == options.max_optimizer_iterations)
			return stop(FailureCode::nonconvergence);
		++iterations;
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
inline auto evaluate(Eigen::VectorXd const& coefficients, double y) -> double {
	double first{}, second{};
	for (Eigen::Index j = coefficients.size(); j-- > 1;) {
		auto const next = coefficients[j] + 2 * y * first - second;
		second = first;
		first = next;
	}
	return coefficients[0] + y * first - second;
}
inline auto node(double lo, double hi, std::size_t j, std::size_t count)
		-> double {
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
                  std::span<int const> indices,
                  int degree,
                  double beta) -> Model {
	auto const rows = static_cast<Eigen::Index>(2 * samples.size() + 1);
	auto const columns = static_cast<Eigen::Index>(indices.size() + 1);
	auto result = Model{Matrix::Zero(rows, columns), Vector::Zero(rows), 0};
	for (std::size_t i = 0; i < samples.size(); ++i) {
		auto const& sample = samples[i];
		auto const phi = basis(sample.y, degree);
		auto const row = static_cast<Eigen::Index>(2 * i);
		for (std::size_t k = 0; k < indices.size(); ++k) {
			result.a(row, static_cast<Eigen::Index>(k)) =
					phi[static_cast<std::size_t>(indices[k])];
			result.a(row + 1, static_cast<Eigen::Index>(k)) =
					-phi[static_cast<std::size_t>(indices[k])];
		}
		if (sample.fitting) {
			result.a(row, columns - 1) = result.a(row + 1, columns - 1) = -1;
			result.b[row] = sample.target;
			result.b[row + 1] = -sample.target;
			result.initial_error =
					std::max(result.initial_error, std::abs(sample.target));
		} else {
			result.b[row] = result.b[row + 1] = beta;
		}
	}
	result.a(rows - 1, columns - 1) = -1;
	return result;
}
inline auto simplex(Model const& finite, Budget& budget)
		-> std::optional<Vector> {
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
		tableau(i, columns - 1) =
				finite.b[i] - finite.a(i, coefficients) * finite.initial_error;
		tableau(i, variables + i) = 1;
		basic[static_cast<std::size_t>(i)] = variables + i;
	}
	tableau(rows, variables - 1) = -1;
	auto const tolerance = budget.options.optimizer_tolerance;
	while (true) {
		if (!budget.iteration() ||
		    !budget.charge(multiply(static_cast<std::size_t>(rows + 1),
		                            static_cast<std::size_t>(columns))))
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
			     (leaving < 0 || basic[static_cast<std::size_t>(i)] <
			                         basic[static_cast<std::size_t>(leaving)]))) {
				ratio = candidate;
				leaving = i;
			}
		}
		if (leaving < 0 || ratio < -tolerance) {
			budget.stop(FailureCode::nonconvergence);
			return {};
		}
		if (!budget.charge(
						multiply(2, multiply(static_cast<std::size_t>(rows + 1),
						                     static_cast<std::size_t>(columns)))))
			return {};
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
			budget.stop(FailureCode::nonconvergence);
			return {};
		}
	}
	auto values = Vector::Zero(variables).eval();
	for (Eigen::Index i = 0; i < rows; ++i)
		if (basic[static_cast<std::size_t>(i)] < variables)
			values[basic[static_cast<std::size_t>(i)]] = tableau(i, columns - 1);
	auto result = Vector(coefficients + 1);
	result.head(coefficients) =
			values.head(coefficients) - values.segment(coefficients, coefficients);
	result[coefficients] = finite.initial_error - values[variables - 1];
	return result;
}
inline auto exchange(Model const& finite, Budget& budget)
		-> std::optional<Vector> {
	auto const n = finite.a.cols(), rows = finite.a.rows();
	auto point = Vector::Zero(n).eval();
	point[n - 1] = finite.initial_error;
	auto objective = Vector::Zero(n).eval();
	objective[n - 1] = 1;
	auto active = std::vector<Eigen::Index>{};
	active.reserve(static_cast<std::size_t>(n));
	auto const tolerance = budget.options.optimizer_tolerance;
	auto const rank_threshold =
			64 * std::numeric_limits<double>::epsilon() * static_cast<double>(n);
	while (true) {
		if (!budget.iteration() ||
		    !budget.charge(
						add(multiply(16, multiply(static_cast<std::size_t>(n),
						                          multiply(static_cast<std::size_t>(n),
						                                   static_cast<std::size_t>(n)))),
						    multiply(4, multiply(static_cast<std::size_t>(rows),
						                         static_cast<std::size_t>(n))))))
			return {};
		auto direction = (-objective).eval();
		auto multipliers = Vector{};
		if (!active.empty()) {
			auto transposed =
					Eigen::MatrixXd(n, static_cast<Eigen::Index>(active.size()));
			for (std::size_t j = 0; j < active.size(); ++j)
				transposed.col(static_cast<Eigen::Index>(j)) =
						finite.a.row(active[j]).transpose();
			auto qr = Eigen::ColPivHouseholderQR<Eigen::MatrixXd>{transposed};
			qr.setThreshold(rank_threshold);
			if (qr.rank() != static_cast<Eigen::Index>(active.size())) {
				budget.stop(FailureCode::nonconvergence);
				return {};
			}
			multipliers = qr.solve(-objective);
			// A*P=Q*R: the first k columns of Q span the k independent
			// active normals. Project through Q rather than subtracting A times
			// ill-conditioned least-squares coefficients from the objective.
			// At full active rank the nullspace coordinates are exactly zero.
			auto coordinates = (qr.householderQ().adjoint() * direction).eval();
			coordinates.head(static_cast<Eigen::Index>(active.size())).setZero();
			direction = qr.householderQ() * coordinates;
		}
		if (!multipliers.allFinite() || !direction.allFinite() || !point.allFinite()) {
			budget.stop(FailureCode::nonconvergence);
			return {};
		}
		if (direction.norm() <= tolerance) {
			auto remove = active.size();
			for (std::size_t j = 0; j < active.size(); ++j)
				if (multipliers[static_cast<Eigen::Index>(j)] < -tolerance &&
				    (remove == active.size() || active[j] < active[remove]))
					remove = j;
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
		if (blocker < 0 || step < -tolerance ||
		    active.size() >= static_cast<std::size_t>(n)) {
			budget.stop(FailureCode::nonconvergence);
			return {};
		}
		point += std::max(0.0, step) * direction;
		active.push_back(blocker);
	}
}

template <ConstrainedMethod Method>
auto resources(FixedDegreeRequest<double> const& request,
               ConstrainedOptions const& options,
               int degree) -> std::expected<ConstructionResources, Failure> {
	using Size = remez::detail::ResourceSize;
	auto const parity = request.options().parity;
	auto const coefficients = static_cast<std::size_t>(degree) + 1U;
	auto const n =
			parity == ParityRequirement::unrestricted
	        ? coefficients + 1U
	        : (coefficients + (parity == ParityRequirement::even ? 1U : 0U)) /
	                  2U +
	              1U;
	auto const pieces = Size{request.fitting_set().size()} + 1U;
	auto const samples = pieces * (Size{options.sampling_nodes} +
	                               options.max_separation_iterations);
	auto const rows = samples * 2U + 1U;
	auto const columns = Size{2} * (n - 1U) + rows + 2U;
	auto const model_scalars = rows * (n + 1U);
	auto const solver_scalars = Method == ConstrainedMethod::simplex
	                                ? (rows + 1U) * columns
	                                : Size{16} * n * n;
	// Reserve every possible sample before production. The solver allowance
	// includes QR factors/permutations, projected coordinates and RHS
	// temporaries (within 16*n*n + 12*n scalars), or the full primal
	// simplex tableau. Old/new coefficient vectors coexist until publication.
	auto const payload = samples * sizeof(Sample) +
	                     (model_scalars + solver_scalars + Size{12} * n +
	                      rows * 4U + Size{3} * coefficients + Size{2} * 129U) *
	                         sizeof(double) +
	                     (rows + n + 129U) * sizeof(Eigen::Index);
	auto const descriptors =
			sizeof(ConstrainedOptions) + sizeof(Budget) + sizeof(Model) +
			8U * sizeof(Matrix) + 16U * sizeof(Vector) +
			8U * sizeof(std::vector<Sample>) + sizeof(NumericalConstruction<double>) +
			4U * sizeof(Failure) + 64U * sizeof(std::size_t);
	auto const bytes = payload + descriptors;
	auto const optimizer_work = Method == ConstrainedMethod::simplex
	                                ? Size{3} * (rows + 1U) * columns
	                                : Size{16} * n * n * n + rows * (4U * n);
	// Declared fixed-arity tariffs, including worst-case duplicate scans and
	// every permitted restart. Callable cost and allocator/runtime work are
	// outside this logical-work model.
	auto const initial_work =
			pieces * options.sampling_nodes *
			(Size{static_cast<std::size_t>(degree)} + 2U + samples);
	auto const pass_work = pieces * options.separation_nodes *
	                           (static_cast<std::size_t>(degree) + 2U) +
	                       pieces * samples +
	                       rows * (static_cast<std::size_t>(degree) + n + 3U) +
	                       Size{4} * n;
	auto const work = initial_work +
	                  pass_work * options.max_separation_iterations +
	                  optimizer_work * options.max_optimizer_iterations;
	if (!bytes.value || !work.value || !rows.value || !samples.value ||
	    *rows.value > static_cast<std::size_t>(std::numeric_limits<int>::max()))
		return std::unexpected(Failure{.code = FailureCode::resource_overflow});
	if (*work.value > options.max_work)
		return std::unexpected(search_resource_failure(
				Resource::logical_work, *work.value, options.max_work));
	if (*bytes.value > options.max_workspace_bytes)
		return std::unexpected(search_resource_failure(
				Resource::modeled_bytes, *bytes.value, options.max_workspace_bytes));
	return ConstructionResources{*work.value, *bytes.value};
}

template <ConstrainedMethod Method, typename Target>
auto solve(FixedDegreeRequest<double> const& request,
           ConstrainedOptions const& options,
           Target const& target)
		-> std::expected<NumericalConstruction<double>, Failure> {
	auto budget = Budget{options};
	auto output = NumericalConstruction<double>{};
	output.optimizer_stopping =
			OptimizerStopping<double>{options.optimizer_tolerance, 0};
	auto fail = [&](Failure failure)
			-> std::expected<NumericalConstruction<double>, Failure> {
		if (output.coefficients.size() == 0)
			return std::unexpected(std::move(failure));
		output.completion_failure = std::move(failure);
		return std::move(output);
	};
	try {
		auto index_storage = std::array<int, 129>{};
		std::size_t index_count{};
		auto const degree = request.degree();
		auto const parity = request.options().parity;
		for (int j = 0; j <= degree; ++j)
			if (parity == ParityRequirement::unrestricted ||
			    (j % 2 == 0) == (parity == ParityRequirement::even))
				index_storage[index_count++] = j;
		auto const indices = std::span<int const>{index_storage}.first(index_count);
		auto const fitting = request.fitting_set();
		auto const pieces = fitting.size() + 1U;
		// The caller admitted all products through resources() before allocation.
		auto const maximum_samples =
				pieces * (options.sampling_nodes + options.max_separation_iterations);
		auto samples = std::vector<Sample>{};
		samples.reserve(maximum_samples);
		auto append = [&](Sample sample) -> bool {
			if (!budget.charge(samples.size()))
				return false;
			if (std::ranges::none_of(samples, [&](auto const& old) {
						// Distinct physical points can round to the same basis
						// argument while supplying different fitting inequalities.
						return old.y == sample.y && old.fitting == sample.fitting &&
						       old.target == sample.target;
					}))
				samples.push_back(sample);
			return true;
		};
		// Evaluate targets at physical nodes before mapping basis arguments. In
		// particular, reconstructing a rounded singleton could erase its target.
		auto sample_at = [&](std::size_t piece, std::size_t j, std::size_t count) {
			auto const is_fitting = piece < fitting.size();
			auto const lo = is_fitting ? fitting[piece].lower_unchecked() : -1.0;
			auto const hi = is_fitting ? fitting[piece].upper_unchecked() : 1.0;
			auto const physical = node(lo, hi, j, count);
			return Sample{
					is_fitting ? request.domain_map().standard_argument(physical)
					           : physical,
					is_fitting ? static_cast<double>(std::invoke(target, physical)) : 0.0,
					is_fitting};
		};
		auto node_count = [&](std::size_t piece, std::size_t ordinary) {
			return piece < fitting.size() && fitting[piece].lower_unchecked() ==
			                                     fitting[piece].upper_unchecked()
								 ? std::size_t{1}
								 : ordinary;
		};
		for (std::size_t piece = 0; piece < pieces; ++piece) {
			auto const count = node_count(piece, options.sampling_nodes);
			for (std::size_t j = 0; j < count; ++j) {
				if (!budget.charge(static_cast<std::size_t>(degree) + 2U))
					return fail(*budget.failure);
				auto sample = sample_at(piece, j, count);
				if (!std::isfinite(sample.y) || !std::isfinite(sample.target))
					return fail(Failure{.code = FailureCode::construction_failure});
				if (!append(sample))
					return fail(*budget.failure);
			}
		}
		for (std::size_t outer = 0; outer < options.max_separation_iterations;
		     ++outer) {
			auto const rows = 2U * samples.size() + 1U;
			if (!budget.charge(rows * (static_cast<std::size_t>(degree) + 2U)))
				return fail(*budget.failure);
			auto const finite = model(samples, indices, degree, options.global_bound);
			auto solved = [&] {
				if constexpr (Method == ConstrainedMethod::simplex)
					return simplex(finite, budget);
				else
					return exchange(finite, budget);
			}();
			if (!solved)
				return fail(*budget.failure);
			auto const residual =
					std::max(0.0, (finite.a * *solved - finite.b).maxCoeff());
			if (!solved->allFinite() || !std::isfinite(residual) ||
			    residual >
			        32 * options.optimizer_tolerance * (1 + finite.initial_error))
				return fail(Failure{.code = FailureCode::nonconvergence});
			auto candidate = Eigen::VectorXd::Zero(degree + 1).eval();
			for (std::size_t k = 0; k < indices.size(); ++k)
				candidate[indices[k]] = (*solved)[static_cast<Eigen::Index>(k)];
			// Allocation finished before replacing the completed old owner. Neither
			// later failure publication nor coefficient transfer requires allocation.
			output.coefficients.swap(candidate);
			output.sampled_maximum.reset();
			auto const objective =
					(*solved)[static_cast<Eigen::Index>(indices.size())];
			double fitting_max{};
			std::size_t fitting_samples{};
			bool violated{};
			for (std::size_t piece = 0; piece < pieces; ++piece) {
				auto const is_fitting = piece < fitting.size();
				auto const count = node_count(piece, options.separation_nodes);
				auto witness = Sample{};
				double maximum = -1;
				for (std::size_t j = 0; j < count; ++j) {
					if (!budget.charge(static_cast<std::size_t>(degree) + 2U))
						return fail(*budget.failure);
					auto const sample = sample_at(piece, j, count);
					auto const error =
							std::abs(evaluate(output.coefficients, sample.y) - sample.target);
					if (!std::isfinite(error))
						return fail(Failure{.code = FailureCode::construction_failure});
					if (error > maximum) {
						maximum = error;
						witness = sample;
					}
				}
				if (is_fitting) {
					fitting_max = std::max(fitting_max, maximum);
					fitting_samples += count;
				}
				auto const allowed = is_fitting ? objective : options.global_bound;
				if (maximum >
				    allowed + options.optimizer_tolerance * (1 + std::abs(allowed))) {
					violated = true;
					if (!append(witness))
						return fail(*budget.failure);
				}
			}
			output.sampled_maximum =
					SampledMaximum<double>{fitting_max, fitting_samples};
			if (!violated)
				return std::move(output);
			// Cold restart after adding at most one witness from each fitting piece
			// and from the global bound domain. No implicit rescaling or retry.
		}
		return fail(Failure{.code = FailureCode::nonconvergence});
	} catch (std::bad_alloc const&) {
		return fail(Failure{.code = FailureCode::allocation_failure});
	} catch (std::length_error const&) {
		return fail(Failure{.code = FailureCode::allocation_failure});
	} catch (...) {
		return fail(Failure{.code = FailureCode::construction_failure});
	}
}
}  // namespace detail::constrained
/** @endcond */

/**
 * Explicit binary64 constrained minimax construction in a Chebyshev basis.
 * Supports degrees through 128 and physical fitting intervals or singletons.
 * A successful solve reports only finite separation-grid fitting observations;
 * it establishes neither uniform feasibility nor a minimax optimality bound.
 * The callable is already scaled by the shared approximation pipeline.
 * A complete polynomial surviving failed required numerical checks carries
 * completion_failure; the common fixed operation rejects it, while search or
 * function-to-synthesis may retain it under their explicit retention policy.
 *
 * Both executors run identical ordered numerical arithmetic under nearest
 * rounding, restoring the worker mode. Resource plans prepay all permitted
 * optimizer iterations/restarts and modeled scalar payload/descriptors.
 * Allocator metadata, unused capacity, runtime and callable memory are
 * excluded.
 */
template <ConstrainedMethod Method>
	requires(Method == ConstrainedMethod::simplex ||
	         Method == ConstrainedMethod::active_set)
struct ConstrainedMinimax final {
	using real_type = double;
	static constexpr std::string_view name = Method == ConstrainedMethod::simplex
	                                             ? "constrained_lp"
	                                             : "constrained_exchange";
	ConstrainedOptions options{};

	/** Check parity support; resource and control admission is separate. */
	[[nodiscard]] auto supports(
			FixedDegreeRequest<double> const& request) const noexcept -> bool {
		return request.degree() != 0 ||
		       request.options().parity != ParityRequirement::odd;
	}

	/** Admit worst-case producer work and payload before target evaluation. */
	[[nodiscard]] auto resource_plan(FixedDegreeRequest<double> const& request,
	                                 int degree) const
			-> std::expected<ConstructionResources, Failure> {
		if (degree < 0 || !std::isfinite(options.global_bound) ||
		    options.global_bound <= 0 || options.global_bound >= 1 ||
		    !std::isfinite(options.optimizer_tolerance) ||
		    options.optimizer_tolerance <= 0 || options.sampling_nodes < 2 ||
		    options.separation_nodes < 2 || options.max_optimizer_iterations == 0 ||
		    options.max_separation_iterations == 0)
			return std::unexpected(Failure{.code = FailureCode::invalid_request});
		if (degree == 0 && request.options().parity == ParityRequirement::odd)
			return std::unexpected(Failure{.code = FailureCode::unsupported_request});
		if (degree > 128)
			return std::unexpected(detail::search_resource_failure(
					Resource::degree, static_cast<std::size_t>(degree), 128));
		return detail::constrained::resources<Method>(request, options, degree);
	}

	template <typename Executor, typename Function>
		requires hpx::traits::is_two_way_executor_v<Executor>
	[[nodiscard]] auto construct_candidate(
			Executor const& executor,
			Function const& function,
			FixedDegreeRequest<double> const& request) const
			-> std::expected<NumericalConstruction<double>, Failure> {
		auto plan = resource_plan(request, request.degree());
		if (!plan)
			return std::unexpected(plan.error());
		return hpx::dataflow(
							 executor,
							 [&]() -> std::expected<NumericalConstruction<double>, Failure> {
								 auto rounding = remez::detail::NearestRoundingGuard::create();
								 if (!rounding)
									 return std::unexpected(
											 Failure{.code = FailureCode::construction_failure,
											         .remez_cause = rounding.error()});
								 auto result = detail::constrained::solve<Method>(
										 request, options, function);
								 if (auto restored = rounding->restore(); !restored)
									 return std::unexpected(
											 Failure{.code = FailureCode::construction_failure,
											         .remez_cause = restored.error()});
								 return result;
							 })
		    .get();
	}

	template <typename Executor, typename Function>
		requires hpx::traits::is_two_way_executor_v<Executor>
	[[nodiscard]] auto operator()(Executor const& executor,
	                              Function const& function,
	                              FixedDegreeRequest<double> const& request) const
			-> std::expected<NumericalConstruction<double>, Failure> {
		return construct_candidate(executor, function, request);
	}
};
}  // namespace qsp_tools::approximation
