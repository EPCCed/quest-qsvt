//
// Evidence-bearing Remez exchange in a Chebyshev basis.
//
#pragma once

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <new>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include <spdlog/spdlog.h>
#include <autodiff/forward/dual.hpp>
#include <Eigen/Dense>

#include "chebyshev.hpp"
#include "critical_points/root_isolation.hpp"
#include "function_info.hpp"
#include "interval_derivative.hpp"

namespace qsp_tools::remez {

/** @brief Typed failures which prevent construction of a valid Remez report. */
enum struct RemezFailure : std::uint8_t {
	InvalidDegree,
	InvalidDomain,
	InvalidConfiguration,
	InvalidReferenceSet,
	TargetEvaluationFailure,
	NonFiniteTargetValue,
	InvalidIntervalEnclosure,
	DirectedRoundingFailure,
	RoundingModeFailure,
	RootIsolationFailure,
	RootCallbackFailure,
	RootInvalidConfiguration,
	RootArithmeticFailure,
	RankDeficientSystem,
	SolveResidualTooLarge,
	NonFiniteIterate,
	ExchangeFailure,
	ArithmeticInvariantFailure,
	ResourceLimit,
	ResourceOverflow,
	AllocationFailure
};

/** @brief How a certified minimax result was proved. */
enum struct RemezProofKind : std::uint8_t {
	StrictAlternation,
	ExactZeroGlobalBound
};

/** @brief Whether the reported numerical bounds are rigorous enclosures. */
enum struct RemezRigor : std::uint8_t { Rigorous };

/** @brief Why the Remez exchange stopped. */
enum struct RemezTermination : std::uint8_t {
	Certified,
	IterationLimit,
	StationaryIsolationIncomplete,
	InsufficientAlternation
};

/** @brief Strict sign certified by an outward interval error enclosure. */
enum struct ErrorSign : std::uint8_t { Negative, Positive, Inconclusive };

/** @brief Unvalidated construction options for RemezConfig. */
template <critical_point::interval_real Real>
struct RemezOptions {
	Real absolute_tolerance{static_cast<Real>(1e-12)};
	Real relative_tolerance{static_cast<Real>(1e-12)};
	std::size_t max_iterations{100};
	Real qr_rank_tolerance{std::sqrt(std::numeric_limits<Real>::epsilon())};
	Real solve_residual_tolerance{static_cast<Real>(1e-10)};
	std::size_t exchange_grid_size{129};
	critical_point::RootIsolationConfig<Real> root_isolation{};
	bool verbose{false};
	/**
	 * Maximum deterministic explicit pre-solve storage for the reference
	 * vector, dense alternation system, and right-hand side. Allocator metadata
	 * and backend-private factorization scratch are excluded.
	 */
	std::size_t max_workspace_bytes{std::size_t{1} << 30U};
};

/** @brief Immutable validated Remez configuration. */
template <critical_point::interval_real Real>
class RemezConfig {
 public:
	RemezConfig() = default;

	[[nodiscard]] static auto create(RemezOptions<Real> options)
			-> std::expected<RemezConfig, RemezFailure> {
		if (!std::isfinite(options.absolute_tolerance) ||
		    options.absolute_tolerance < Real{} ||
		    !std::isfinite(options.relative_tolerance) ||
		    options.relative_tolerance < Real{} || options.max_iterations == 0 ||
		    !std::isfinite(options.qr_rank_tolerance) ||
		    !(options.qr_rank_tolerance > Real{}) ||
		    !std::isfinite(options.solve_residual_tolerance) ||
		    !(options.solve_residual_tolerance > Real{}) ||
		    options.exchange_grid_size < 2 || options.max_workspace_bytes == 0 ||
		    (options.absolute_tolerance == Real{} &&
		     options.relative_tolerance == Real{})) {
			return std::unexpected(RemezFailure::InvalidConfiguration);
		}
		return RemezConfig{std::move(options)};
	}

	[[nodiscard]] auto absolute_tolerance() const noexcept -> Real {
		return options_.absolute_tolerance;
	}
	[[nodiscard]] auto relative_tolerance() const noexcept -> Real {
		return options_.relative_tolerance;
	}
	[[nodiscard]] auto max_iterations() const noexcept -> std::size_t {
		return options_.max_iterations;
	}
	[[nodiscard]] auto qr_rank_tolerance() const noexcept -> Real {
		return options_.qr_rank_tolerance;
	}
	[[nodiscard]] auto solve_residual_tolerance() const noexcept -> Real {
		return options_.solve_residual_tolerance;
	}
	[[nodiscard]] auto exchange_grid_size() const noexcept -> std::size_t {
		return options_.exchange_grid_size;
	}
	[[nodiscard]] auto root_isolation() const noexcept
			-> critical_point::RootIsolationConfig<Real> const& {
		return options_.root_isolation;
	}
	[[nodiscard]] auto verbose() const noexcept -> bool {
		return options_.verbose;
	}
	[[nodiscard]] auto max_workspace_bytes() const noexcept -> std::size_t {
		return options_.max_workspace_bytes;
	}

 private:
	explicit RemezConfig(RemezOptions<Real> options)
			: options_{std::move(options)} {}
	RemezOptions<Real> options_{};
};

namespace detail {
struct AlternationSystemResources {
	std::size_t reference_count{};
	Eigen::Index system_size{};
	std::size_t workspace_bytes{};
};

[[nodiscard]] constexpr auto checked_size_product(std::size_t lhs,
                                                  std::size_t rhs)
		-> std::optional<std::size_t> {
	if (lhs != 0 && rhs > std::numeric_limits<std::size_t>::max() / lhs) {
		return std::nullopt;
	}
	return lhs * rhs;
}

[[nodiscard]] constexpr auto checked_size_sum(std::size_t lhs, std::size_t rhs)
		-> std::optional<std::size_t> {
	if (rhs > std::numeric_limits<std::size_t>::max() - lhs) {
		return std::nullopt;
	}
	return lhs + rhs;
}

template <critical_point::interval_real Real>
[[nodiscard]] auto size_alternation_system(int degree)
		-> std::expected<AlternationSystemResources, RemezFailure> {
	if (degree < 0) {
		return std::unexpected(RemezFailure::InvalidDegree);
	}
	if (!std::in_range<std::size_t>(degree)) {
		return std::unexpected(RemezFailure::ResourceOverflow);
	}
	auto const converted_degree = static_cast<std::size_t>(degree);
	if (converted_degree > std::numeric_limits<std::size_t>::max() - 2) {
		return std::unexpected(RemezFailure::ResourceOverflow);
	}
	auto const count = converted_degree + 2;
	if (!std::in_range<Eigen::Index>(count) ||
	    count > std::vector<Real>{}.max_size()) {
		return std::unexpected(RemezFailure::ResourceOverflow);
	}

	auto const matrix_entries = checked_size_product(count, count);
	if (!matrix_entries || !std::in_range<Eigen::Index>(*matrix_entries)) {
		return std::unexpected(RemezFailure::ResourceOverflow);
	}
	auto const vector_entries = checked_size_product(count, std::size_t{2});
	if (!vector_entries) {
		return std::unexpected(RemezFailure::ResourceOverflow);
	}
	auto const total_entries = checked_size_sum(*matrix_entries, *vector_entries);
	if (!total_entries) {
		return std::unexpected(RemezFailure::ResourceOverflow);
	}
	auto const workspace_bytes =
			checked_size_product(*total_entries, sizeof(Real));
	if (!workspace_bytes) {
		return std::unexpected(RemezFailure::ResourceOverflow);
	}
	return AlternationSystemResources{count, static_cast<Eigen::Index>(count),
	                                  *workspace_bytes};
}

template <critical_point::interval_real Real>
[[nodiscard]] auto admit_alternation_system(int degree,
                                            RemezConfig<Real> const& config)
		-> std::expected<AlternationSystemResources, RemezFailure> {
	auto resources = size_alternation_system<Real>(degree);
	if (!resources) {
		return std::unexpected(resources.error());
	}
	if (resources->workspace_bytes > config.max_workspace_bytes()) {
		return std::unexpected(RemezFailure::ResourceLimit);
	}
	return resources;
}
}  // namespace detail

/** @brief Outward-rounded evidence for the Remez certificate gap test. */
template <critical_point::interval_real Real>
class RemezGapCertificate {
 public:
	[[nodiscard]] static auto create(Real lower_bound,
	                                 Real upper_bound,
	                                 RemezConfig<Real> const& config)
			-> std::expected<RemezGapCertificate, RemezFailure> {
		if (!std::isfinite(lower_bound) || !std::isfinite(upper_bound) ||
		    lower_bound < Real{} || lower_bound > upper_bound) {
			return std::unexpected(RemezFailure::ArithmeticInvariantFailure);
		}
		auto rounding = critical_point::qi::scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(RemezFailure::DirectedRoundingFailure);
		}
		auto const lower = critical_point::interval_t<Real>::point(lower_bound);
		auto const upper = critical_point::interval_t<Real>::point(upper_bound);
		auto const absolute =
				critical_point::interval_t<Real>::point(config.absolute_tolerance());
		auto const relative =
				critical_point::interval_t<Real>::point(config.relative_tolerance());
		auto const gap = upper - lower;
		auto const tolerance = absolute + relative * upper;
		if (gap.is_empty() || tolerance.is_empty() ||
		    !std::isfinite(gap.upper_unchecked()) ||
		    !std::isfinite(tolerance.lower_unchecked())) {
			return std::unexpected(RemezFailure::ArithmeticInvariantFailure);
		}
		return RemezGapCertificate{gap.upper_unchecked(),
		                           tolerance.lower_unchecked()};
	}

