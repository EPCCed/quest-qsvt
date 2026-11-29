#pragma once

#include "detail/chebyshev_interpolation.hpp"
#include "qsp_approximation_search.hpp"

#include <bit>
#include <numeric>

namespace qsp_tools::approximation {

/** Chebyshev nodes for an explicitly selected FFT interpolation strategy. */
enum class InterpolationGrid : std::uint8_t { extrema, roots };

/** Numerical resolution policy and producer-only resource limits. */
template <critical_point::interval_real Real>
struct InterpolationOptions final {
	/** Relative suffix threshold; never a fitting-error bound. */
	Real coefficient_tolerance{Real{1e-12}};
	/** Zero a resolved coefficient suffix; retain degree+1 stored entries. */
	bool chop{};
	/** Prepaid producer tariff, independent of common validation/search work. */
	std::size_t max_work{std::size_t{1} << 50U};
	/** Modelled producer payload; excludes common immutable result ownership. */
	std::size_t max_workspace_bytes{std::size_t{1} << 30U};
};

/** @cond INTERNAL */
namespace detail {
template <InterpolationGrid grid, critical_point::interval_real Real>
class InterpolationSession final {
 public:
	using real_type = Real;
	static constexpr std::string_view name = grid == InterpolationGrid::extrema
	                                             ? "interpolation_extrema_fft"
	                                             : "interpolation_roots_fft";
	explicit InterpolationSession(InterpolationOptions<Real> options)
			: options_{options} {}

	[[nodiscard]] auto supports(FixedDegreeRequest<Real> const& request) const
			-> bool {
		auto rounding = qsp_tools::remez::detail::NearestRoundingGuard::create();
		if (!rounding)
			return false;
		auto const& map = request.domain_map();
		auto const& domain = map.domain();
		auto const fitting = request.fitting_set();
		auto const supported =
				std::isfinite(options_.coefficient_tolerance) &&
				options_.coefficient_tolerance >= Real{} &&
				options_.coefficient_tolerance < Real{1} && fitting.size() == 1 &&
				fitting[0].lower_unchecked() == domain.lower_unchecked() &&
				fitting[0].upper_unchecked() == domain.upper_unchecked() &&
				std::fma(Real{-1}, map.scale(), map.center()) ==
						domain.lower_unchecked() &&
				std::fma(Real{1}, map.scale(), map.center()) ==
						domain.upper_unchecked();
		return rounding->restore().has_value() && supported;
	}

	[[nodiscard]] auto resource_plan(FixedDegreeRequest<Real> const& request,
	                                 int degree) const
			-> std::expected<ConstructionResources, Failure> {
		if (!supports(request) || degree < 0)
			return std::unexpected(Failure{.code = FailureCode::unsupported_request});
		using Size = qsp_tools::remez::detail::ResourceSize;
		auto const n = static_cast<std::size_t>(degree) + 1U;
		auto const length = degree == 0 ? std::size_t{1}
		                    : grid == InterpolationGrid::extrema
		                        ? std::size_t{2} * (n - 1U)
		                    : n % 2U ? std::size_t{2} * n
		                             : n;
		if (length > static_cast<std::size_t>(std::numeric_limits<int>::max()))
			return std::unexpected(Failure{.code = FailureCode::resource_overflow});
		auto const old = static_cast<std::size_t>(samples_.size());
		// Transactional old/new samples, result, extension, full FFT output,
		// and DCT-II weights. Eigen vectors have exact-sized allocations here.
		// Backend plans/workspace and allocator bookkeeping remain unavailable.
		auto const arrays =
				(Size{old} + Size{2} * n + length) * sizeof(Real) +
				(Size{length} + (grid == InterpolationGrid::roots ? n : 0U)) *
						sizeof(std::complex<Real>);
		auto const bytes =
				arrays + sizeof(InterpolationSession) +
				Size{4} * sizeof(Eigen::VectorX<Real>) +
				Size{2} * sizeof(Eigen::VectorX<std::complex<Real>>) +
				sizeof(NumericalConstruction<Real>) +
				sizeof(
						decltype(qsp_tools::remez::detail::NearestRoundingGuard::create()));
		// Fixed-arity sampling/indexing, scaling/parity/envelope visits and a
		// declared 8 L ceil(log2 L) FFT tariff, not a wall-time bound.
		auto const work =
				Size{24} * n +
				Size{8} * length *
						static_cast<std::size_t>(std::bit_width(length - 1U));
		if (!bytes.value || !work.value)
			return std::unexpected(Failure{.code = FailureCode::resource_overflow});
		if (*work.value > options_.max_work)
			return std::unexpected(search_resource_failure(
					Resource::logical_work, *work.value, options_.max_work));
		if (*bytes.value > options_.max_workspace_bytes)
			return std::unexpected(search_resource_failure(
					Resource::modeled_bytes, *bytes.value, options_.max_workspace_bytes));
		return ConstructionResources{*work.value, *bytes.value};
	}

