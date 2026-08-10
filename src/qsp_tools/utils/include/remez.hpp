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
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include <spdlog/spdlog.h>
#include <autodiff/forward/dual.hpp>
#include <Eigen/Eigen>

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
	RankDeficientSystem,
	SolveResidualTooLarge,
	NonFiniteIterate,
	ExchangeFailure,
	ArithmeticInvariantFailure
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
	Real absolute_tolerance{Real{1e-12}};
	Real relative_tolerance{Real{1e-12}};
	std::size_t max_iterations{100};
	Real qr_rank_tolerance{std::sqrt(std::numeric_limits<Real>::epsilon())};
	Real solve_residual_tolerance{Real{1e-10}};
	std::size_t exchange_grid_size{129};
	critical_point::RootIsolationConfig<Real> root_isolation{};
	bool verbose{false};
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
		    options.exchange_grid_size < 2 ||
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

 private:
	explicit RemezConfig(RemezOptions<Real> options)
			: options_{std::move(options)} {}
	RemezOptions<Real> options_{};
};

namespace detail {
template <typename Function, typename Real>
using maximum_interval_dual =
		autodiff::HigherOrderDual<2, critical_point::interval_t<Real>>;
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
		std::copy_constructible<std::remove_cvref_t<Function>> &&
		requires(Function const& function,
             Real point,
             critical_point::interval_t<Real> interval,
             detail::maximum_interval_dual<Function, Real> dual) {
			{ std::invoke(function, point) } -> std::convertible_to<Real>;
			{
				std::invoke(function, interval)
			} -> std::same_as<critical_point::interval_t<Real>>;
			{
				std::invoke(function, dual)
			} -> std::same_as<detail::maximum_interval_dual<Function, Real>>;
		};

/** @brief Factory-owned proof that a callable has every certifying capability.
 */
template <critical_point::interval_real Real, typename Function>
class CertifiedRemezTarget;

template <critical_point::interval_real Real, typename Function>
	requires CertifyingRemezFunction<Function, Real>
class CertifiedRemezTarget<Real, Function> {
 public:
	using real_type = Real;

	template <typename Argument>
	[[nodiscard]] auto evaluate_unchecked(Argument const& value) const {
		return Argument{std::invoke(function_, value)};
	}

 private:
	template <critical_point::interval_real RequestedReal, typename Requested>
		requires CertifyingRemezFunction<std::decay_t<Requested>, RequestedReal>
	friend auto make_certified_target(Requested&& function);

	explicit CertifiedRemezTarget(Function function)
			: function_{std::move(function)} {}
	Function function_;
};

/** @brief Seal one coherent callback as a certifying Remez target. */
template <critical_point::interval_real Real, typename Function>
	requires CertifyingRemezFunction<std::decay_t<Function>, Real>
[[nodiscard]] auto make_certified_target(Function&& function) {
	using target_type = CertifiedRemezTarget<Real, std::decay_t<Function>>;
	return target_type{std::forward<Function>(function)};
}

/** @brief Domain-aware Chebyshev polynomial retained by a report. */
template <critical_point::interval_real Real>
class RemezPolynomial {
 public:
	using vector_type = Eigen::Matrix<Real, Eigen::Dynamic, 1>;

	RemezPolynomial(vector_type coefficients,
	                critical_point::interval_t<Real> domain)
			: coefficients_{std::move(coefficients)}, domain_{domain} {}

	[[nodiscard]] auto coefficients() const noexcept -> vector_type const& {
		return coefficients_;
	}
	[[nodiscard]] auto domain() const noexcept
			-> critical_point::interval_t<Real> const& {
		return domain_;
	}

	template <typename Scalar>
	[[nodiscard]] auto evaluate(Scalar const& value) const {
		auto const a = domain_.lower_unchecked();
		auto const b = domain_.upper_unchecked();
		Scalar const standard{(Scalar{Real{2}} * value - Scalar{a + b}) /
		                      Scalar{b - a}};
		return chebyshev::evaluate_chebyshev(coefficients_, standard);
	}