	[[nodiscard]] auto gap_upper_bound() const noexcept -> Real {
		return gap_upper_bound_;
	}
	[[nodiscard]] auto tolerance_lower_bound() const noexcept -> Real {
		return tolerance_lower_bound_;
	}
	[[nodiscard]] auto certified() const noexcept -> bool {
		return gap_upper_bound_ <= tolerance_lower_bound_;
	}

 private:
	RemezGapCertificate(Real gap_upper_bound, Real tolerance_lower_bound)
			: gap_upper_bound_{gap_upper_bound},
				tolerance_lower_bound_{tolerance_lower_bound} {}

	Real gap_upper_bound_{};
	Real tolerance_lower_bound_{};
};

namespace detail {
template <typename Real>
using maximum_interval_dual =
		autodiff::HigherOrderDual<2, critical_point::interval_t<Real>>;

struct RoundingOperations {
	int (*get_round)(){std::fegetround};
	int (*set_round)(int){std::fesetround};
};

class NearestRoundingGuard {
 public:
	[[nodiscard]] static auto create(RoundingOperations operations = {})
			-> std::expected<NearestRoundingGuard, RemezFailure> {
		auto const previous_mode = operations.get_round();
		if (previous_mode == -1 || operations.set_round(FE_TONEAREST) != 0) {
			return std::unexpected(RemezFailure::RoundingModeFailure);
		}
		return NearestRoundingGuard{previous_mode, operations};
	}

	~NearestRoundingGuard() noexcept {
		if (active_) {
			static_cast<void>(operations_.set_round(previous_mode_));
		}
	}

	[[nodiscard]] auto restore() -> std::expected<void, RemezFailure> {
		if (active_ && operations_.set_round(previous_mode_) != 0) {
			return std::unexpected(RemezFailure::RoundingModeFailure);
		}
		active_ = false;
		return {};
	}

	NearestRoundingGuard(NearestRoundingGuard const&) = delete;
	auto operator=(NearestRoundingGuard const&) -> NearestRoundingGuard& = delete;
	NearestRoundingGuard(NearestRoundingGuard&& other) noexcept
			: previous_mode_{other.previous_mode_},
				operations_{other.operations_},
				active_{other.active_} {
		other.active_ = false;
	}
	auto operator=(NearestRoundingGuard&&) -> NearestRoundingGuard& = delete;

 private:
	NearestRoundingGuard(int previous_mode,
	                     RoundingOperations operations) noexcept
			: previous_mode_{previous_mode}, operations_{operations}, active_{true} {}

	int previous_mode_{};
	RoundingOperations operations_{};
	bool active_{};
};

template <typename Function>
[[nodiscard]] auto with_nearest_rounding(Function&& function,
                                         RoundingOperations operations = {})
		-> std::invoke_result_t<Function> {
	using result_type = std::invoke_result_t<Function>;
	auto rounding = NearestRoundingGuard::create(operations);
	if (!rounding) {
		return result_type{std::unexpected(rounding.error())};
	}
	auto result = std::invoke(std::forward<Function>(function));
	if (auto restored = rounding->restore(); !restored) {
		return result_type{std::unexpected(restored.error())};
	}
	return result;
}

}  // namespace detail

/** @brief Checked immutable affine map from a Remez domain to [-1, 1]. */
template <critical_point::interval_real Real>
class RemezDomainMap final {
 public:
	[[nodiscard]] static auto create(critical_point::interval_t<Real> domain)
			-> std::expected<RemezDomainMap, RemezFailure> {
		if (domain.is_empty() || !std::isfinite(domain.lower_unchecked()) ||
		    !std::isfinite(domain.upper_unchecked()) ||
		    !(domain.lower_unchecked() < domain.upper_unchecked())) {
			return std::unexpected(RemezFailure::InvalidDomain);
		}
		return detail::with_nearest_rounding(
				[&]() -> std::expected<RemezDomainMap, RemezFailure> {
					auto const center =
							std::midpoint(domain.lower_unchecked(), domain.upper_unchecked());
					auto const scale = std::max(center - domain.lower_unchecked(),
					                            domain.upper_unchecked() - center);
					if (!std::isfinite(center) || !std::isfinite(scale) ||
					    !(scale > Real{})) {
						return std::unexpected(RemezFailure::InvalidDomain);
					}
					return RemezDomainMap{domain, center, scale};
				});
	}

	[[nodiscard]] auto domain() const noexcept
			-> critical_point::interval_t<Real> const& {
		return domain_;
	}
	[[nodiscard]] auto center() const noexcept -> Real { return center_; }
	[[nodiscard]] auto scale() const noexcept -> Real { return scale_; }

	/**
	 * @brief Map an integral point after conversion to the owning Real type.
	 *
	 * The integral type's range must fit in finite Real values. Conversion can
	 * round large integers; subsequent arithmetic follows Real semantics.
	 */
	template <typename Integer>
		requires(std::integral<std::remove_cvref_t<Integer>> &&
		         std::numeric_limits<std::remove_cvref_t<Integer>>::radix == 2 &&
		         std::numeric_limits<Real>::radix == 2 &&
		         std::numeric_limits<std::remove_cvref_t<Integer>>::digits <
		             std::numeric_limits<Real>::max_exponent)
	[[nodiscard]] auto standard_argument(Integer const& value) const -> Real {
		return standard_argument(static_cast<Real>(value));
	}

	/** @brief Map a scalar while materializing its owning result type. */
	template <typename Scalar>
		requires(!std::integral<std::remove_cvref_t<Scalar>> &&
		         !std::is_reference_v<Scalar> &&
		         requires(Scalar const& value, Real constant) {
			         Scalar{constant};
			         Scalar{(value - Scalar{constant}) / Scalar{constant}};
		         })
	[[nodiscard]] auto standard_argument(Scalar const& value) const -> Scalar {
		return Scalar{(value - Scalar{center_}) / Scalar{scale_}};
	}

 private:
	RemezDomainMap(critical_point::interval_t<Real> domain,
	               Real center,
	               Real scale)
			: domain_{domain}, center_{center}, scale_{scale} {}

	critical_point::interval_t<Real> domain_;
	Real center_{};
	Real scale_{};
};

namespace detail {
struct RemezPolynomialFactory;
}  // namespace detail

/**
 * @brief Same-function capability needed for certified Remez approximation.
 *
 * Point, outward interval, and order-two interval-autodiff calls must all
 * represent one twice continuously differentiable mathematical function.
 */
template <typename Function, typename Real>
concept CertifyingRemezFunction =
		critical_point::interval_real<Real> &&
		requires(Function const& function,
		         Real point,
		         critical_point::interval_t<Real> interval,
		         detail::maximum_interval_dual<Real> dual) {
			{ std::invoke(function, point) } -> std::convertible_to<Real>;
			{
				std::invoke(function, interval)
			} -> std::same_as<critical_point::interval_t<Real>>;
			{
				std::invoke(function, dual)
			} -> std::same_as<detail::maximum_interval_dual<Real>>;
		};

/**
 * @brief A certifying callable that can be owned by the Remez operation.
 */
template <typename Function, typename Real>
concept OwnableCertifyingRemezFunction =
		CertifyingRemezFunction<std::remove_cvref_t<Function>, Real> &&
		std::constructible_from<std::remove_cvref_t<Function>, Function>;

/** @brief Domain-aware Chebyshev polynomial retained by a report. */
template <critical_point::interval_real Real>
class RemezPolynomial {
 public:
	using vector_type = Eigen::Matrix<Real, Eigen::Dynamic, 1>;