	[[nodiscard]] auto reused_index(std::size_t j, std::size_t degree) const
			-> std::optional<Eigen::Index> {
		if (degree_ < 0)
			return std::nullopt;
		auto const previous = static_cast<std::size_t>(degree_);
		if constexpr (grid == InterpolationGrid::extrema) {
			if (degree == 0)
				return previous == 0        ? std::optional<Eigen::Index>{0}
				       : previous % 2U == 0 ? std::optional<Eigen::Index>{previous / 2U}
				                            : std::nullopt;
			if (previous == 0)
				return 2U * j == degree ? std::optional<Eigen::Index>{0} : std::nullopt;
			auto const divisor = std::gcd(previous, degree);
			if (j % (degree / divisor) != 0)
				return std::nullopt;
			return static_cast<Eigen::Index>((j / (degree / divisor)) *
			                                 (previous / divisor));
		} else {
			// (2j+1)/(d+1) == (2k+1)/(p+1), with cancellation before
			// multiplication. These reduced odd-angle identities include midpoint
			// reuse.
			auto const n = degree + 1U;
			auto const p = previous + 1U;
			auto const divisor = std::gcd(n, p);
			auto const odd = 2U * j + 1U;
			if (odd % (n / divisor) != 0)
				return std::nullopt;
			auto const q = (odd / (n / divisor)) * (p / divisor);
			if (q % 2U == 0)
				return std::nullopt;
			return static_cast<Eigen::Index>((q - 1U) / 2U);
		}
	}

	template <typename Executor, typename Function>
	[[nodiscard]] auto construct_candidate(
			Executor const&,
			Function const& function,
			FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		auto rounding = qsp_tools::remez::detail::NearestRoundingGuard::create();
		if (!rounding)
			return std::unexpected(Failure{.code = FailureCode::construction_failure,
			                               .remez_cause = rounding.error()});
		auto plan = resource_plan(request, request.degree());
		if (!plan)
			return std::unexpected(plan.error());
		auto const degree = static_cast<std::size_t>(request.degree());
		auto const n = degree + 1U;
		auto next = Eigen::VectorX<Real>{static_cast<Eigen::Index>(n)};
		for (std::size_t j = 0; j < n; ++j) {
			if (auto old = reused_index(j, degree)) {
				next[static_cast<Eigen::Index>(j)] = samples_[*old];
				continue;
			}
			// Degree zero samples the midpoint. Exact endpoints/midpoint prevent
			// libm cosine roundoff from changing those requested node identities.
			auto const angle =
					grid == InterpolationGrid::extrema
			        ? (degree == 0 ? Real{0.5}
			                       : static_cast<Real>(j) / static_cast<Real>(degree))
			        : (static_cast<Real>(j) + Real{0.5}) / static_cast<Real>(n);
			auto const standard = angle == Real{}    ? Real{1}
			                      : angle == Real{1} ? Real{-1}
			                      : angle == Real{0.5}
			                          ? Real{}
			                          : std::cos(std::numbers::pi_v<Real> * angle);
			auto const point = std::fma(standard, request.domain_map().scale(),
			                            request.domain_map().center());
			auto const value = static_cast<Real>(std::invoke(function, point));
			if (!std::isfinite(value))
				return std::unexpected(
						Failure{.code = FailureCode::construction_failure});
			next[static_cast<Eigen::Index>(j)] = value;
		}
		auto transformed = qsp_tools::detail::interpolation::coefficients(
				next, grid == InterpolationGrid::extrema);
		if (!transformed)
			return std::unexpected(Failure{.code = FailureCode::resource_overflow});
		auto& result = *transformed;
		auto const parity = request.options().parity;
		for (Eigen::Index k = 0; k < result.size(); ++k)
			if ((parity == ParityRequirement::even && k % 2 != 0) ||
			    (parity == ParityRequirement::odd && k % 2 == 0))
				result[k] = Real{};
		if (!result.allFinite())
			return std::unexpected(Failure{.code = FailureCode::invalid_output});
		// A deliberately simple relative suffix envelope, not standardChop.
		// Its noise threshold is an observation; it never relaxes target accuracy.
		auto const norm = result.cwiseAbs().maxCoeff();
		auto const noise_threshold =
				std::max(options_.coefficient_tolerance,
				         Real{8} * std::numeric_limits<Real>::epsilon()) *
				norm;
		auto resolution_cutoff = n;
		for (std::size_t k = n; k > 1U; --k) {
			auto const value = std::abs(result[static_cast<Eigen::Index>(k - 1U)]);
			if (value > noise_threshold)
				break;
			resolution_cutoff = k - 1U;
		}
		auto const coefficient_resolution =
				n >= 5U && resolution_cutoff <= n - std::max(std::size_t{2}, n / 4U);
		if (options_.chop && coefficient_resolution)
			result.tail(static_cast<Eigen::Index>(n - resolution_cutoff)).setZero();
		if (auto restored = rounding->restore(); !restored)
			return std::unexpected(Failure{.code = FailureCode::construction_failure,
			                               .remez_cause = restored.error()});
		// swap is nonallocating; the old samples die with next after commit.
		samples_.swap(next);
		degree_ = request.degree();
		return NumericalConstruction<Real>{.coefficients = std::move(result)};
	}

