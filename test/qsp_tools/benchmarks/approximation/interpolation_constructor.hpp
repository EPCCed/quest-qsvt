#pragma once

#include <qsp_approximation_search.hpp>
#include "interpolation_transform.hpp"

#include <bit>
#include <chrono>
#include <cstdint>
#include <numeric>

namespace test::approximation_bench::interpolation {
namespace app = qsp_tools::approximation;

class ProfileClock final {
 public:
	explicit ProfileClock(std::int64_t* destination) noexcept
			: destination_{destination},
				begin_{destination ? Clock::now() : Clock::time_point{}} {}
	~ProfileClock() noexcept {
		if (destination_)
			*destination_ += std::chrono::duration_cast<std::chrono::nanoseconds>(
													 Clock::now() - begin_)
			                     .count();
	}
	ProfileClock(ProfileClock const&) = delete;
	auto operator=(ProfileClock const&) -> ProfileClock& = delete;

 private:
	using Clock = std::chrono::steady_clock;
	std::int64_t* destination_;
	Clock::time_point begin_;
};

template <typename Real>
struct Statistics final {
	std::size_t target_calls{}, reused_samples{}, peak_sample_bytes{};
	std::size_t effective_degree{}, resolution_cutoff{};
	Real coefficient_tail_estimate{}, noise_threshold{};
	bool coefficient_resolution{};
	std::int64_t target_evaluation_ns{}, transform_ns{};
};

// One session belongs to one callable/request interpretation. A session is
// created by each top-level fixed/search invocation and never shared between
// invocations. Samples commit only after the entire new grid has succeeded.
template <typename Real>
struct Session final {
	Eigen::VectorX<Real> samples;
	int degree{-1};
	Statistics<Real> statistics;
};

template <Grid grid, qsp_tools::critical_point::interval_real Real>
struct Constructor final {
	using real_type = Real;
	static constexpr std::string_view name = grid == Grid::extrema
	                                             ? "interpolation_extrema_fft"
	                                             : "interpolation_roots_fft";
	Session<Real>& session;
	Real coefficient_tolerance{Real{1e-12}};
	bool chop{};
	bool profile{};

	[[nodiscard]] auto supports(
			app::FixedDegreeRequest<Real> const& request) const -> bool {
		auto rounding = qsp_tools::remez::detail::NearestRoundingGuard::create();
		if (!rounding)
			return false;
		auto const& map = request.domain_map();
		auto const& domain = map.domain();
		auto const fitting = request.fitting_set();
		auto const supported =
				std::isfinite(coefficient_tolerance) &&
				coefficient_tolerance >= Real{} && coefficient_tolerance < Real{1} &&
				fitting.size() == 1 &&
				fitting[0].lower_unchecked() == domain.lower_unchecked() &&
				fitting[0].upper_unchecked() == domain.upper_unchecked() &&
				std::fma(Real{-1}, map.scale(), map.center()) ==
						domain.lower_unchecked() &&
				std::fma(Real{1}, map.scale(), map.center()) ==
						domain.upper_unchecked();
		return rounding->restore().has_value() && supported;
	}

	[[nodiscard]] auto resource_plan(app::FixedDegreeRequest<Real> const& request,
	                                 int degree) const
			-> std::expected<app::ConstructionResources, app::Failure> {
		if (!supports(request) || degree < 0)
			return std::unexpected(
					app::Failure{.code = app::FailureCode::unsupported_request});
		using Size = qsp_tools::remez::detail::ResourceSize;
		auto const n = static_cast<std::size_t>(degree) + 1U;
		auto const length = degree == 0             ? std::size_t{1}
		                    : grid == Grid::extrema ? std::size_t{2} * (n - 1U)
		                    : n % 2U                ? std::size_t{2} * n
		                                            : n;
		if (length > static_cast<std::size_t>(std::numeric_limits<int>::max()))
			return std::unexpected(
					app::Failure{.code = app::FailureCode::resource_overflow});
		auto const old = static_cast<std::size_t>(session.samples.size());
		// Transactional old/new samples, result, extension, full FFT output,
		// and DCT-II weights. Eigen vectors have exact-sized allocations here.
		// Backend plans/workspace and allocator bookkeeping remain unavailable.
		auto const arrays = (Size{old} + Size{2} * n + length) * sizeof(Real) +
		                    (Size{length} + (grid == Grid::roots ? n : 0U)) *
		                        sizeof(std::complex<Real>);
		auto const bytes =
				arrays + sizeof(Session<Real>) + sizeof(Constructor) +
				Size{4} * sizeof(Eigen::VectorX<Real>) +
				Size{2} * sizeof(Eigen::VectorX<std::complex<Real>>) +
				sizeof(app::NumericalConstruction<Real>) + sizeof(ProfileClock) +
				sizeof(
						decltype(qsp_tools::remez::detail::NearestRoundingGuard::create()));
		// Fixed-arity sampling/indexing, scaling/parity/envelope visits and a
		// declared 8 L ceil(log2 L) FFT tariff, not a wall-time bound.
		auto const work =
				Size{24} * n + Size{8} * length * std::bit_width(length - 1U);
		if (!bytes.value || !work.value)
			return std::unexpected(
					app::Failure{.code = app::FailureCode::resource_overflow});
		return app::ConstructionResources{*work.value, *bytes.value};
	}