	[[nodiscard]] static auto create(
			vector_type coefficients,
			critical_point::interval_t<Real> const& domain)
			-> std::expected<RemezPolynomial, RemezFailure> {
		auto domain_map = RemezDomainMap<Real>::create(domain);
		if (!domain_map) {
			return std::unexpected(domain_map.error());
		}
		return create_mapped(std::move(coefficients), *domain_map);
	}

	[[nodiscard]] auto coefficients() const noexcept -> vector_type const& {
		return coefficients_;
	}
	/** Consume the owned standard-variable coefficients, without the domain map.
	 */
	[[nodiscard]] auto into_coefficients() && noexcept -> vector_type {
		return std::move(coefficients_);
	}
	[[nodiscard]] auto domain() const noexcept
			-> critical_point::interval_t<Real> const& {
		return domain_map_.domain();
	}
	[[nodiscard]] auto domain_map() const noexcept
			-> RemezDomainMap<Real> const& {
		return domain_map_;
	}

	/** @brief Evaluate at a physical point, promoting integral inputs to Real. */
	template <typename Scalar>
		requires requires(RemezDomainMap<Real> const& map, Scalar const& value) {
		map.standard_argument(value);
	}
	[[nodiscard]] auto evaluate(Scalar const& value) const {
		auto const standard = domain_map_.standard_argument(value);
		return chebyshev::evaluate_chebyshev(coefficients_, standard);
	}

 private:
	friend struct detail::RemezPolynomialFactory;

	[[nodiscard]] static auto create_mapped(
			vector_type coefficients,
			RemezDomainMap<Real> const& domain_map)
			-> std::expected<RemezPolynomial, RemezFailure> {
		if (coefficients.size() == 0 || !coefficients.allFinite()) {
			return std::unexpected(RemezFailure::NonFiniteIterate);
		}
		return RemezPolynomial{std::move(coefficients), domain_map};
	}

	RemezPolynomial(vector_type coefficients, RemezDomainMap<Real> domain_map)
			: coefficients_{std::move(coefficients)},
				domain_map_{std::move(domain_map)} {}

	vector_type coefficients_;
	RemezDomainMap<Real> domain_map_;
};

namespace detail {
struct RemezPolynomialFactory {
	template <critical_point::interval_real Real>
	[[nodiscard]] static auto create(
			typename RemezPolynomial<Real>::vector_type coefficients,
			RemezDomainMap<Real> const& domain_map)
			-> std::expected<RemezPolynomial<Real>, RemezFailure> {
		return RemezPolynomial<Real>::create_mapped(std::move(coefficients),
		                                            domain_map);
	}
};
}  // namespace detail

/** @brief One ordered error witness used in an alternation proof. */
template <critical_point::interval_real Real>
class AlternationWitness {
 public:
	[[nodiscard]] static auto create(Real point,
	                                 critical_point::interval_t<Real> error,
	                                 Real sample,
	                                 bool endpoint = false)
			-> std::expected<AlternationWitness, RemezFailure> {
		if (!std::isfinite(point) || !std::isfinite(sample) || error.is_empty() ||
		    !std::isfinite(error.lower_unchecked()) ||
		    !std::isfinite(error.upper_unchecked()) || !error.contains(sample)) {
			return std::unexpected(RemezFailure::InvalidIntervalEnclosure);
		}
		return AlternationWitness{point, error, sample, endpoint};
	}

	[[nodiscard]] auto point() const noexcept -> Real { return point_; }
	[[nodiscard]] auto error() const noexcept
			-> critical_point::interval_t<Real> const& {
		return error_;
	}
	[[nodiscard]] auto sample_error() const noexcept -> Real { return sample_; }
	[[nodiscard]] auto endpoint() const noexcept -> bool { return endpoint_; }
	[[nodiscard]] auto sign() const noexcept -> ErrorSign {
		if (error_.lower_unchecked() > Real{}) {
			return ErrorSign::Positive;
		}
		if (error_.upper_unchecked() < Real{}) {
			return ErrorSign::Negative;
		}
		return ErrorSign::Inconclusive;
	}
	[[nodiscard]] auto magnitude_lower_bound() const noexcept -> Real {
		switch (sign()) {
			case ErrorSign::Positive:
				return error_.lower_unchecked();
			case ErrorSign::Negative:
				return -error_.upper_unchecked();
			case ErrorSign::Inconclusive:
				return Real{};
		}
		return Real{};
	}
	[[nodiscard]] auto magnitude_upper_bound() const noexcept -> Real {
		return std::max(std::abs(error_.lower_unchecked()),
		                std::abs(error_.upper_unchecked()));
	}

 private:
	AlternationWitness(Real point,
	                   critical_point::interval_t<Real> error,
	                   Real sample,
	                   bool endpoint)
			: point_{point}, error_{error}, sample_{sample}, endpoint_{endpoint} {}
	Real point_{};
	critical_point::interval_t<Real> error_;
	Real sample_{};
	bool endpoint_{};
};

/** @brief Validated result of one alternating linear solve. */
template <critical_point::interval_real Real>
class RemezIterate {
 public:
	RemezIterate(RemezPolynomial<Real> polynomial, Real solved_amplitude)
			: polynomial_{std::move(polynomial)},
				solved_amplitude_{solved_amplitude} {}
	[[nodiscard]] auto polynomial() const noexcept
			-> RemezPolynomial<Real> const& {
		return polynomial_;
	}
	[[nodiscard]] auto solved_amplitude() const noexcept -> Real {
		return solved_amplitude_;
	}

 private:
	RemezPolynomial<Real> polynomial_;
	Real solved_amplitude_{};
};

/** @brief Deterministic aggregate work retained by the report. */
class RemezWork {
 public:
	RemezWork(std::size_t linear_solves,
	          std::size_t point_evaluations,
	          std::size_t interval_evaluations)
			: linear_solves_{linear_solves},
				point_evaluations_{point_evaluations},
				interval_evaluations_{interval_evaluations} {}
	[[nodiscard]] auto linear_solves() const noexcept -> std::size_t {
		return linear_solves_;
	}
	[[nodiscard]] auto point_evaluations() const noexcept -> std::size_t {
		return point_evaluations_;
	}
	[[nodiscard]] auto interval_evaluations() const noexcept -> std::size_t {
		return interval_evaluations_;
	}

 private:
	std::size_t linear_solves_{};
	std::size_t point_evaluations_{};
	std::size_t interval_evaluations_{};
};

template <critical_point::interval_real Real>
class RemezReport;

namespace detail {
struct RemezReportFactory;
}  // namespace detail

namespace detail {
template <critical_point::interval_real Real>
[[nodiscard]] auto strict_proof_witnesses(
		std::span<AlternationWitness<Real> const> points) -> bool {
	return !points.empty() &&
	       std::ranges::adjacent_find(
						 points,
						 [](auto const& lhs, auto const& rhs) {
							 return !(lhs.point() < rhs.point()) ||
							        lhs.sign() == ErrorSign::Inconclusive ||
							        rhs.sign() == ErrorSign::Inconclusive ||
							        lhs.sign() == rhs.sign();
						 }) == points.end() &&
	       points.front().sign() != ErrorSign::Inconclusive;
}

/** @brief Validate report evidence without granting report construction. */
template <critical_point::interval_real Real>
[[nodiscard]] auto validate_report_evidence(
		RemezPolynomial<Real> const& polynomial,
		std::vector<AlternationWitness<Real>> const& alternation,
		Real lower_bound,
		Real upper_bound,
		RemezTermination termination,
		std::optional<RemezProofKind> proof_kind,
		std::size_t iterations,
		std::type_identity_t<critical_point::RootIsolationReport<Real> const*>
				root_isolation,
		RemezConfig<Real> const& config)
		-> std::expected<RemezGapCertificate<Real>, RemezFailure> {
	auto const invalid = [] {
		return std::unexpected(RemezFailure::ArithmeticInvariantFailure);
	};

	auto certified = false;
	switch (termination) {
		case RemezTermination::Certified:
			certified = true;
			break;
		case RemezTermination::IterationLimit:
		case RemezTermination::StationaryIsolationIncomplete:
		case RemezTermination::InsufficientAlternation:
			break;
		default:
			return invalid();
	}
	if (proof_kind) {
		switch (*proof_kind) {
			case RemezProofKind::StrictAlternation:
			case RemezProofKind::ExactZeroGlobalBound:
				break;
			default:
				return invalid();
		}
	}

	auto gap_certificate =
			RemezGapCertificate<Real>::create(lower_bound, upper_bound, config);
	if (!gap_certificate || iterations == 0) {
		return gap_certificate ? invalid()
		                       : std::unexpected(gap_certificate.error());
	}
	if (certified != proof_kind.has_value() ||
	    (certified && !gap_certificate->certified())) {
		return invalid();
	}
	auto const partial_roots =
			root_isolation && root_isolation->termination() ==
														critical_point::IsolationTermination::Partial;
	if (partial_roots !=
	    (termination == RemezTermination::StationaryIsolationIncomplete)) {
		return invalid();
	}
	if (proof_kind == RemezProofKind::StrictAlternation) {
		auto const required =
				static_cast<std::size_t>(polynomial.coefficients().size()) + 1;
		if (alternation.size() != required || !root_isolation ||
		    root_isolation->termination() !=
		        critical_point::IsolationTermination::Complete ||
		    !strict_proof_witnesses(std::span{alternation}) ||
		    !std::ranges::all_of(alternation, [&](auto const& witness) {
					return polynomial.domain().contains(witness.point()) &&
					       witness.magnitude_lower_bound() <= upper_bound;
				})) {
			return invalid();
		}
		auto const proved_lower =
				std::ranges::min(alternation, {},
				                 &AlternationWitness<Real>::magnitude_lower_bound)
						.magnitude_lower_bound();
		if (lower_bound != proved_lower) {
			return invalid();
		}
	}
	if (proof_kind == RemezProofKind::ExactZeroGlobalBound &&
	    (lower_bound != Real{} || !alternation.empty() ||
	     (root_isolation &&
	      root_isolation->termination() !=
	          critical_point::IsolationTermination::Complete))) {
		return invalid();
	}
	return *gap_certificate;
}
}  // namespace detail