	template <typename Executor, typename Function>
	[[nodiscard]] auto operator()(Executor const& executor,
	                              Function const& function,
	                              FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		return construct_candidate(executor, function, request);
	}

 private:
	InterpolationOptions<Real> options_;
	mutable Eigen::VectorX<Real> samples_;
	mutable int degree_{-1};
};
}  // namespace detail
/** @endcond */

/**
 * Explicit FFT Chebyshev interpolation for float, double and long double.
 * The point callable must represent one stable function on the complete
 * physical domain. Coefficients are ascending, with an unhalved constant;
 * degree zero samples the midpoint. Requested parity projects coefficients.
 * Fixed success establishes no fitting-error bound or contractivity evidence.
 *
 * Both executor choices use the same ordered sampling/FFT arithmetic under
 * nearest rounding, restoring the caller mode. Each fixed invocation or tuple
 * search stage owns fresh sample storage; only that search stage reuses nodes.
 * Work/payload limits are producer-only; shared result/search limits remain
 * additional. Opaque FFT scratch, allocators and callable memory are excluded.
 */
template <InterpolationGrid grid, critical_point::interval_real Real = double>
	requires(grid == InterpolationGrid::extrema ||
	         grid == InterpolationGrid::roots)
struct FftChebyshev final {
	using real_type = Real;
	static constexpr std::string_view name =
			detail::InterpolationSession<grid, Real>::name;
	InterpolationOptions<Real> options{};

	/** Test the complete-interval and representable endpoint contract. */
	[[nodiscard]] auto supports(FixedDegreeRequest<Real> const& request) const
			-> bool {
		return make_session().supports(request);
	}

	/** Plan an initial grid; the search's private session includes reused
	 * samples. */
	[[nodiscard]] auto resource_plan(FixedDegreeRequest<Real> const& request,
	                                 int degree) const
			-> std::expected<ConstructionResources, Failure> {
		return make_session().resource_plan(request, degree);
	}

	/** Construct from the already scaled target supplied by approximate(). */
	template <typename Executor, typename Function>
		requires hpx::traits::is_two_way_executor_v<Executor> &&
		         PointFunction<Function, Real>
	[[nodiscard]] auto construct_candidate(
			Executor const& executor,
			Function const& target,
			FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		return make_session().construct_candidate(executor, target, request);
	}

	template <typename Executor, typename Function>
		requires hpx::traits::is_two_way_executor_v<Executor> &&
		         PointFunction<Function, Real>
	[[nodiscard]] auto operator()(Executor const& executor,
	                              Function const& target,
	                              FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		return construct_candidate(executor, target, request);
	}

	/** @cond INTERNAL */
	[[nodiscard]] auto make_session() const
			-> detail::InterpolationSession<grid, Real> {
		return detail::InterpolationSession<grid, Real>{options};
	}
	/** @endcond */
};

}  // namespace qsp_tools::approximation
