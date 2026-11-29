#pragma once

#include "qsp_approximation_search.hpp"
#include "qsp_utils_export.hpp"

#include <numbers>
#include <numeric>

namespace qsp_tools::approximation {

/** Bounded numerical exchange controls and producer-only resource limits. */
template <critical_point::interval_real Real>
struct BarycentricRemezOptions final {
	/** Absolute residual spread for numerical stopping, not fitting accuracy. */
	Real optimizer_tolerance{Real{1e-12}};
	/** Maximum observed change from barycentric trial to stored polynomial. */
	Real conversion_tolerance{Real{1e-10}};
	Real max_evaluation_condition{Real{1e12}};
	std::size_t max_iterations{64};
	/** Closed grid used to locate numerical residual extrema. */
	std::size_t sampling_nodes{1025};
	std::size_t refinement_steps{64};
	/** Optional ordered degree+2 references in the standard interval [-1,1]. */
	std::vector<Real> initial_references;
	std::size_t max_work{std::size_t{1} << 50U};
	std::size_t max_workspace_bytes{std::size_t{1} << 30U};
};

/** @cond INTERNAL */
namespace detail::barycentric {
template <typename Real>
struct Sum final {
	Real total{}, correction{};
	auto add(Real value) -> void {
		auto const next = total + value;
		correction += std::abs(total) >= std::abs(value)
		                  ? (total - next) + value
		                  : (value - next) + total;
		total = next;
	}
	[[nodiscard]] auto value() const -> Real { return total + correction; }
};

template <typename Real>
struct Trial final {
	std::vector<Real> nodes, log_weights, weights, ordinates;
	Real level{};
};

template <typename Real>
[[nodiscard]] QSP_UTILS_EXPORT auto valid_references(
		std::span<Real const> nodes) -> bool;

template <typename Real>
[[nodiscard]] QSP_UTILS_EXPORT auto level(std::vector<Real> nodes,
                                          std::span<Real const> values)
		-> std::expected<Trial<Real>, Failure>;

// Rounded weights describe a rational trial. Only converted coefficients
// define the returned polynomial; subsequent observations use those values.
template <typename Real>
[[nodiscard]] QSP_UTILS_EXPORT auto evaluate(Trial<Real> const& trial,
                                             Real point,
                                             Real limit)
		-> std::expected<Real, Failure>;

template <typename Real>
[[nodiscard]] QSP_UTILS_EXPORT auto convert(Trial<Real> const& trial,
                                            Real limit)
		-> std::expected<Eigen::VectorX<Real>, Failure>;

template <typename Real>
struct Sample final {
	Real point{}, error{};
};

template <typename Real>
[[nodiscard]] QSP_UTILS_EXPORT auto exchange(
		std::vector<Sample<Real>> candidates,
		std::size_t required,
		Real minimum_magnitude) -> std::vector<Real>;
}  // namespace detail::barycentric
/** @endcond */

/**
 * Explicit unweighted numerical Remez on one complete real interval.
 * Requested parity and disconnected/subinterval fitting sets are unsupported.
 * Log-scaled barycentric weights and DCT-II produce ascending Chebyshev
 * coefficients. A finite grid and bounded golden refinement observe residual
 * extrema of the stored polynomial. Numerical convergence is neither a
 * uniform fitting bound nor a minimax proof; target admission remains separate.
 * Both executors run the same ordered numerical leaf under nearest rounding.
 */
template <critical_point::interval_real Real = double>
struct BarycentricRemez final {
	using real_type = Real;
	static constexpr std::string_view name = "barycentric_remez";
	BarycentricRemezOptions<Real> options{};

	/** Admit only endpoints reproduced by the stored affine map. */
	[[nodiscard]] static auto supports(FixedDegreeRequest<Real> const& request) noexcept -> bool {
		if (!CertifiedRemez<Real>::supports(request))
			return false;
		auto rounding = remez::detail::NearestRoundingGuard::create();
		if (!rounding)
			return false;
		auto const& map = request.domain_map();
		auto const& domain = map.domain();
		auto const supported =
		    std::fma(Real{-1}, map.scale(), map.center()) == domain.lower_unchecked() &&
		    std::fma(Real{1}, map.scale(), map.center()) == domain.upper_unchecked();
		return rounding->restore().has_value() && supported;
	}