/** @brief Immutable evidence-bearing outcome of a valid Remez run. */
template <critical_point::interval_real Real>
class RemezReport final {
 public:
	RemezReport(RemezReport const&) = default;
	RemezReport(RemezReport&&) noexcept = default;
	auto operator=(RemezReport const&) -> RemezReport& = default;
	auto operator=(RemezReport&&) noexcept -> RemezReport& = default;
	~RemezReport() = default;

	[[nodiscard]] auto polynomial() const noexcept
			-> RemezPolynomial<Real> const& {
		return polynomial_;
	}
	/** Consume the polynomial without copying its coefficient storage. */
	[[nodiscard]] auto into_polynomial() && noexcept -> RemezPolynomial<Real> {
		return std::move(polynomial_);
	}
	[[nodiscard]] auto alternation() const noexcept
			-> std::vector<AlternationWitness<Real>> const& {
		return alternation_;
	}
	[[nodiscard]] auto lower_bound() const noexcept -> Real {
		return lower_bound_;
	}
	[[nodiscard]] auto upper_bound() const noexcept -> Real {
		return upper_bound_;
	}
	[[nodiscard]] auto gap() const noexcept -> Real {
		return gap_certificate_.gap_upper_bound();
	}
	[[nodiscard]] auto gap_certificate() const noexcept
			-> RemezGapCertificate<Real> const& {
		return gap_certificate_;
	}
	[[nodiscard]] auto rigor() const noexcept -> RemezRigor { return rigor_; }
	[[nodiscard]] auto termination() const noexcept -> RemezTermination {
		return termination_;
	}
	[[nodiscard]] auto proof_kind() const noexcept
			-> std::optional<RemezProofKind> const& {
		return proof_kind_;
	}
	[[nodiscard]] auto iterations() const noexcept -> std::size_t {
		return iterations_;
	}
	[[nodiscard]] auto work() const noexcept -> RemezWork const& { return work_; }
	[[nodiscard]] auto root_isolation() const noexcept
			-> std::optional<critical_point::RootIsolationReport<Real>> const& {
		return root_isolation_;
	}
	[[nodiscard]] auto config() const noexcept -> RemezConfig<Real> const& {
		return config_;
	}

 private:
	friend struct detail::RemezReportFactory;

	RemezReport(
			RemezPolynomial<Real> polynomial,
			std::vector<AlternationWitness<Real>> alternation,
			Real lower_bound,
			Real upper_bound,
			RemezGapCertificate<Real> gap_certificate,
			RemezTermination termination,
			std::optional<RemezProofKind> proof_kind,
			std::size_t iterations,
			RemezWork work,
			std::optional<critical_point::RootIsolationReport<Real>> root_isolation,
			RemezConfig<Real> config)
			: polynomial_{std::move(polynomial)},
				alternation_{std::move(alternation)},
				lower_bound_{lower_bound},
				upper_bound_{upper_bound},
				gap_certificate_{gap_certificate},
				rigor_{RemezRigor::Rigorous},
				termination_{termination},
				proof_kind_{proof_kind},
				iterations_{iterations},
				work_{work},
				root_isolation_{std::move(root_isolation)},
				config_{std::move(config)} {}

	RemezPolynomial<Real> polynomial_;
	std::vector<AlternationWitness<Real>> alternation_;
	Real lower_bound_{};
	Real upper_bound_{};
	RemezGapCertificate<Real> gap_certificate_;
	RemezRigor rigor_{};
	RemezTermination termination_{};
	std::optional<RemezProofKind> proof_kind_;
	std::size_t iterations_{};
	RemezWork work_;
	std::optional<critical_point::RootIsolationReport<Real>> root_isolation_;
	RemezConfig<Real> config_;
};

namespace detail {
struct RemezReportFactory final {
	template <critical_point::interval_real Real>
	[[nodiscard]] static auto create(
			RemezPolynomial<Real> polynomial,
			std::vector<AlternationWitness<Real>> alternation,
			Real lower_bound,
			Real upper_bound,
			RemezTermination termination,
			std::optional<RemezProofKind> proof_kind,
			std::size_t iterations,
			RemezWork work,
			std::optional<critical_point::RootIsolationReport<Real>> root_isolation,
			RemezConfig<Real> config)
			-> std::expected<RemezReport<Real>, RemezFailure> {
		auto gap_certificate = validate_report_evidence(
				polynomial, alternation, lower_bound, upper_bound, termination,
				proof_kind, iterations, root_isolation ? &*root_isolation : nullptr,
				config);
		if (!gap_certificate) {
			return std::unexpected(gap_certificate.error());
		}
		return RemezReport<Real>{std::move(polynomial),
		                         std::move(alternation),
		                         lower_bound,
		                         upper_bound,
		                         *gap_certificate,
		                         termination,
		                         proof_kind,
		                         iterations,
		                         work,
		                         std::move(root_isolation),
		                         std::move(config)};
	}
};
}  // namespace detail

namespace detail {
template <critical_point::interval_real Real>
[[nodiscard]] auto valid_domain(critical_point::interval_t<Real> const& domain)
		-> bool {
	return !domain.is_empty() && std::isfinite(domain.lower_unchecked()) &&
	       std::isfinite(domain.upper_unchecked()) &&
	       domain.lower_unchecked() < domain.upper_unchecked();
}

template <critical_point::interval_real Real, typename Function>
	requires requires(Function const& function, Real point) {
		{ std::invoke(function, point) } -> std::convertible_to<Real>;
	}
[[nodiscard]] auto point_value(Function const& function, Real point)
		-> std::expected<Real, RemezFailure> {
	try {
		auto const value = static_cast<Real>(std::invoke(function, point));
		if (!std::isfinite(value)) {
			return std::unexpected(RemezFailure::NonFiniteTargetValue);
		}
		return value;
	} catch (std::bad_alloc const&) {
		throw;
	} catch (std::length_error const&) {
		throw;
	} catch (...) {
		return std::unexpected(RemezFailure::TargetEvaluationFailure);
	}
}

template <critical_point::interval_real Real, typename ErrorFunction>
[[nodiscard]] auto interval_value(ErrorFunction const& function,
                                  critical_point::interval_t<Real> const& input)
		-> std::expected<critical_point::interval_t<Real>, RemezFailure> {
	auto rounding = critical_point::qi::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(RemezFailure::DirectedRoundingFailure);
	}
	try {
		auto image = critical_point::interval_t<Real>{std::invoke(function, input)};
		if (image.is_empty() || !std::isfinite(image.lower_unchecked()) ||
		    !std::isfinite(image.upper_unchecked())) {
			return std::unexpected(RemezFailure::InvalidIntervalEnclosure);
		}
		return image;
	} catch (std::bad_alloc const&) {
		throw;
	} catch (std::length_error const&) {
		throw;
	} catch (...) {
		return std::unexpected(RemezFailure::TargetEvaluationFailure);
	}
}