	[[nodiscard]] auto reused_index(std::size_t j, std::size_t degree) const
			-> std::optional<Eigen::Index> {
		if (session.degree < 0)
			return std::nullopt;
		auto const previous = static_cast<std::size_t>(session.degree);
		if constexpr (grid == Grid::extrema) {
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
			app::FixedDegreeRequest<Real> const& request) const
			-> std::expected<app::NumericalConstruction<Real>, app::Failure> {
		auto rounding = qsp_tools::remez::detail::NearestRoundingGuard::create();
		if (!rounding)
			return std::unexpected(
					app::Failure{.code = app::FailureCode::construction_failure,
					             .remez_cause = rounding.error()});
		auto plan = resource_plan(request, request.degree());
		if (!plan)
			return std::unexpected(plan.error());
		auto const degree = static_cast<std::size_t>(request.degree());
		auto const n = degree + 1U;
		auto next = Eigen::VectorX<Real>{static_cast<Eigen::Index>(n)};
		auto& stats = session.statistics;
		stats.peak_sample_bytes = std::max(
				stats.peak_sample_bytes,
				(n + static_cast<std::size_t>(session.samples.size())) * sizeof(Real));
		for (std::size_t j = 0; j < n; ++j) {
			if (auto old = reused_index(j, degree)) {
				next[static_cast<Eigen::Index>(j)] = session.samples[*old];
				++stats.reused_samples;
				continue;
			}
			// Degree zero samples the midpoint. Exact endpoints/midpoint prevent
			// libm cosine roundoff from changing those requested node identities.
			auto const angle =
					grid == Grid::extrema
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
			++stats.target_calls;
			auto const value = [&] {
				auto clock =
						ProfileClock{profile ? &stats.target_evaluation_ns : nullptr};
				return static_cast<Real>(std::invoke(function, point));
			}();
			if (!std::isfinite(value))
				return std::unexpected(
						app::Failure{.code = app::FailureCode::construction_failure});
			next[static_cast<Eigen::Index>(j)] = value;
		}
		auto transformed = [&] {
			auto clock = ProfileClock{profile ? &stats.transform_ns : nullptr};
			return coefficients(next, grid);
		}();
		if (!transformed)
			return std::unexpected(
					app::Failure{.code = app::FailureCode::resource_overflow});
		auto& result = *transformed;
		auto const parity = request.options().parity;
		for (Eigen::Index k = 0; k < result.size(); ++k)
			if ((parity == app::ParityRequirement::even && k % 2 != 0) ||
			    (parity == app::ParityRequirement::odd && k % 2 == 0))
				result[k] = Real{};
		if (!result.allFinite())
			return std::unexpected(
					app::Failure{.code = app::FailureCode::invalid_output});
		// A deliberately simple relative suffix envelope, not standardChop.
		// Its noise threshold is an observation; it never relaxes target accuracy.
		auto const norm = result.cwiseAbs().maxCoeff();
		stats.noise_threshold =
				std::max(coefficient_tolerance,
				         Real{8} * std::numeric_limits<Real>::epsilon()) *
				norm;
		stats.resolution_cutoff = n;
		stats.coefficient_tail_estimate = Real{};
		for (std::size_t k = n; k > 1U; --k) {
			auto const value = std::abs(result[static_cast<Eigen::Index>(k - 1U)]);
			if (value > stats.noise_threshold)
				break;
			stats.coefficient_tail_estimate += value;
			stats.resolution_cutoff = k - 1U;
		}
		stats.coefficient_resolution =
				n >= 5U &&
				stats.resolution_cutoff <= n - std::max(std::size_t{2}, n / 4U);
		if (chop && stats.coefficient_resolution)
			result.tail(static_cast<Eigen::Index>(n - stats.resolution_cutoff))
					.setZero();
		stats.effective_degree = 0;
		for (Eigen::Index k = 1; k < result.size(); ++k)
			if (result[k] != Real{})
				stats.effective_degree = static_cast<std::size_t>(k);
		if (auto restored = rounding->restore(); !restored)
			return std::unexpected(
					app::Failure{.code = app::FailureCode::construction_failure,
					             .remez_cause = restored.error()});
		// swap is nonallocating; the old samples die with next after commit.
		session.samples.swap(next);
		session.degree = request.degree();
		return app::NumericalConstruction<Real>{.coefficients = std::move(result)};
	}

	template <typename Executor, typename Function>
	[[nodiscard]] auto operator()(Executor const& executor,
	                              Function const& function,
	                              app::FixedDegreeRequest<Real> const& request)
			const -> std::expected<app::NumericalConstruction<Real>, app::Failure> {
		return construct_candidate(executor, function, request);
	}
};
}  // namespace test::approximation_bench::interpolation