	/** Conservative prepaid work and explicit live producer payload. Allocator,
	 * executor, callable storage and common result/search ownership are excluded.
	 */
	[[nodiscard]] auto resource_plan(FixedDegreeRequest<Real> const& request, int degree) const
			-> std::expected<ConstructionResources, Failure> {
		if (!supports(request))
			return std::unexpected(Failure{.code = FailureCode::unsupported_request});
		if (degree < 0 || degree == std::numeric_limits<int>::max() ||
		    !std::isfinite(options.optimizer_tolerance) || !(options.optimizer_tolerance > Real{}) ||
		    !std::isfinite(options.conversion_tolerance) || !(options.conversion_tolerance > Real{}) ||
		    !std::isfinite(options.max_evaluation_condition) || options.max_evaluation_condition < Real{1} ||
		    options.max_iterations == 0 || options.refinement_steps == 0)
			return std::unexpected(Failure{.code = FailureCode::invalid_request});
		auto const references = static_cast<std::size_t>(degree) + 2U;
		if (!options.initial_references.empty() &&
		    (options.initial_references.size() != references ||
		     !detail::barycentric::valid_references<Real>(options.initial_references)))
			return std::unexpected(Failure{.code = FailureCode::invalid_request});
		if (options.sampling_nodes < std::max(std::size_t{3}, references))
			return std::unexpected(Failure{.code = FailureCode::nonconvergence});
		using Size = remez::detail::ResourceSize;
		auto const n = Size{references}, g = Size{options.sampling_nodes};
		auto const candidates = g + n + 3U;
		auto const samples = g * (Size{options.refinement_steps} + 4U) + n + 4U;
		auto const work = Size{options.max_iterations} *
		    (Size{8} * n * n + samples * (Size{8} * n + 16U) +
		     Size{2} * candidates * candidates + Size{8} * candidates * n);
		auto const bytes = Size{32} * n * sizeof(Real) +
		    (Size{4} * g + Size{4} * n + 16U) * sizeof(detail::barycentric::Sample<Real>) +
		    Size{32} * sizeof(std::vector<Real>) + Size{4} * sizeof(Eigen::VectorX<Real>) +
		    Size{2} * sizeof(NumericalConstruction<Real>) +
		    sizeof(std::optional<NumericalConstruction<Real>>);
		if (!work.value || !bytes.value)
			return std::unexpected(Failure{.code = FailureCode::resource_overflow});
		if (*work.value > options.max_work)
			return std::unexpected(detail::search_resource_failure(
			    Resource::logical_work, *work.value, options.max_work));
		if (*bytes.value > options.max_workspace_bytes)
			return std::unexpected(detail::search_resource_failure(
			    Resource::modeled_bytes, *bytes.value, options.max_workspace_bytes));
		return ConstructionResources{*work.value, *bytes.value};
	}

	template <typename Executor, typename Function>
		requires hpx::traits::is_two_way_executor_v<Executor> && PointFunction<Function, Real>
	[[nodiscard]] auto construct_candidate(Executor const& executor, Function const& target,
	                                      FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		auto plan = resource_plan(request, request.degree());
		if (!plan)
			return std::unexpected(plan.error());
		return hpx::dataflow(executor, [&] { return construct(target, request); }).get();
	}

	template <typename Executor, typename Function>
		requires hpx::traits::is_two_way_executor_v<Executor> && PointFunction<Function, Real>
	[[nodiscard]] auto operator()(Executor const& executor, Function const& target,
	                             FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		return construct_candidate(executor, target, request);
	}

 private:
	template <typename Function>
	[[nodiscard]] auto construct(Function const& target, FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		auto rounding = remez::detail::NearestRoundingGuard::create();
		if (!rounding)
			return std::unexpected(Failure{.code = FailureCode::construction_failure,
			                               .remez_cause = rounding.error()});
		auto result = construct_nearest(target, request);
		if (auto restored = rounding->restore(); !restored)
			return std::unexpected(Failure{.code = FailureCode::construction_failure,
			                               .remez_cause = restored.error()});
		return result;
	}