[[nodiscard]] inline auto derivative_error(
		critical_point::IntervalDerivativeError error)
		-> critical_point::CriticalPointError {
	switch (error) {
		case critical_point::IntervalDerivativeError::DirectedRoundingFailure:
			return critical_point::CriticalPointError::DirectedRoundingFailure;
		case critical_point::IntervalDerivativeError::ArithmeticInvariantFailure:
			return critical_point::CriticalPointError::ArithmeticInvariantFailure;
		case critical_point::IntervalDerivativeError::CallbackFailure:
		case critical_point::IntervalDerivativeError::InvalidEnclosure:
		case critical_point::IntervalDerivativeError::NonFiniteEnclosure:
			return critical_point::CriticalPointError::CallbackFailure;
	}
	return critical_point::CriticalPointError::CallbackFailure;
}

[[nodiscard]] inline auto root_failure(critical_point::CriticalPointError error)
		-> RemezFailure {
	switch (error) {
		case critical_point::CriticalPointError::DirectedRoundingFailure:
			return RemezFailure::DirectedRoundingFailure;
		case critical_point::CriticalPointError::CallbackFailure:
		case critical_point::CriticalPointError::DerivativeUndefined:
			return RemezFailure::RootCallbackFailure;
		case critical_point::CriticalPointError::InvalidConfiguration:
		case critical_point::CriticalPointError::InvalidDomain:
			return RemezFailure::RootInvalidConfiguration;
		case critical_point::CriticalPointError::IntervalArithmeticFailure:
		case critical_point::CriticalPointError::ArithmeticInvariantFailure:
			return RemezFailure::RootArithmeticFailure;
		case critical_point::CriticalPointError::NumericalInstability:
			return RemezFailure::RootIsolationFailure;
	}
	return RemezFailure::RootIsolationFailure;
}

template <critical_point::interval_real Real>
[[nodiscard]] auto strict_alternation(
		std::span<AlternationWitness<Real> const> points) -> bool {
	if (points.empty()) {
		return false;
	}
	for (std::size_t i = 0; i < points.size(); ++i) {
		if (points[i].sign() == ErrorSign::Inconclusive ||
		    (i > 0 && points[i - 1].sign() == points[i].sign()) ||
		    (i > 0 && !(points[i - 1].point() < points[i].point()))) {
			return false;
		}
	}
	return true;
}

template <critical_point::interval_real Real>
[[nodiscard]] auto initial_references(std::size_t count,
                                      RemezDomainMap<Real> const& domain_map)
		-> std::expected<std::vector<Real>, RemezFailure> {
	return with_nearest_rounding(
			[&]() -> std::expected<std::vector<Real>, RemezFailure> {
				auto points = std::vector<Real>{};
				points.reserve(count);
				for (std::size_t i = 0; i < count; ++i) {
					if (i == 0) {
						points.push_back(domain_map.domain().lower_unchecked());
						continue;
					}
					if (i + 1 == count) {
						points.push_back(domain_map.domain().upper_unchecked());
						continue;
					}
					auto const standard =
							-std::cos(std::numbers::pi_v<Real> * static_cast<Real>(i) /
							          static_cast<Real>(count - 1));
					auto const fraction = (standard + Real{1}) / Real{2};
					points.push_back(std::lerp(domain_map.domain().lower_unchecked(),
					                           domain_map.domain().upper_unchecked(),
					                           fraction));
				}
				if (!std::ranges::all_of(
								points, [](Real point) { return std::isfinite(point); }) ||
				    !std::ranges::all_of(points,
				                         [&](Real point) {
																	 return domain_map.domain().contains(point);
																 }) ||
				    std::ranges::adjacent_find(points, std::greater_equal{}) !=
				        points.end()) {
					return std::unexpected(RemezFailure::InvalidReferenceSet);
				}
				return points;
			});
}
}  // namespace detail

namespace detail {
/** @brief Solve one validated Chebyshev alternation system under
 * round-to-nearest. */
template <critical_point::interval_real Real, typename Function>
	requires CertifyingRemezFunction<Function, Real>
[[nodiscard]] auto solve_alternation_system_mapped(
		Function const& function,
		int degree,
		RemezDomainMap<Real> const& domain_map,
		std::vector<Real> const& references,
		RemezConfig<Real> const& config)
		-> std::expected<RemezIterate<Real>, RemezFailure> {
	auto resources = detail::admit_alternation_system<Real>(degree, config);
	if (!resources) {
		return std::unexpected(resources.error());
	}
	if (references.size() != resources->reference_count ||
	    !std::ranges::all_of(references,
	                         [](Real point) { return std::isfinite(point); }) ||
	    !std::ranges::all_of(
					references,
					[&](Real point) { return domain_map.domain().contains(point); }) ||
	    std::ranges::adjacent_find(references, std::greater_equal{}) !=
	        references.end()) {
		return std::unexpected(RemezFailure::InvalidReferenceSet);
	}
	return detail::with_nearest_rounding(
			[&]() -> std::expected<RemezIterate<Real>, RemezFailure> {
				auto const size = resources->system_size;
				Eigen::Matrix<Real, Eigen::Dynamic, Eigen::Dynamic> matrix =
						Eigen::Matrix<Real, Eigen::Dynamic, Eigen::Dynamic>::Zero(size,
						                                                          size);
				Eigen::Matrix<Real, Eigen::Dynamic, 1> values =
						Eigen::Matrix<Real, Eigen::Dynamic, 1>::Zero(size);
				for (Eigen::Index row = 0; row < size; ++row) {
					auto const point = references[static_cast<std::size_t>(row)];
					auto const standard = domain_map.standard_argument(point);
					for (Eigen::Index order = 0; order < size - 1; ++order) {
						matrix(row, order) = chebyshev::chebyshev_t(
								static_cast<std::size_t>(order), standard);
					}
					matrix(row, size - 1) = row % 2 == 0 ? Real{1} : Real{-1};
					auto value = detail::point_value<Real>(function, point);
					if (!value) {
						return std::unexpected(value.error());
					}
					values(row) = *value;
				}
				if (!matrix.allFinite() || !values.allFinite()) {
					return std::unexpected(RemezFailure::NonFiniteIterate);
				}

				Eigen::ColPivHouseholderQR<decltype(matrix)> solver(matrix);
				solver.setThreshold(config.qr_rank_tolerance());
				if (solver.rank() != size) {
					return std::unexpected(RemezFailure::RankDeficientSystem);
				}
				auto solution = solver.solve(values);
				if (!solution.allFinite()) {
					return std::unexpected(RemezFailure::NonFiniteIterate);
				}
				auto const residual = (matrix * solution - values).norm();
				auto const scale =
						std::max(Real{1}, matrix.norm() * solution.norm() + values.norm());
				if (!std::isfinite(residual) ||
				    residual > config.solve_residual_tolerance() * scale) {
					return std::unexpected(RemezFailure::SolveResidualTooLarge);
				}
				auto coefficients = solution.head(size - 1).eval();
				auto polynomial = detail::RemezPolynomialFactory::create(
						std::move(coefficients), domain_map);
				if (!polynomial) {
					return std::unexpected(polynomial.error());
				}
				return RemezIterate<Real>{std::move(*polynomial), solution(size - 1)};
			});
}
}  // namespace detail

/** @brief Solve one validated Chebyshev alternation system. */
template <critical_point::interval_real Real, typename Function>
	requires CertifyingRemezFunction<Function, Real>