 private:
	vector_type coefficients_;
	critical_point::interval_t<Real> domain_;
};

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
		    !std::isfinite(error.upper_unchecked())) {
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

/** @brief Immutable evidence-bearing outcome of a valid Remez run. */
template <critical_point::interval_real Real>
class RemezReport {
 public:
	RemezReport(
			RemezPolynomial<Real> polynomial,
			std::vector<AlternationWitness<Real>> alternation,
			Real lower_bound,
			Real upper_bound,
			RemezRigor rigor,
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
				gap_{upper_bound - lower_bound},
				rigor_{rigor},
				termination_{termination},
				proof_kind_{proof_kind},
				iterations_{iterations},
				work_{work},
				root_isolation_{std::move(root_isolation)},
				config_{std::move(config)} {}

	[[nodiscard]] auto polynomial() const noexcept
			-> RemezPolynomial<Real> const& {
		return polynomial_;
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
	[[nodiscard]] auto gap() const noexcept -> Real { return gap_; }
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
	RemezPolynomial<Real> polynomial_;
	std::vector<AlternationWitness<Real>> alternation_;
	Real lower_bound_{};
	Real upper_bound_{};
	Real gap_{};
	RemezRigor rigor_{};
	RemezTermination termination_{};
	std::optional<RemezProofKind> proof_kind_;
	std::size_t iterations_{};
	RemezWork work_;
	std::optional<critical_point::RootIsolationReport<Real>> root_isolation_;
	RemezConfig<Real> config_;
};

namespace detail {
template <critical_point::interval_real Real>
[[nodiscard]] auto valid_domain(critical_point::interval_t<Real> const& domain)
		-> bool {
	return !domain.is_empty() && std::isfinite(domain.lower_unchecked()) &&
	       std::isfinite(domain.upper_unchecked()) &&
	       domain.lower_unchecked() < domain.upper_unchecked();
}

template <critical_point::interval_real Real, typename Function>
[[nodiscard]] auto point_value(
		CertifiedRemezTarget<Real, Function> const& target,
		Real point) -> std::expected<Real, RemezFailure> {
	try {
		auto const value = static_cast<Real>(target.evaluate_unchecked(point));
		if (!std::isfinite(value)) {
			return std::unexpected(RemezFailure::NonFiniteTargetValue);
		}
		return value;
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
[[nodiscard]] auto gap_limit(RemezConfig<Real> const& config, Real upper)
		-> Real {
	return config.absolute_tolerance() + config.relative_tolerance() * upper;
}

class NearestRoundingGuard {
 public:
	[[nodiscard]] static auto create()
			-> std::expected<NearestRoundingGuard, RemezFailure> {
		auto const previous_mode = std::fegetround();
		if (previous_mode == -1 || std::fesetround(FE_TONEAREST) != 0) {
			return std::unexpected(RemezFailure::RoundingModeFailure);
		}
		return NearestRoundingGuard{previous_mode};
	}

	~NearestRoundingGuard() noexcept {
		if (active_) {
			static_cast<void>(std::fesetround(previous_mode_));
		}
	}

	NearestRoundingGuard(NearestRoundingGuard const&) = delete;
	auto operator=(NearestRoundingGuard const&) -> NearestRoundingGuard& = delete;
	NearestRoundingGuard(NearestRoundingGuard&& other) noexcept
			: previous_mode_{other.previous_mode_}, active_{other.active_} {
		other.active_ = false;
	}
	auto operator=(NearestRoundingGuard&&) -> NearestRoundingGuard& = delete;

 private:
	explicit NearestRoundingGuard(int previous_mode) noexcept
			: previous_mode_{previous_mode}, active_{true} {}

	int previous_mode_{};
	bool active_{};
};

template <critical_point::interval_real Real>
[[nodiscard]] auto initial_references(
		int degree,
		critical_point::interval_t<Real> const& domain) -> std::vector<Real> {
	auto points = std::vector<Real>{};
	auto const count = static_cast<std::size_t>(degree) + 2;
	points.reserve(count);
	for (std::size_t i = 0; i < count; ++i) {
		auto const standard =
				-std::cos(std::numbers::pi_v<Real> * static_cast<Real>(i) /
		              static_cast<Real>(count - 1));
		points.push_back(
				(domain.lower_unchecked() + domain.upper_unchecked() +
		     standard * (domain.upper_unchecked() - domain.lower_unchecked())) /
				Real{2});
	}
	return points;
}
}  // namespace detail

/** @brief Solve one validated Chebyshev alternation system under
 * round-to-nearest. */
template <critical_point::interval_real Real, typename Function>
[[nodiscard]] auto solve_alternation_system(
		CertifiedRemezTarget<Real, Function> const& target,
		int degree,
		critical_point::interval_t<Real> const& domain,
		std::vector<Real> const& references,
		RemezConfig<Real> const& config)
		-> std::expected<RemezIterate<Real>, RemezFailure> {
	if (degree < 0) {
		return std::unexpected(RemezFailure::InvalidDegree);
	}
	if (!detail::valid_domain(domain)) {
		return std::unexpected(RemezFailure::InvalidDomain);
	}
	if (references.size() != static_cast<std::size_t>(degree) + 2 ||
	    !std::ranges::all_of(references,
	                         [](Real point) { return std::isfinite(point); }) ||
	    !std::ranges::all_of(references,
	                         [&](Real point) {
														 return point >= domain.lower_unchecked() &&
		                                point <= domain.upper_unchecked();
													 }) ||
	    std::ranges::adjacent_find(references, std::greater_equal{}) !=
	        references.end()) {
		return std::unexpected(RemezFailure::InvalidReferenceSet);
	}
	auto rounding = detail::NearestRoundingGuard::create();
	if (!rounding) {
		return std::unexpected(rounding.error());
	}

	auto const size = static_cast<Eigen::Index>(references.size());
	Eigen::Matrix<Real, Eigen::Dynamic, Eigen::Dynamic> matrix =
			Eigen::Matrix<Real, Eigen::Dynamic, Eigen::Dynamic>::Zero(size, size);
	Eigen::Matrix<Real, Eigen::Dynamic, 1> values =
			Eigen::Matrix<Real, Eigen::Dynamic, 1>::Zero(size);
	for (Eigen::Index row = 0; row < size; ++row) {
		auto const point = references[static_cast<std::size_t>(row)];
		auto const standard = (Real{2} * point - domain.lower_unchecked() -
		                       domain.upper_unchecked()) /
		                      (domain.upper_unchecked() - domain.lower_unchecked());
		for (Eigen::Index order = 0; order < size - 1; ++order) {
			matrix(row, order) =
					chebyshev::chebyshev_t(static_cast<std::size_t>(order), standard);
		}
		matrix(row, size - 1) = row % 2 == 0 ? Real{1} : Real{-1};
		auto value = detail::point_value(target, point);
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
	return RemezIterate<Real>{
			RemezPolynomial<Real>{std::move(coefficients), domain},
			solution(size - 1)};
}

/** @brief Deterministic first exchange for a solved zero-amplitude seed. */
template <critical_point::interval_real Real>
[[nodiscard]] auto first_exchange(std::vector<Real> const& references,
                                  Real global_extremum,
                                  std::size_t required)
		-> std::expected<std::vector<Real>, RemezFailure> {
	if (required == 0 || references.size() != required ||
	    !std::isfinite(global_extremum) ||
	    std::ranges::adjacent_find(references, std::greater_equal{}) !=
	        references.end() ||
	    std::ranges::find(references, global_extremum) != references.end()) {
		return std::unexpected(RemezFailure::ExchangeFailure);
	}
	auto candidates = std::vector<Real>{references.begin(), references.end()};
	candidates.push_back(global_extremum);
	std::ranges::sort(candidates);
	auto const global = static_cast<std::size_t>(
			std::ranges::find(candidates, global_extremum) - candidates.begin());
	auto best_begin = std::optional<std::size_t>{};
	auto best_span = Real{-1};
	for (std::size_t begin = 0; begin + required <= candidates.size(); ++begin) {
		auto const end = begin + required;
		if (global < begin || global >= end) {
			continue;
		}
		auto const span = candidates[end - 1] - candidates[begin];
		if (!best_begin || span > best_span) {
			best_begin = begin;
			best_span = span;
		}
	}
	if (!best_begin) {
		return std::unexpected(RemezFailure::ExchangeFailure);
	}
	return std::vector<Real>{
			candidates.begin() + static_cast<std::ptrdiff_t>(*best_begin),
			candidates.begin() + static_cast<std::ptrdiff_t>(*best_begin + required)};
}

/**
 * @brief Pure full exchange: insert global, collapse sign runs, select a
 * window.
 */
template <critical_point::interval_real Real>
[[nodiscard]] auto exchange_alternation(
		std::vector<AlternationWitness<Real>> const& extrema,
		AlternationWitness<Real> const& global_extremum,
		std::size_t required)
		-> std::expected<std::vector<AlternationWitness<Real>>, RemezFailure> {
	if (required == 0 || global_extremum.sign() == ErrorSign::Inconclusive) {
		return std::unexpected(RemezFailure::ExchangeFailure);
	}
	auto candidates = std::vector<AlternationWitness<Real>>{};
	candidates.reserve(extrema.size() + 1);
	for (auto const& candidate : extrema) {
		if (candidate.sign() != ErrorSign::Inconclusive &&
		    candidate.point() != global_extremum.point()) {
			candidates.push_back(candidate);
		}
	}
	candidates.push_back(global_extremum);
	std::ranges::sort(candidates, {}, &AlternationWitness<Real>::point);

	auto collapsed = std::vector<AlternationWitness<Real>>{};
	auto inserted_retained = false;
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
		if (incoming.point() == global_extremum.point()) {
			return true;
		}
		if (retained.point() == global_extremum.point()) {
			return false;
		}
		if (incoming.endpoint() != retained.endpoint()) {
			return incoming.endpoint();
		}
		return incoming.point() < retained.point();
	};
	for (auto const& candidate : candidates) {
		if (collapsed.empty() || collapsed.back().sign() != candidate.sign()) {
			collapsed.push_back(candidate);
			continue;
		}
		if (prefer(candidate, collapsed.back())) {
			collapsed.back() = candidate;
		}
	}
	inserted_retained =
			std::ranges::find(collapsed, global_extremum.point(),
	                      &AlternationWitness<Real>::point) != collapsed.end();
	if (!inserted_retained || collapsed.size() < required) {
		return std::unexpected(RemezFailure::ExchangeFailure);
	}

	auto const global = static_cast<std::size_t>(
			std::ranges::find(collapsed, global_extremum.point(),
	                      &AlternationWitness<Real>::point) -
			collapsed.begin());
	auto best_begin = std::optional<std::size_t>{};
	auto best_minimum = Real{-1};
	auto best_endpoints = std::size_t{};
	for (std::size_t begin = 0; begin + required <= collapsed.size(); ++begin) {
		auto const end = begin + required;
		if (global < begin || global >= end) {
			continue;
		}
		auto minimum = std::numeric_limits<Real>::infinity();
		auto endpoints = std::size_t{};
		for (std::size_t index = begin; index < end; ++index) {
			minimum = std::min(minimum, collapsed[index].magnitude_lower_bound());
			endpoints += collapsed[index].endpoint() ? 1 : 0;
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
	return std::vector<AlternationWitness<Real>>{
			collapsed.begin() + static_cast<std::ptrdiff_t>(*best_begin),
			collapsed.begin() + static_cast<std::ptrdiff_t>(*best_begin + required)};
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
		auto candidate = make_witness(error, critical_point::qi::midpoint(box),
		                              *image, false, result.point_evaluations);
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
		auto const point = domain.lower_unchecked() +
		                   (domain.upper_unchecked() - domain.lower_unchecked()) *
		                       static_cast<Real>(i) /
		                       static_cast<Real>(config.exchange_grid_size());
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
		    iterator->magnitude_upper_bound() > best->magnitude_upper_bound() ||
		    (iterator->magnitude_upper_bound() == best->magnitude_upper_bound() &&
		     std::abs(iterator->sample_error()) > std::abs(best->sample_error())) ||
		    (iterator->magnitude_upper_bound() == best->magnitude_upper_bound() &&
		     std::abs(iterator->sample_error()) == std::abs(best->sample_error()) &&
		     iterator->point() < best->point())) {
			best = iterator;
		}
	}
	if (best == candidates.end()) {
		return std::nullopt;
	}
	return *best;
}
}  // namespace detail

/** @brief Run certified Remez exchange and retain its complete last evidence.
 */
template <critical_point::interval_real Real, typename Function>
[[nodiscard]] auto remez_approximation(
		CertifiedRemezTarget<Real, Function> const& target,
		int degree,
		critical_point::interval_t<Real> const& domain = {-1, 1},
		RemezConfig<Real> const& config = {})
		-> std::expected<RemezReport<Real>, RemezFailure> {
	if (degree < 0) {
		return std::unexpected(RemezFailure::InvalidDegree);
	}
	if (!detail::valid_domain(domain)) {
		return std::unexpected(RemezFailure::InvalidDomain);
	}
	auto references = detail::initial_references(degree, domain);
	auto point_evaluations = std::size_t{};
	auto interval_evaluations = std::size_t{};

	for (std::size_t iteration = 1; iteration <= config.max_iterations();
	     ++iteration) {
		auto iterate =
				solve_alternation_system(target, degree, domain, references, config);
		if (!iterate) {
			return std::unexpected(iterate.error());
		}
		point_evaluations += references.size();
		auto const polynomial = iterate->polynomial();
		auto error = [target,
		              polynomial]<typename Scalar>(Scalar const& point) -> Scalar {
			return Scalar{target.evaluate_unchecked(point) -
			              polynomial.evaluate(point)};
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
			return std::unexpected(RemezFailure::RootIsolationFailure);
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
		if (*taylor_upper <= detail::gap_limit(config, *taylor_upper)) {
			return RemezReport<Real>{
					polynomial,
					{},
					Real{},
					*taylor_upper,
					RemezRigor::Rigorous,
					RemezTermination::Certified,
					RemezProofKind::ExactZeroGlobalBound,
					iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::nullopt,
					config};
		}
		auto roots = critical_point::isolate_roots<Real>(
				domain, first_derivative, second_derivative, config.root_isolation());
		if (!roots) {
			if (config.verbose()) {
				spdlog::info("Remez stationary isolation failed: {}",
				             static_cast<int>(roots.error()));
			}
			return std::unexpected(RemezFailure::RootIsolationFailure);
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
		auto const gap = upper - lower;
		auto const exact_zero =
				evidence->whole_domain_upper <=
				detail::gap_limit(config, evidence->whole_domain_upper);
		auto const root_complete =
				roots->termination() == critical_point::IsolationTermination::Complete;
		auto const ordinary_certified =
				root_complete && has_alternation &&
				alternation->size() == static_cast<std::size_t>(degree) + 2 &&
				gap <= detail::gap_limit(config, upper);
		if (exact_zero || ordinary_certified) {
			auto proof = exact_zero ? RemezProofKind::ExactZeroGlobalBound
			                        : RemezProofKind::StrictAlternation;
			auto proof_points = exact_zero ? std::vector<AlternationWitness<Real>>{}
			                               : std::move(*alternation);
			auto proof_lower = exact_zero ? Real{} : lower;
			auto proof_upper = exact_zero ? evidence->whole_domain_upper : upper;
			return RemezReport<Real>{
					polynomial,
					std::move(proof_points),
					proof_lower,
					proof_upper,
					RemezRigor::Rigorous,
					RemezTermination::Certified,
					proof,
					iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::move(*roots),
					config};
		}
		if (iteration == config.max_iterations()) {
			auto const termination =
					root_complete ? RemezTermination::IterationLimit
												: RemezTermination::StationaryIsolationIncomplete;
			return RemezReport<Real>{
					polynomial,
					has_alternation ? std::move(*alternation)
													: std::vector<AlternationWitness<Real>>{},
					lower,
					upper,
					RemezRigor::Rigorous,
					termination,
					std::nullopt,
					iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::move(*roots),
					config};
		}

		auto global = detail::strongest_candidate<Real>(evidence->candidates);
		if (!global) {
			return RemezReport<Real>{
					polynomial,
					{},
					lower,
					upper,
					RemezRigor::Rigorous,
					root_complete ? RemezTermination::InsufficientAlternation
												: RemezTermination::StationaryIsolationIncomplete,
					std::nullopt,
					iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::move(*roots),
					config};
		}
		if (!has_alternation) {
			auto exchanged =
					first_exchange<Real>(references, global->point(), references.size());
			if (!exchanged) {
				return RemezReport<Real>{
						polynomial,
						{},
						lower,
						upper,
						RemezRigor::Rigorous,
						RemezTermination::InsufficientAlternation,
						std::nullopt,
						iteration,
						RemezWork{iteration, point_evaluations, interval_evaluations},
						std::move(*roots),
						config};
			}
			references = std::move(*exchanged);
			continue;
		}
		auto candidates = std::move(evidence->candidates);
		candidates.insert(candidates.end(), alternation->begin(),
		                  alternation->end());
		auto exchanged =
				exchange_alternation<Real>(candidates, *global, references.size());
		if (!exchanged) {
			return RemezReport<Real>{
					polynomial,
					std::move(*alternation),
					lower,
					upper,
					RemezRigor::Rigorous,
					RemezTermination::InsufficientAlternation,
					std::nullopt,
					iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::move(*roots),
					config};
		}
		references = *exchanged |
		             std::views::transform(&AlternationWitness<Real>::point) |
		             std::ranges::to<std::vector<Real>>();
		if (config.verbose()) {
			spdlog::info("Remez exchange {}: L={}, U={}, gap={}", iteration, lower,
			             upper, gap);
		}
	}
	return std::unexpected(RemezFailure::ArithmeticInvariantFailure);
}

}  // namespace qsp_tools::remez