	template <typename Function>
	[[nodiscard]] auto construct_nearest(Function const& function, FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		namespace bary = detail::barycentric;
		auto completed = std::optional<NumericalConstruction<Real>>{};
		auto fail = [&](Failure failure) -> std::expected<NumericalConstruction<Real>, Failure> {
			if (!completed)
				return std::unexpected(std::move(failure));
			completed->completion_failure = std::move(failure);
			return std::move(*completed);
		};
		try {
		auto const references = static_cast<std::size_t>(request.degree()) + 2U;
		auto nodes = options.initial_references;
		if (nodes.empty()) {
			nodes.resize(references);
			for (std::size_t i = 0; i < references; ++i)
				nodes[i] = i == 0 ? Real{-1} : i + 1U == references ? Real{1} :
				    -std::cos(std::numbers::pi_v<Real> * static_cast<Real>(i) /
				              static_cast<Real>(references - 1U));
		}
		if (!bary::valid_references<Real>(nodes))
			return fail(Failure{.code = FailureCode::invalid_request});
		auto target = [&](Real point) {
			auto const physical = std::lerp(request.domain_map().domain().lower_unchecked(),
			    request.domain_map().domain().upper_unchecked(), (point + Real{1}) / Real{2});
			return static_cast<Real>(std::invoke(function, physical));
		};
		auto previous_level = Real{};
		for (std::size_t iteration = 0; iteration < options.max_iterations; ++iteration) {
			auto values = std::vector<Real>(references);
			std::ranges::transform(nodes, values.begin(), target);
			auto trial = bary::level<Real>(std::move(nodes), values);
			if (!trial)
				return fail(trial.error());
			if (std::abs(trial->level) + options.optimizer_tolerance < previous_level)
				return fail(Failure{.code = FailureCode::nonconvergence});
			auto converted = bary::convert(*trial, options.max_evaluation_condition);
			if (!converted)
				return fail(converted.error());
			auto fitting_error = Real{}, conversion_error = Real{};
			auto observations = std::size_t{};
			auto strongest = bary::Sample<Real>{};
			auto sample = [&](Real point) -> std::expected<bary::Sample<Real>, Failure> {
				auto trial_value = bary::evaluate(*trial, point, options.max_evaluation_condition);
				if (!trial_value)
					return std::unexpected(trial_value.error());
				auto const stored = chebyshev::evaluate_chebyshev(*converted, point);
				auto const error = target(point) - stored;
				auto const change = std::abs(stored - *trial_value);
				if (!std::isfinite(stored) || !std::isfinite(error) || !std::isfinite(change))
					return std::unexpected(Failure{.code = FailureCode::construction_failure});
				fitting_error = std::max(fitting_error, std::abs(error));
				conversion_error = std::max(conversion_error, change);
				++observations;
				if (std::abs(error) > std::abs(strongest.error))
					strongest = {point, error};
				return bary::Sample<Real>{point, error};
			};
			auto grid = std::vector<bary::Sample<Real>>{};
			grid.reserve(options.sampling_nodes);
			for (std::size_t i = 0; i < options.sampling_nodes; ++i) {
				auto value = sample(Real{-1} + Real{2} * static_cast<Real>(i) /
				    static_cast<Real>(options.sampling_nodes - 1U));
				if (!value)
					return fail(value.error());
				grid.push_back(*value);
			}
			auto candidates = std::vector<bary::Sample<Real>>{};
			candidates.reserve(options.sampling_nodes + references + 3U);
			candidates.push_back(grid.front());
			candidates.push_back(grid.back());
			for (std::size_t i = 1; i + 1U < grid.size(); ++i) {
				if (std::abs(grid[i].error) < std::abs(grid[i - 1U].error) ||
				    std::abs(grid[i].error) < std::abs(grid[i + 1U].error) ||
				    (grid[i].error == grid[i - 1U].error && grid[i].error == grid[i + 1U].error))
					continue;
				auto lower = grid[i - 1U].point, upper = grid[i + 1U].point;
				auto best = grid[i];
				auto const ratio = (std::sqrt(Real{5}) - Real{1}) / Real{2};
				auto left = sample(upper - ratio * (upper - lower));
				auto right = sample(lower + ratio * (upper - lower));
				if (!left || !right)
					return fail(!left ? left.error() : right.error());
				for (std::size_t step = 0; step < options.refinement_steps; ++step) {
					if (std::abs(left->error) > std::abs(best.error)) best = *left;
					if (std::abs(right->error) > std::abs(best.error)) best = *right;
					if (upper - lower <= Real{8} * std::numeric_limits<Real>::epsilon()) break;
					if (std::abs(left->error) < std::abs(right->error)) {
						lower = left->point;
						left = right;
						right = sample(lower + ratio * (upper - lower));
						if (!right) return fail(right.error());
					} else {
						upper = right->point;
						right = left;
						left = sample(upper - ratio * (upper - lower));
						if (!left) return fail(left.error());
					}
				}
				candidates.push_back(best);
			}
			auto minimum = std::numeric_limits<Real>::infinity();
			auto alternating = true, previous_sign = false;
			for (std::size_t i = 0; i < references; ++i) {
				auto value = sample(trial->nodes[i]);
				if (!value)
					return fail(value.error());
				candidates.push_back(*value);
				auto const sign = std::signbit(value->error);
				alternating = alternating && value->error != Real{} && (i == 0 || sign != previous_sign);
				previous_sign = sign;
				minimum = std::min(minimum, std::abs(value->error));
			}
			candidates.push_back(strongest);
			if (conversion_error > options.conversion_tolerance)
				return fail(Failure{.code = FailureCode::construction_failure});
			// Commit only after both the actual-polynomial observations and
			// sampled conversion check finish. A later failure keeps this owner.
			completed = NumericalConstruction<Real>{.coefficients = std::move(*converted),
			    .sampled_maximum = SampledMaximum<Real>{fitting_error, observations},
			    .optimizer_stopping = OptimizerStopping<Real>{options.optimizer_tolerance, Real{}}};
			if (fitting_error <= options.optimizer_tolerance ||
			    (alternating && fitting_error - minimum <= options.optimizer_tolerance))
				return std::move(*completed);
			if (iteration + 1U == options.max_iterations)
				return fail(Failure{.code = FailureCode::nonconvergence});
			nodes = bary::exchange(std::move(candidates), references,
			    std::max(Real{}, std::abs(trial->level) - options.optimizer_tolerance));
			if (nodes.empty() && std::abs(trial->level) <= options.optimizer_tolerance &&
			    std::ranges::find(trial->nodes, strongest.point) == trial->nodes.end()) {
				nodes = trial->nodes;
				nodes.push_back(strongest.point);
				std::ranges::sort(nodes);
				if (nodes.back() == strongest.point) nodes.erase(nodes.begin());
				else nodes.pop_back();
			}
			if (nodes.empty() || nodes == trial->nodes)
				return fail(Failure{.code = FailureCode::nonconvergence});
			previous_level = std::abs(trial->level);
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
};

}  // namespace qsp_tools::approximation