[[nodiscard]] auto solve_alternation_system(
		Function const& function,
		int degree,
		critical_point::interval_t<Real> const& domain,
		std::vector<Real> const& references,
		RemezConfig<Real> const& config)
		-> std::expected<RemezIterate<Real>, RemezFailure> {
	try {
		auto resources = detail::admit_alternation_system<Real>(degree, config);
		if (!resources) {
			return std::unexpected(resources.error());
		}
		auto domain_map = RemezDomainMap<Real>::create(domain);
		if (!domain_map) {
			return std::unexpected(domain_map.error());
		}
		return detail::solve_alternation_system_mapped<Real>(
				function, degree, *domain_map, references, config);
	} catch (std::bad_alloc const&) {
		return std::unexpected(RemezFailure::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(RemezFailure::AllocationFailure);
	}
}

/** @brief Deterministically insert one sample into a zero-amplitude seed. */
template <critical_point::interval_real Real>
[[nodiscard]] auto first_exchange(std::vector<Real> const& references,
                                  Real exchange_sample,
                                  std::size_t required)
		-> std::expected<std::vector<Real>, RemezFailure> {
	if (required == 0 || references.size() != required ||
	    !std::isfinite(exchange_sample) ||
	    !std::ranges::all_of(
					references,
					[](Real reference) { return std::isfinite(reference); }) ||
	    std::ranges::adjacent_find(references, std::greater_equal{}) !=
	        references.end() ||
	    std::ranges::find(references, exchange_sample) != references.end()) {
		return std::unexpected(RemezFailure::ExchangeFailure);
	}
	auto candidates = std::vector<Real>{references.begin(), references.end()};
	candidates.push_back(exchange_sample);
	std::ranges::sort(candidates);
	auto const inserted = static_cast<std::size_t>(
			std::ranges::find(candidates, exchange_sample) - candidates.begin());
	for (std::size_t begin = 0; begin + required <= candidates.size(); ++begin) {
		auto const end = begin + required;
		if (inserted >= begin && inserted < end) {
			return std::vector<Real>{
					candidates.begin() + static_cast<std::ptrdiff_t>(begin),
					candidates.begin() + static_cast<std::ptrdiff_t>(end)};
		}
	}
	return std::unexpected(RemezFailure::ExchangeFailure);
}

/**
 * @brief Pure full exchange: insert a point sample, collapse sign runs, select
 * a window.
 */
template <critical_point::interval_real Real>
[[nodiscard]] auto exchange_alternation(
		std::vector<AlternationWitness<Real>> const& extrema,
		AlternationWitness<Real> const& exchange_sample,
		std::size_t required)
		-> std::expected<std::vector<AlternationWitness<Real>>, RemezFailure> {
	if (required == 0 || exchange_sample.sign() == ErrorSign::Inconclusive) {
		return std::unexpected(RemezFailure::ExchangeFailure);
	}
	auto candidates = std::vector<AlternationWitness<Real>>{};
	candidates.reserve(extrema.size() + 1);
	for (auto const& candidate : extrema) {
		if (candidate.sign() != ErrorSign::Inconclusive) {
			candidates.push_back(candidate);
		}
	}
	candidates.push_back(exchange_sample);
	std::ranges::sort(candidates, {}, &AlternationWitness<Real>::point);

	auto prefer = [&](auto const& incoming, auto const& retained) {
		if (incoming.magnitude_lower_bound() != retained.magnitude_lower_bound()) {
			return incoming.magnitude_lower_bound() >
			       retained.magnitude_lower_bound();
		}
		if (std::abs(incoming.sample_error()) !=
		    std::abs(retained.sample_error())) {
			return std::abs(incoming.sample_error()) >
			       std::abs(retained.sample_error());
		}
		if (incoming.point() == exchange_sample.point() &&
		    retained.point() != exchange_sample.point()) {
			return true;
		}
		if (retained.point() == exchange_sample.point() &&
		    incoming.point() != exchange_sample.point()) {
			return false;
		}
		if (incoming.endpoint() != retained.endpoint()) {
			return incoming.endpoint();
		}
		return incoming.point() < retained.point();
	};
	auto canonical = std::vector<AlternationWitness<Real>>{};
	for (auto const& candidate : candidates) {
		if (canonical.empty() || canonical.back().point() != candidate.point()) {
			canonical.push_back(candidate);
			continue;
		}
		if (canonical.back().sign() != candidate.sign()) {
			return std::unexpected(RemezFailure::ExchangeFailure);
		}
		if (prefer(candidate, canonical.back())) {
			canonical.back() = candidate;
		}
	}

	auto collapsed = std::vector<AlternationWitness<Real>>{};
	for (auto const& candidate : canonical) {
		if (collapsed.empty() || collapsed.back().sign() != candidate.sign()) {
			collapsed.push_back(candidate);
		} else if (prefer(candidate, collapsed.back())) {
			collapsed.back() = candidate;
		}
	}
	auto const inserted_retained =
			std::ranges::find(collapsed, exchange_sample.point(),
			                  &AlternationWitness<Real>::point) != collapsed.end();
	if (!inserted_retained || collapsed.size() < required) {
		return std::unexpected(RemezFailure::ExchangeFailure);
	}

	auto const inserted = static_cast<std::size_t>(
			std::ranges::find(collapsed, exchange_sample.point(),
			                  &AlternationWitness<Real>::point) -
			collapsed.begin());
	auto best_begin = std::optional<std::size_t>{};
	auto best_minimum = Real{-1};
	auto best_endpoints = std::size_t{};
	for (std::size_t begin = 0; begin + required <= collapsed.size(); ++begin) {
		auto const end = begin + required;
		if (inserted < begin || inserted >= end) {
			continue;
		}
		auto minimum = std::numeric_limits<Real>::infinity();
		auto endpoints = std::size_t{};
		for (std::size_t index = begin; index < end; ++index) {
			minimum = std::min(minimum, collapsed[index].magnitude_lower_bound());
			endpoints += collapsed[index].endpoint() ? 1U : 0U;
		}
		if (!best_begin || minimum > best_minimum ||
		    (minimum == best_minimum && endpoints > best_endpoints)) {
			best_begin = begin;
			best_minimum = minimum;
			best_endpoints = endpoints;
		}
	}
	if (!best_begin) {
		return std::unexpected(RemezFailure::ExchangeFailure);
	}
	auto result = std::vector<AlternationWitness<Real>>{
			collapsed.begin() + static_cast<std::ptrdiff_t>(*best_begin),
			collapsed.begin() + static_cast<std::ptrdiff_t>(*best_begin + required)};
	if (!detail::strict_alternation<Real>(result)) {
		return std::unexpected(RemezFailure::ExchangeFailure);
	}
	return result;
}

namespace detail {
template <critical_point::interval_real Real>
struct GlobalEvidence {
	Real upper_bound{};
	Real whole_domain_upper{};
	std::vector<AlternationWitness<Real>> candidates;
	std::size_t point_evaluations{};
	std::size_t interval_evaluations{};
};

template <critical_point::interval_real Real, typename ErrorFunction>
[[nodiscard]] auto make_witness(ErrorFunction const& error,
                                Real point,
                                critical_point::interval_t<Real> enclosure,
                                bool endpoint,
                                std::size_t& point_evaluations)
		-> std::expected<AlternationWitness<Real>, RemezFailure> {
	try {
		auto const sample = static_cast<Real>(std::invoke(error, point));
		++point_evaluations;
		if (!std::isfinite(sample)) {
			return std::unexpected(RemezFailure::NonFiniteTargetValue);
		}
		return AlternationWitness<Real>::create(point, enclosure, sample, endpoint);
	} catch (std::bad_alloc const&) {
		throw;
	} catch (std::length_error const&) {
		throw;
	} catch (...) {
		return std::unexpected(RemezFailure::TargetEvaluationFailure);
	}
}

template <critical_point::interval_real Real, typename ErrorFunction>
[[nodiscard]] auto collect_global_evidence(
		ErrorFunction const& error,
		critical_point::interval_t<Real> const& domain,
		critical_point::RootIsolationReport<Real> const& roots,
		RemezConfig<Real> const& config)
		-> std::expected<GlobalEvidence<Real>, RemezFailure> {
	auto result = GlobalEvidence<Real>{};
	auto whole = interval_value<Real>(error, domain);
	++result.interval_evaluations;
	if (!whole) {
		return std::unexpected(whole.error());
	}
	result.whole_domain_upper = std::max(std::abs(whole->lower_unchecked()),
	                                     std::abs(whole->upper_unchecked()));

	auto boundaries =
			std::vector<Real>{domain.lower_unchecked(), domain.upper_unchecked()};
	auto append_box = [&](critical_point::interval_t<Real> const& box)
			-> std::expected<void, RemezFailure> {
		auto image = interval_value<Real>(error, box);
		++result.interval_evaluations;
		if (!image) {
			return std::unexpected(image.error());
		}
		result.upper_bound = std::max(result.upper_bound,
		                              std::max(std::abs(image->lower_unchecked()),
		                                       std::abs(image->upper_unchecked())));
		auto const point = critical_point::qi::midpoint(box);
		auto point_image = interval_value<Real>(
				error, critical_point::interval_t<Real>::point(point));
		++result.interval_evaluations;
		if (!point_image) {
			return std::unexpected(point_image.error());
		}
		auto candidate = make_witness(error, point, *point_image, false,
		                              result.point_evaluations);
		if (!candidate) {
			return std::unexpected(candidate.error());
		}
		result.candidates.push_back(std::move(*candidate));
		boundaries.push_back(box.lower_unchecked());
		boundaries.push_back(box.upper_unchecked());
		return {};
	};
	for (auto const& root : roots.certified_roots()) {
		if (auto appended = append_box(root.interval()); !appended) {
			return std::unexpected(appended.error());
		}
	}
	for (auto const& unresolved : roots.unresolved_regions()) {
		if (auto appended = append_box(unresolved.interval()); !appended) {
			return std::unexpected(appended.error());
		}
	}
	for (auto const& zero : roots.zero_regions()) {
		if (auto appended = append_box(zero.interval()); !appended) {
			return std::unexpected(appended.error());
		}
	}
	std::ranges::sort(boundaries);
	auto unique_end = std::ranges::unique(boundaries).begin();
	boundaries.erase(unique_end, boundaries.end());
	for (auto const point : boundaries) {
		auto point_interval = critical_point::interval_t<Real>::point(point);
		auto image = interval_value<Real>(error, point_interval);
		++result.interval_evaluations;
		if (!image) {
			return std::unexpected(image.error());
		}
		result.upper_bound = std::max(result.upper_bound,
		                              std::max(std::abs(image->lower_unchecked()),
		                                       std::abs(image->upper_unchecked())));
		auto candidate = make_witness(
				error, point, *image,
				point == domain.lower_unchecked() || point == domain.upper_unchecked(),
				result.point_evaluations);
		if (!candidate) {
			return std::unexpected(candidate.error());
		}
		result.candidates.push_back(std::move(*candidate));
	}

	for (std::size_t i = 1; i < config.exchange_grid_size(); ++i) {
		auto point_result =
				with_nearest_rounding([&]() -> std::expected<Real, RemezFailure> {
					auto const fraction = static_cast<Real>(i) /
					                      static_cast<Real>(config.exchange_grid_size());
					return std::lerp(domain.lower_unchecked(), domain.upper_unchecked(),
					                 fraction);
				});
		if (!point_result) {
			return std::unexpected(point_result.error());
		}
		auto const point = *point_result;
		auto image = interval_value<Real>(
				error, critical_point::interval_t<Real>::point(point));
		++result.interval_evaluations;
		if (!image) {
			return std::unexpected(image.error());
		}
		auto candidate =
				make_witness(error, point, *image, false, result.point_evaluations);
		if (!candidate) {
			return std::unexpected(candidate.error());
		}
		result.candidates.push_back(std::move(*candidate));
	}
	if (!std::isfinite(result.upper_bound) ||
	    !std::isfinite(result.whole_domain_upper)) {
		return std::unexpected(RemezFailure::ArithmeticInvariantFailure);
	}
	return result;
}

template <critical_point::interval_real Real, typename ErrorFunction>
[[nodiscard]] auto reference_witnesses(ErrorFunction const& error,
                                       std::vector<Real> const& references,
                                       std::size_t& point_evaluations,
                                       std::size_t& interval_evaluations)
		-> std::expected<std::vector<AlternationWitness<Real>>, RemezFailure> {
	auto witnesses = std::vector<AlternationWitness<Real>>{};
	witnesses.reserve(references.size());
	for (auto const point : references) {
		auto image = interval_value<Real>(
				error, critical_point::interval_t<Real>::point(point));
		++interval_evaluations;
		if (!image) {
			return std::unexpected(image.error());
		}
		auto witness = make_witness(error, point, *image, false, point_evaluations);
		if (!witness) {
			return std::unexpected(witness.error());
		}
		witnesses.push_back(std::move(*witness));
	}
	return witnesses;
}

template <critical_point::interval_real Real>
[[nodiscard]] auto strongest_candidate(
		std::vector<AlternationWitness<Real>> const& candidates)
		-> std::optional<AlternationWitness<Real>> {
	auto best = candidates.end();
	for (auto iterator = candidates.begin(); iterator != candidates.end();
	     ++iterator) {
		if (iterator->sign() == ErrorSign::Inconclusive) {
			continue;
		}
		if (best == candidates.end() ||
		    std::abs(iterator->sample_error()) > std::abs(best->sample_error()) ||
		    (std::abs(iterator->sample_error()) == std::abs(best->sample_error()) &&
		     iterator->magnitude_lower_bound() > best->magnitude_lower_bound()) ||
		    (std::abs(iterator->sample_error()) == std::abs(best->sample_error()) &&
		     iterator->magnitude_lower_bound() == best->magnitude_lower_bound() &&
		     iterator->point() < best->point())) {
			best = iterator;
		}
	}
	if (best == candidates.end()) {
		return std::nullopt;
	}
	return *best;
}

/** @brief Execute the certified exchange with one statically dispatched target.
 */
template <critical_point::interval_real Real, typename Function>
	requires CertifyingRemezFunction<Function, Real>
[[nodiscard]] auto run_remez(Function const& function,
                             int degree,
                             RemezDomainMap<Real> const& domain_map,
                             RemezConfig<Real> const& config)
		-> std::expected<RemezReport<Real>, RemezFailure> {
	auto make_report = [](RemezPolynomial<Real> polynomial,
	                      std::vector<AlternationWitness<Real>> alternation,
	                      Real lower_bound, Real upper_bound,
	                      RemezTermination termination,
	                      std::optional<RemezProofKind> proof_kind,
	                      std::size_t iterations, RemezWork work,
	                      std::optional<critical_point::RootIsolationReport<Real>>
	                          root_isolation,
	                      RemezConfig<Real> report_config)
			-> std::expected<RemezReport<Real>, RemezFailure> {
		return RemezReportFactory::create(
				std::move(polynomial), std::move(alternation), lower_bound, upper_bound,
				termination, proof_kind, iterations, work, std::move(root_isolation),
				std::move(report_config));
	};
	auto resources = detail::admit_alternation_system<Real>(degree, config);
	if (!resources) {
		return std::unexpected(resources.error());
	}
	auto initial_references =
			detail::initial_references(resources->reference_count, domain_map);
	if (!initial_references) {
		return std::unexpected(initial_references.error());
	}
	auto const& domain = domain_map.domain();
	auto references = std::move(*initial_references);
	auto point_evaluations = std::size_t{};
	auto interval_evaluations = std::size_t{};

	for (std::size_t iteration = 1; iteration <= config.max_iterations();
	     ++iteration) {
		auto iterate = detail::solve_alternation_system_mapped<Real>(
				function, degree, domain_map, references, config);
		if (!iterate) {
			return std::unexpected(iterate.error());
		}
		point_evaluations += references.size();
		auto const polynomial = iterate->polynomial();
		auto error = [&function,
		              polynomial]<typename Scalar>(Scalar const& point) -> Scalar {
			auto const target_value = Scalar{std::invoke(function, point)};
			return Scalar{target_value - polynomial.evaluate(point)};
		};
		auto derivatives = critical_point::make_interval_derivatives<1, 2>(error);
		auto first_derivative = [&](critical_point::interval_t<Real> const& value)
				-> critical_point::ContractorEvaluation<Real> {
			return derivatives.template evaluate<1>(value).transform_error(
					detail::derivative_error);
		};
		auto second_derivative = [&](critical_point::interval_t<Real> const& value)
				-> critical_point::ContractorEvaluation<Real> {
			return derivatives.template evaluate<2>(value).transform_error(
					detail::derivative_error);
		};
		auto const midpoint = critical_point::qi::midpoint(domain);
		auto const midpoint_interval =
				critical_point::interval_t<Real>::point(midpoint);
		auto midpoint_error =
				detail::interval_value<Real>(error, midpoint_interval);
		auto midpoint_first = derivatives.template evaluate<1>(midpoint_interval);
		auto whole_second = derivatives.template evaluate<2>(domain);
		interval_evaluations += 3;
		if (!midpoint_error) {
			return std::unexpected(midpoint_error.error());
		}
		if (!midpoint_first || !whole_second) {
			if (config.verbose()) {
				spdlog::info(
						"Remez Taylor derivative failure: e'(mid)={}, "
						"e''(domain)={}",
						midpoint_first ? -1 : static_cast<int>(midpoint_first.error()),
						whole_second ? -1 : static_cast<int>(whole_second.error()));
			}
			auto const derivative_failure =
					!midpoint_first ? midpoint_first.error() : whole_second.error();
			return std::unexpected(
					detail::root_failure(detail::derivative_error(derivative_failure)));
		}
		auto taylor_upper = [&]() -> std::expected<Real, RemezFailure> {
			auto rounding = critical_point::qi::scoped_rounding::create();
			if (!rounding) {
				return std::unexpected(RemezFailure::DirectedRoundingFailure);
			}
			auto const displacement = domain - midpoint;
			auto const image = *midpoint_error + (*midpoint_first * displacement) +
			                   Real{0.5} * (*whole_second *
			                                critical_point::qi::square(displacement));
			auto const upper = std::max(std::abs(image.lower_unchecked()),
			                            std::abs(image.upper_unchecked()));
			if (!std::isfinite(upper)) {
				return std::unexpected(RemezFailure::InvalidIntervalEnclosure);
			}
			return upper;
		}();
		if (!taylor_upper) {
			return std::unexpected(taylor_upper.error());
		}
		if (config.verbose()) {
			spdlog::info(
					"Remez Taylor bound: e(mid)=[{},{}], e'(mid)=[{},{}], "
					"e''(domain)=[{},{}], U={}",
					midpoint_error->lower_unchecked(), midpoint_error->upper_unchecked(),
					midpoint_first->lower_unchecked(), midpoint_first->upper_unchecked(),
					whole_second->lower_unchecked(), whole_second->upper_unchecked(),
					*taylor_upper);
		}
		auto taylor_gap =
				RemezGapCertificate<Real>::create(Real{}, *taylor_upper, config);
		if (!taylor_gap) {
			return std::unexpected(taylor_gap.error());
		}
		if (taylor_gap->certified()) {
			return make_report(
					polynomial, {}, Real{}, *taylor_upper, RemezTermination::Certified,
					RemezProofKind::ExactZeroGlobalBound, iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::nullopt, config);
		}
		auto roots = critical_point::isolate_roots<Real>(
				domain, first_derivative, second_derivative, config.root_isolation());
		if (!roots) {
			if (config.verbose()) {
				spdlog::info("Remez stationary isolation failed: {}",
				             static_cast<int>(roots.error()));
			}
			return std::unexpected(detail::root_failure(roots.error()));
		}
		auto evidence =
				detail::collect_global_evidence(error, domain, *roots, config);
		if (!evidence) {
			return std::unexpected(evidence.error());
		}
		point_evaluations += evidence->point_evaluations;
		interval_evaluations += evidence->interval_evaluations;
		auto alternation = detail::reference_witnesses(
				error, references, point_evaluations, interval_evaluations);
		if (!alternation) {
			return std::unexpected(alternation.error());
		}
		auto const has_alternation = detail::strict_alternation<Real>(*alternation);
		auto lower = Real{};
		if (has_alternation) {
			lower = std::ranges::min(*alternation, {},
			                         &AlternationWitness<Real>::magnitude_lower_bound)
			            .magnitude_lower_bound();
		}
		auto const upper = evidence->upper_bound;
		if (!std::isfinite(lower) || !std::isfinite(upper) || lower > upper) {
			return std::unexpected(RemezFailure::ArithmeticInvariantFailure);
		}
		auto gap_certificate =
				RemezGapCertificate<Real>::create(lower, upper, config);
		auto exact_zero_gap = RemezGapCertificate<Real>::create(
				Real{}, evidence->whole_domain_upper, config);
		if (!gap_certificate || !exact_zero_gap) {
			return std::unexpected(!gap_certificate ? gap_certificate.error()
			                                        : exact_zero_gap.error());
		}
		auto const root_complete =
				roots->termination() == critical_point::IsolationTermination::Complete;
		auto const exact_zero = root_complete && exact_zero_gap->certified();
		auto const ordinary_certified =
				root_complete && has_alternation &&
				alternation->size() == resources->reference_count &&
				gap_certificate->certified();
		if (exact_zero || ordinary_certified) {
			auto proof = exact_zero ? RemezProofKind::ExactZeroGlobalBound
			                        : RemezProofKind::StrictAlternation;
			auto proof_points = exact_zero ? std::vector<AlternationWitness<Real>>{}
			                               : std::move(*alternation);
			auto proof_lower = exact_zero ? Real{} : lower;
			auto proof_upper = exact_zero ? evidence->whole_domain_upper : upper;
			return make_report(
					polynomial, std::move(proof_points), proof_lower, proof_upper,
					RemezTermination::Certified, proof, iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::move(*roots), config);
		}
		if (iteration == config.max_iterations()) {
			auto const termination =
					root_complete ? RemezTermination::IterationLimit
					              : RemezTermination::StationaryIsolationIncomplete;
			return make_report(
					polynomial,
					has_alternation ? std::move(*alternation)
					                : std::vector<AlternationWitness<Real>>{},
					lower, upper, termination, std::nullopt, iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::move(*roots), config);
		}

		auto exchange_sample =
				detail::strongest_candidate<Real>(evidence->candidates);
		if (!exchange_sample) {
			return make_report(
					polynomial, {}, lower, upper,
					root_complete ? RemezTermination::InsufficientAlternation
					              : RemezTermination::StationaryIsolationIncomplete,
					std::nullopt, iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::move(*roots), config);
		}
		if (!has_alternation) {
			auto exchanged = first_exchange<Real>(
					references, exchange_sample->point(), references.size());
			if (!exchanged) {
				return make_report(
						polynomial, {}, lower, upper,
						root_complete ? RemezTermination::InsufficientAlternation
						              : RemezTermination::StationaryIsolationIncomplete,
						std::nullopt, iteration,
						RemezWork{iteration, point_evaluations, interval_evaluations},
						std::move(*roots), config);
			}
			references = std::move(*exchanged);
			continue;
		}
		auto candidates = std::move(evidence->candidates);
		candidates.insert(candidates.end(), alternation->begin(),
		                  alternation->end());
		auto exchanged = exchange_alternation<Real>(candidates, *exchange_sample,
		                                            references.size());
		if (!exchanged) {
			return make_report(
					polynomial, std::move(*alternation), lower, upper,
					root_complete ? RemezTermination::InsufficientAlternation
					              : RemezTermination::StationaryIsolationIncomplete,
					std::nullopt, iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::move(*roots), config);
		}
		references = *exchanged |
		             std::views::transform(&AlternationWitness<Real>::point) |
		             std::ranges::to<std::vector<Real>>();
		if (config.verbose()) {
			spdlog::info("Remez exchange {}: L={}, U={}, gap={}", iteration, lower,
			             upper, gap_certificate->gap_upper_bound());
		}
	}
	return std::unexpected(RemezFailure::ArithmeticInvariantFailure);
}
}  // namespace detail

/** @brief Run certified Remez with an owned affine domain map. */
template <critical_point::interval_real Real, typename Function>
	requires OwnableCertifyingRemezFunction<Function, Real>
[[nodiscard]] auto remez_approximation(Function&& function,
                                       int degree,
                                       RemezDomainMap<Real> domain_map,
                                       RemezConfig<Real> const& config = {})
		-> std::expected<RemezReport<Real>, RemezFailure> {
	try {
		using stored_type = std::remove_cvref_t<Function>;
		auto stored = stored_type{std::forward<Function>(function)};
		return detail::run_remez<Real>(stored, degree, domain_map, config);
	} catch (std::bad_alloc const&) {
		return std::unexpected(RemezFailure::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(RemezFailure::AllocationFailure);
	}
}

/** @brief Compute one certified Remez approximation with an owned callable. */
template <critical_point::interval_real Real, typename Function>
	requires OwnableCertifyingRemezFunction<Function, Real>
[[nodiscard]] auto remez_approximation(
		Function&& function,
		int degree,
		critical_point::interval_t<Real> const& domain =
				critical_point::interval_t<Real>{Real{-1}, Real{1}},
		RemezConfig<Real> const& config = {})
		-> std::expected<RemezReport<Real>, RemezFailure> {
	auto domain_map = RemezDomainMap<Real>::create(domain);
	if (!domain_map) {
		return std::unexpected(domain_map.error());
	}
	return remez_approximation<Real>(std::forward<Function>(function), degree,
	                                 std::move(*domain_map), config);
}

/** @brief Configured functional facade for certified Remez approximation. */
template <critical_point::interval_real Real>
class RemezApproximation final {
 public:
	explicit RemezApproximation(RemezConfig<Real> config = {})
			: config_{std::move(config)} {}

	template <typename Function>
		requires OwnableCertifyingRemezFunction<Function, Real>
	[[nodiscard]] auto approximate(Function&& function,
	                               int degree,
	                               RemezDomainMap<Real> domain_map) const
			-> std::expected<RemezReport<Real>, RemezFailure> {
		return remez_approximation<Real>(std::forward<Function>(function), degree,
		                                 std::move(domain_map), config_);
	}

	template <typename Function>
		requires OwnableCertifyingRemezFunction<Function, Real>
	[[nodiscard]] auto approximate(
			Function&& function,
			int degree,
			critical_point::interval_t<Real> const& domain =
					critical_point::interval_t<Real>{Real{-1}, Real{1}}) const
			-> std::expected<RemezReport<Real>, RemezFailure> {
		return remez_approximation<Real>(std::forward<Function>(function), degree,
		                                 domain, config_);
	}

	[[nodiscard]] auto config() const noexcept -> RemezConfig<Real> const& {
		return config_;
	}

 private:
	RemezConfig<Real> config_;
};

}  // namespace qsp_tools::remez
