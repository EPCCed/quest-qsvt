//
// Certified supremum-norm evidence for complex polynomial discs.
//
#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <intervals.hpp>

#include "detail/graph_execution.hpp"
#include "polynomial/core.hpp"
#include "qsp_utils_export.hpp"

namespace qsp_tools::polynomial {

/** @brief Typed failures that prevent construction of a rigorous enclosure. */
enum struct SupNormFailure : std::uint8_t {
	InvalidConfiguration,
	InvalidInput,
	NonFiniteCoefficient,
	NonFiniteCenter,
	InvalidRadius,
	InvalidBasisParameters,
	InvalidSupport,
	DirectedRoundingFailure,
	OutwardArithmeticFailure,
	InvalidEnclosure,
	ResourceOverflow,
	AllocationFailure,
	AccountingOverflow,
	UnsupportedCertifiedBasis
};

/** @brief Mathematical meaning of the returned norm bounds. */
enum struct SupNormRigor : std::uint8_t { Exact, OutwardRounded };

/** @brief Closed-form path that completed a certified enclosure. */
enum struct SupNormAnalyticMethod : std::uint8_t {
	Zero,
	Constant,
	PointDisc,
	SingleMonomial
};

/** @brief Why certified disc-norm processing stopped. */
enum struct SupNormTermination : std::uint8_t {
	LaurentPole,
	AnalyticCompletion,
	CertifiedTolerance,
	PrecisionStall,
	MemoryLimit,
	GridLimit,
	RefinementLimit,
	WorkLimit
};

/** @brief Resource dimension that rejected the next deterministic operation. */
enum struct SupNormResourceKind : std::uint8_t {
	WorkspacePeakBytes,
	LiveArcs,
	GridSize,
	RefinementCount,
	AdaptiveWork
};

namespace detail {
class DiscNormResourceSelector;
}

/** @brief Inclusive enclosure of one prospective total-resource requirement. */
class SupNormResourceRequirement {
 public:
	[[nodiscard]] static constexpr auto exact(std::size_t value) noexcept
			-> SupNormResourceRequirement {
		return SupNormResourceRequirement{value, std::optional{value}};
	}
	[[nodiscard]] static constexpr auto at_least(std::size_t lower_bound) noexcept
			-> SupNormResourceRequirement {
		return SupNormResourceRequirement{lower_bound, std::nullopt};
	}
	[[nodiscard]] static constexpr auto enclosed(std::size_t lower_bound,
	                                             std::size_t upper_bound)
			-> std::expected<SupNormResourceRequirement, SupNormFailure> {
		if (lower_bound > upper_bound) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		return SupNormResourceRequirement{lower_bound, std::optional{upper_bound}};
	}

	[[nodiscard]] constexpr auto lower_bound() const noexcept -> std::size_t {
		return lower_bound_;
	}
	[[nodiscard]] constexpr auto upper_bound() const noexcept
			-> std::optional<std::size_t> {
		return upper_bound_;
	}

 private:
	constexpr SupNormResourceRequirement(std::size_t lower_bound,
	                                     std::optional<std::size_t> upper_bound)
			: lower_bound_{lower_bound}, upper_bound_{upper_bound} {}

	std::size_t lower_bound_{};
	std::optional<std::size_t> upper_bound_;
};

/**
 * @brief Immutable evidence for one rejected deterministic resource request.
 *
 * Each applicable dimension retains an inclusive enclosure of the total
 * resource required by the next operation, not an increment. A lower bound
 * above its cap proves rejection; a present upper bound at or below the cap
 * proves clearance. A missing upper bound or cap-overlapping enclosure is
 * inconclusive and may not be skipped in favor of a later limit. The selected
 * lower bound therefore remains future-proof when a later solver phase adds
 * more work. The report gate also proves that current usage agrees with work
 * or memory evidence. Initial/growth-grid and single-refinement transitions
 * are exact where public state determines them. A workspace cap equal to
 * `std::numeric_limits<std::size_t>::max()` explicitly disables only the
 * prospective workspace-admission stage; later arithmetic, allocation, and
 * accounting failures remain typed failures.
 */
class SupNormResourceEvidence {
 public:
	[[nodiscard]] constexpr auto kind() const noexcept -> SupNormResourceKind {
		return kind_;
	}
	[[nodiscard]] constexpr auto current() const noexcept -> std::size_t {
		return current_;
	}
	[[nodiscard]] constexpr auto required_next_lower_bound() const noexcept
			-> std::size_t {
		return required_next_lower_bound_;
	}
	[[nodiscard]] constexpr auto required_next_upper_bound() const noexcept
			-> std::optional<std::size_t> {
		return required_next_upper_bound_;
	}
	[[nodiscard]] constexpr auto workspace_peak_bytes_requirement() const noexcept
			-> std::optional<SupNormResourceRequirement> const& {
		return workspace_peak_bytes_requirement_;
	}
	[[nodiscard]] constexpr auto live_arcs_requirement() const noexcept
			-> std::optional<SupNormResourceRequirement> const& {
		return live_arcs_requirement_;
	}
	[[nodiscard]] constexpr auto grid_size_requirement() const noexcept
			-> std::optional<SupNormResourceRequirement> const& {
		return grid_size_requirement_;
	}
	[[nodiscard]] constexpr auto refinement_count_requirement() const noexcept
			-> std::optional<SupNormResourceRequirement> const& {
		return refinement_count_requirement_;
	}
	[[nodiscard]] constexpr auto adaptive_work_requirement() const noexcept
			-> std::optional<SupNormResourceRequirement> const& {
		return adaptive_work_requirement_;
	}

 private:
	friend class detail::DiscNormResourceSelector;

	constexpr SupNormResourceEvidence(
			SupNormResourceKind kind,
			std::size_t current,
			std::size_t required_next_lower_bound,
			std::optional<std::size_t> required_next_upper_bound,
			std::optional<SupNormResourceRequirement>
					workspace_peak_bytes_requirement,
			std::optional<SupNormResourceRequirement> live_arcs_requirement,
			std::optional<SupNormResourceRequirement> grid_size_requirement,
			std::optional<SupNormResourceRequirement> refinement_count_requirement,
			std::optional<SupNormResourceRequirement> adaptive_work_requirement)
			: kind_{kind},
				current_{current},
				required_next_lower_bound_{required_next_lower_bound},
				required_next_upper_bound_{required_next_upper_bound},
				workspace_peak_bytes_requirement_{workspace_peak_bytes_requirement},
				live_arcs_requirement_{live_arcs_requirement},
				grid_size_requirement_{grid_size_requirement},
				refinement_count_requirement_{refinement_count_requirement},
				adaptive_work_requirement_{adaptive_work_requirement} {}

	SupNormResourceKind kind_{};
	std::size_t current_{};
	std::size_t required_next_lower_bound_{};
	std::optional<std::size_t> required_next_upper_bound_;
	std::optional<SupNormResourceRequirement> workspace_peak_bytes_requirement_;
	std::optional<SupNormResourceRequirement> live_arcs_requirement_;
	std::optional<SupNormResourceRequirement> grid_size_requirement_;
	std::optional<SupNormResourceRequirement> refinement_count_requirement_;
	std::optional<SupNormResourceRequirement> adaptive_work_requirement_;
};

/** @brief Coefficient-discard policy requested by a caller. */
enum struct CoefficientTailPolicy : std::uint8_t { ExactZero, Threshold };

/** @brief Unvalidated options for a certified disc-norm calculation. */
template <quest_qsvt::intervals::production_interval_endpoint Real>
struct SupNormOptions {
	Real absolute_tolerance{static_cast<Real>(1e-12)};
	Real relative_tolerance{static_cast<Real>(1e-12)};
	CoefficientTailPolicy tail_policy{CoefficientTailPolicy::ExactZero};
	Real coefficient_threshold{};
	std::size_t minimum_grid_size{16};
	std::size_t maximum_grid_size{std::size_t{1} << 20U};
	/** MemoryLimit sub-cap for simultaneously retained adaptive arcs. */
	std::size_t maximum_arc_count{std::size_t{1} << 20U};
	std::size_t maximum_refinements{std::size_t{1} << 20U};
	/** Optional adaptive work admitted after the mandatory O(n) baseline. */
	std::size_t maximum_adaptive_work{std::size_t{1} << 30U};
	/**
	 * Logical temporary workspace; excludes the immutable input snapshot.
	 * `size_t::max()` disables prospective workspace-cap admission only.
	 */
	std::size_t maximum_workspace_bytes{std::size_t{1} << 30U};
};

/** @brief Immutable validated configuration for certified disc norms. */
template <quest_qsvt::intervals::production_interval_endpoint Real>
class SupNormConfig {
 public:
	constexpr SupNormConfig() = default;

	[[nodiscard]] static auto create(SupNormOptions<Real> options)
			-> std::expected<SupNormConfig, SupNormFailure> {
		auto const finite_nonnegative = [](Real value) {
			return std::isfinite(value) && value >= Real{};
		};
		auto valid_policy = false;
		switch (options.tail_policy) {
			case CoefficientTailPolicy::ExactZero:
				valid_policy = options.coefficient_threshold == Real{};
				break;
			case CoefficientTailPolicy::Threshold:
				valid_policy = true;
				break;
			default:
				break;
		}
		auto const largest_power_of_two =
				std::bit_floor(std::numeric_limits<std::size_t>::max());
		if (!finite_nonnegative(options.absolute_tolerance) ||
		    !finite_nonnegative(options.relative_tolerance) ||
		    !finite_nonnegative(options.coefficient_threshold) || !valid_policy ||
		    options.minimum_grid_size == 0 ||
		    options.minimum_grid_size > largest_power_of_two) {
			return std::unexpected(options.minimum_grid_size > largest_power_of_two
																 ? SupNormFailure::ResourceOverflow
																 : SupNormFailure::InvalidConfiguration);
		}
		return SupNormConfig{std::move(options)};
	}

	[[nodiscard]] constexpr auto absolute_tolerance() const noexcept -> Real {
		return options_.absolute_tolerance;
	}
	[[nodiscard]] constexpr auto relative_tolerance() const noexcept -> Real {
		return options_.relative_tolerance;
	}
	[[nodiscard]] constexpr auto tail_policy() const noexcept
			-> CoefficientTailPolicy {
		return options_.tail_policy;
	}
	[[nodiscard]] constexpr auto coefficient_threshold() const noexcept -> Real {
		return options_.coefficient_threshold;
	}
	[[nodiscard]] constexpr auto minimum_grid_size() const noexcept
			-> std::size_t {
		return options_.minimum_grid_size;
	}
	[[nodiscard]] constexpr auto maximum_grid_size() const noexcept
			-> std::size_t {
		return options_.maximum_grid_size;
	}
	[[nodiscard]] constexpr auto maximum_arc_count() const noexcept
			-> std::size_t {
		return options_.maximum_arc_count;
	}
	[[nodiscard]] constexpr auto maximum_refinements() const noexcept
			-> std::size_t {
		return options_.maximum_refinements;
	}
	[[nodiscard]] constexpr auto maximum_adaptive_work() const noexcept
			-> std::size_t {
		return options_.maximum_adaptive_work;
	}
	[[nodiscard]] constexpr auto maximum_workspace_bytes() const noexcept
			-> std::size_t {
		return options_.maximum_workspace_bytes;
	}

 private:
	explicit constexpr SupNormConfig(SupNormOptions<Real> options)
			: options_{std::move(options)} {}

	SupNormOptions<Real> options_{};
};

/** @brief Outward evidence for the configured enclosure-gap comparison. */
template <quest_qsvt::intervals::production_interval_endpoint Real>
class SupNormGapCertificate {
 public:
	[[nodiscard]] static auto create(Real lower_bound,
	                                 Real upper_bound,
	                                 SupNormConfig<Real> const& config)
			-> std::expected<SupNormGapCertificate, SupNormFailure> {
		if (!std::isfinite(lower_bound) || !std::isfinite(upper_bound) ||
		    lower_bound < Real{} || lower_bound > upper_bound) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto rounding = quest_qsvt::intervals::scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(SupNormFailure::DirectedRoundingFailure);
		}
		using interval_type = quest_qsvt::intervals::interval<Real>;
		auto const lower = interval_type::point(lower_bound);
		auto const upper = interval_type::point(upper_bound);
		auto const absolute = interval_type::point(config.absolute_tolerance());
		auto const relative = interval_type::point(config.relative_tolerance());
		auto const gap = upper - lower;
		auto const tolerance = absolute + (relative * upper);
		if (gap.is_empty() || tolerance.is_empty() ||
		    !std::isfinite(gap.upper_unchecked()) ||
		    !std::isfinite(tolerance.lower_unchecked())) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		return SupNormGapCertificate{gap.upper_unchecked(),
		                             tolerance.lower_unchecked()};
	}

	[[nodiscard]] constexpr auto gap_upper_bound() const noexcept -> Real {
		return gap_upper_bound_;
	}
	[[nodiscard]] constexpr auto tolerance_lower_bound() const noexcept -> Real {
		return tolerance_lower_bound_;
	}
	[[nodiscard]] constexpr auto certified() const noexcept -> bool {
		return gap_upper_bound_ <= tolerance_lower_bound_;
	}

 private:
	constexpr SupNormGapCertificate(Real gap_upper_bound,
	                                Real tolerance_lower_bound)
			: gap_upper_bound_{gap_upper_bound},
				tolerance_lower_bound_{tolerance_lower_bound} {}

	Real gap_upper_bound_{};
	Real tolerance_lower_bound_{};
};

/** @brief Inclusive exponent range in one coefficient representation. */
class ExponentRange {
 public:
	constexpr ExponentRange(int first_exponent, int last_exponent)
			: first_exponent_{first_exponent}, last_exponent_{last_exponent} {}

	[[nodiscard]] constexpr auto first_exponent() const noexcept -> int {
		return first_exponent_;
	}
	[[nodiscard]] constexpr auto last_exponent() const noexcept -> int {
		return last_exponent_;
	}

 private:
	int first_exponent_{};
	int last_exponent_{};
};

/** @brief Exact nonzero support and its coefficient count. */
class CoefficientSupport {
 public:
	constexpr CoefficientSupport(int first_exponent,
	                             int last_exponent,
	                             std::size_t nonzero_count)
			: range_{first_exponent, last_exponent}, nonzero_count_{nonzero_count} {}

	[[nodiscard]] constexpr auto first_exponent() const noexcept -> int {
		return range_.first_exponent();
	}
	[[nodiscard]] constexpr auto last_exponent() const noexcept -> int {
		return range_.last_exponent();
	}
	[[nodiscard]] constexpr auto nonzero_count() const noexcept -> std::size_t {
		return nonzero_count_;
	}

 private:
	ExponentRange range_;
	std::size_t nonzero_count_{};
};

/** @brief Basis and support provenance retained by a certified result. */
template <quest_qsvt::intervals::production_interval_endpoint Real>
class SupNormSupportEvidence {
 public:
	SupNormSupportEvidence(
			Basis source_basis,
			Basis working_basis,
			BasisParams<Real> source_parameters,
			std::optional<ExponentRange> source_allocated_range,
			std::optional<CoefficientSupport> source_nonzero_support,
			std::optional<CoefficientSupport> converted_nonzero_support,
			std::optional<CoefficientSupport> retained_nonzero_support)
			: source_basis_{source_basis},
				working_basis_{working_basis},
				source_parameters_{source_parameters},
				source_allocated_range_{source_allocated_range},
				source_nonzero_support_{source_nonzero_support},
				converted_nonzero_support_{converted_nonzero_support},
				retained_nonzero_support_{retained_nonzero_support} {}

	[[nodiscard]] constexpr auto source_basis() const noexcept -> Basis {
		return source_basis_;
	}
	[[nodiscard]] constexpr auto working_basis() const noexcept -> Basis {
		return working_basis_;
	}
	[[nodiscard]] constexpr auto source_parameters() const noexcept
			-> BasisParams<Real> const& {
		return source_parameters_;
	}
	[[nodiscard]] auto source_allocated_range() const noexcept
			-> std::optional<ExponentRange> const& {
		return source_allocated_range_;
	}
	[[nodiscard]] auto source_nonzero_support() const noexcept
			-> std::optional<CoefficientSupport> const& {
		return source_nonzero_support_;
	}
	[[nodiscard]] auto converted_nonzero_support() const noexcept
			-> std::optional<CoefficientSupport> const& {
		return converted_nonzero_support_;
	}
	[[nodiscard]] auto retained_nonzero_support() const noexcept
			-> std::optional<CoefficientSupport> const& {
		return retained_nonzero_support_;
	}

 private:
	Basis source_basis_{};
	Basis working_basis_{};
	BasisParams<Real> source_parameters_{};
	std::optional<ExponentRange> source_allocated_range_;
	std::optional<CoefficientSupport> source_nonzero_support_;
	std::optional<CoefficientSupport> converted_nonzero_support_;
	std::optional<CoefficientSupport> retained_nonzero_support_;
};

/** @brief Evidence for exact-zero or threshold coefficient discards. */
template <quest_qsvt::intervals::production_interval_endpoint Real>
class SupNormTailEvidence {
 public:
	SupNormTailEvidence(CoefficientTailPolicy policy,
	                    Real requested_threshold,
	                    bool applied,
	                    std::size_t discarded_coefficient_count,
	                    Real discarded_l1_upper_bound,
	                    Real disc_weighted_upper_bound)
			: policy_{policy},
				requested_threshold_{requested_threshold},
				applied_{applied},
				discarded_coefficient_count_{discarded_coefficient_count},
				discarded_l1_upper_bound_{discarded_l1_upper_bound},
				disc_weighted_upper_bound_{disc_weighted_upper_bound} {}

	[[nodiscard]] constexpr auto policy() const noexcept
			-> CoefficientTailPolicy {
		return policy_;
	}
	[[nodiscard]] constexpr auto requested_threshold() const noexcept -> Real {
		return requested_threshold_;
	}
	[[nodiscard]] constexpr auto applied() const noexcept -> bool {
		return applied_;
	}
	[[nodiscard]] constexpr auto discarded_coefficient_count() const noexcept
			-> std::size_t {
		return discarded_coefficient_count_;
	}
	[[nodiscard]] constexpr auto discarded_l1_upper_bound() const noexcept
			-> Real {
		return discarded_l1_upper_bound_;
	}
	[[nodiscard]] constexpr auto disc_weighted_upper_bound() const noexcept
			-> Real {
		return disc_weighted_upper_bound_;
	}

 private:
	CoefficientTailPolicy policy_{};
	Real requested_threshold_{};
	bool applied_{};
	std::size_t discarded_coefficient_count_{};
	Real discarded_l1_upper_bound_{};
	Real disc_weighted_upper_bound_{};
};

/** @brief Rectangular enclosure of one complex value or point. */
template <quest_qsvt::intervals::production_interval_endpoint Real>
class ComplexRectangle {
 public:
	using interval_type = quest_qsvt::intervals::interval<Real>;

	ComplexRectangle(interval_type real, interval_type imaginary)
			: real_{real}, imaginary_{imaginary} {}

	[[nodiscard]] auto real() const noexcept -> interval_type const& {
		return real_;
	}
	[[nodiscard]] auto imaginary() const noexcept -> interval_type const& {
		return imaginary_;
	}

 private:
	interval_type real_;
	interval_type imaginary_;
};

/** @brief Exact dyadic angle and deterministic lineage of one sample. */
class DyadicAngleProvenance {
 public:
	constexpr DyadicAngleProvenance(std::int64_t numerator,
	                                std::uint32_t denominator_power,
	                                std::uint64_t lineage)
			: numerator_{numerator},
				denominator_power_{denominator_power},
				lineage_{lineage} {}

	[[nodiscard]] constexpr auto numerator() const noexcept -> std::int64_t {
		return numerator_;
	}
	[[nodiscard]] constexpr auto denominator_power() const noexcept
			-> std::uint32_t {
		return denominator_power_;
	}
	[[nodiscard]] constexpr auto lineage() const noexcept -> std::uint64_t {
		return lineage_;
	}

 private:
	std::int64_t numerator_{};
	std::uint32_t denominator_power_{};
	std::uint64_t lineage_{};
};

/** @brief Construction provenance of a deterministic norm witness. */
enum struct SupNormWitnessKind : std::uint8_t {
	CenterPoint,
	DyadicBoundaryPoint,
	AnalyticRadialOutward,
	AnalyticRadialInward
};

/** @brief Certified best-evaluated sample retained as lower-bound evidence. */
template <quest_qsvt::intervals::production_interval_endpoint Real>
class SupNormWitness {
 public:
	[[nodiscard]] static auto center_point(ComplexRectangle<Real> point,
	                                       std::complex<Real> display_point,
	                                       Real magnitude_lower_bound)
			-> SupNormWitness {
		return SupNormWitness{CenterPointProvenance{}, std::move(point),
		                      display_point, magnitude_lower_bound};
	}

	[[nodiscard]] static auto dyadic_boundary(DyadicAngleProvenance angle,
	                                          ComplexRectangle<Real> point,
	                                          std::complex<Real> display_point,
	                                          Real magnitude_lower_bound)
			-> SupNormWitness {
		return SupNormWitness{DyadicBoundaryProvenance{angle}, std::move(point),
		                      display_point, magnitude_lower_bound};
	}

	[[nodiscard]] static auto analytic_radial_outward(
			ComplexRectangle<Real> point,
			std::complex<Real> display_point,
			Real magnitude_lower_bound) -> SupNormWitness {
		return SupNormWitness{AnalyticRadialOutwardProvenance{}, std::move(point),
		                      display_point, magnitude_lower_bound};
	}

	[[nodiscard]] static auto analytic_radial_inward(
			ComplexRectangle<Real> point,
			std::complex<Real> display_point,
			Real magnitude_lower_bound) -> SupNormWitness {
		return SupNormWitness{AnalyticRadialInwardProvenance{}, std::move(point),
		                      display_point, magnitude_lower_bound};
	}

	[[nodiscard]] constexpr auto kind() const noexcept -> SupNormWitnessKind {
		switch (provenance_.index()) {
			case 0:
				return SupNormWitnessKind::CenterPoint;
			case 1:
				return SupNormWitnessKind::DyadicBoundaryPoint;
			case 2:
				return SupNormWitnessKind::AnalyticRadialOutward;
			default:
				return SupNormWitnessKind::AnalyticRadialInward;
		}
	}
	[[nodiscard]] auto angle() const noexcept
			-> std::optional<DyadicAngleProvenance> {
		if (auto const* dyadic =
		        std::get_if<DyadicBoundaryProvenance>(&provenance_)) {
			return dyadic->angle;
		}
		return std::nullopt;
	}
	[[nodiscard]] auto point() const noexcept -> ComplexRectangle<Real> const& {
		return point_;
	}
	[[nodiscard]] constexpr auto display_point() const noexcept
			-> std::complex<Real> {
		return display_point_;
	}
	[[nodiscard]] constexpr auto magnitude_lower_bound() const noexcept -> Real {
		return magnitude_lower_bound_;
	}

 private:
	struct CenterPointProvenance {};
	struct DyadicBoundaryProvenance {
		DyadicAngleProvenance angle;
	};
	struct AnalyticRadialOutwardProvenance {};
	struct AnalyticRadialInwardProvenance {};
	using Provenance = std::variant<CenterPointProvenance,
	                                DyadicBoundaryProvenance,
	                                AnalyticRadialOutwardProvenance,
	                                AnalyticRadialInwardProvenance>;

	SupNormWitness(Provenance provenance,
	               ComplexRectangle<Real> point,
	               std::complex<Real> display_point,
	               Real magnitude_lower_bound)
			: provenance_{std::move(provenance)},
				point_{std::move(point)},
				display_point_{display_point},
				magnitude_lower_bound_{magnitude_lower_bound} {}

	Provenance provenance_;
	ComplexRectangle<Real> point_;
	std::complex<Real> display_point_{};
	Real magnitude_lower_bound_{};
};

/**
 * @brief Deterministic structural-event counters for one certified calculation.
 *
 * These counters describe reproducible algorithm structure, not scalar FLOPs,
 * elapsed time, or hardware instructions. A native recurrence step subsumes
 * the rectangular arithmetic of one Horner/basis advance. An adaptive point
 * evaluation subsumes construction of its certified dyadic root, application
 * of the completed origin phase to the value and derivative, and the final
 * magnitude event; its Horner advances and binary-power multiplications are
 * charged separately, so these structural categories are intentionally
 * additive. Arc construction subsumes deterministic admission to the indexed
 * heap, arc evaluation subsumes its Taylor/Bernstein and magnitude kernels,
 * and one refinement subsumes selecting and removing one parent. Standalone
 * interval operations are kernels outside the recurrence category; binary
 * exponentiation charges exactly `popcount(exponent) + bit_width(exponent) - 1`
 * multiplications for a nonzero exponent and zero for exponent zero. An
 * exact-geometry proof is one completed high-level pole, magnitude, or
 * positive-distance proof performed while constructing the numerical evidence;
 * pure-axis magnitude shortcuts do not charge one, and the immutable report
 * gate's replay is not solver work. `total_work_units` is the overflow-checked
 * sum of the non-summary work categories. Adaptive fields are checked subset
 * summaries and therefore are not added again. Grid sizes and peak-live-arc
 * counts are topology metadata and are not part of that sum.
 */
struct SupNormWorkCounters {
	std::size_t total_work_units{};
	/** Work charged to the optional adaptive-search budget. */
	std::size_t adaptive_work_units{};
	/** Coefficients inspected by validation, tail-policy, or native-bound scans.
	 */
	std::size_t coefficient_scans{};
	/** Coefficient scans charged to the optional adaptive-search budget. */
	std::size_t adaptive_coefficient_scans{};
	/** Horner/basis advances, including their nested rectangle arithmetic. */
	std::size_t native_recurrence_steps{};
	/** Native recurrence steps charged to the adaptive-search budget. */
	std::size_t adaptive_native_recurrence_steps{};
	/** Point dispatch/final-magnitude events; child work is charged separately.
	 */
	std::size_t point_evaluations{};
	std::size_t adaptive_point_evaluations{};
	/** Standalone interval kernels not nested in a recurrence/point event. */
	std::size_t interval_operations{};
	std::size_t adaptive_interval_operations{};
	/** Completed high-level pole, magnitude, or positive-distance proofs. */
	std::size_t exact_geometry_proofs{};
	std::size_t fft_twiddles{};
	std::size_t fft_butterflies{};
	std::size_t arcs_constructed{};
	std::size_t arcs_evaluated{};
	std::size_t arc_refinements{};
	std::size_t uniform_rebuilds{};
	std::size_t initial_grid_size{};
	std::size_t final_grid_size{};
	std::size_t largest_grid_size{};
	/** Live arcs retained at termination, distinct from the historical peak. */
	std::size_t current_live_arcs{};
	/** Largest number of simultaneously retained arcs during this run. */
	std::size_t peak_live_arcs{};
};

class SupNormWork {
 public:
	explicit constexpr SupNormWork(SupNormWorkCounters counters)
			: counters_{counters} {}

	[[nodiscard]] constexpr auto total_work_units() const noexcept
			-> std::size_t {
		return counters_.total_work_units;
	}
	[[nodiscard]] constexpr auto adaptive_work_units() const noexcept
			-> std::size_t {
		return counters_.adaptive_work_units;
	}
	[[nodiscard]] constexpr auto coefficient_scans() const noexcept
			-> std::size_t {
		return counters_.coefficient_scans;
	}
	[[nodiscard]] constexpr auto adaptive_coefficient_scans() const noexcept
			-> std::size_t {
		return counters_.adaptive_coefficient_scans;
	}
	[[nodiscard]] constexpr auto native_recurrence_steps() const noexcept
			-> std::size_t {
		return counters_.native_recurrence_steps;
	}
	[[nodiscard]] constexpr auto adaptive_native_recurrence_steps() const noexcept
			-> std::size_t {
		return counters_.adaptive_native_recurrence_steps;
	}
	[[nodiscard]] constexpr auto point_evaluations() const noexcept
			-> std::size_t {
		return counters_.point_evaluations;
	}
	[[nodiscard]] constexpr auto adaptive_point_evaluations() const noexcept
			-> std::size_t {
		return counters_.adaptive_point_evaluations;
	}
	[[nodiscard]] constexpr auto interval_operations() const noexcept
			-> std::size_t {
		return counters_.interval_operations;
	}
	[[nodiscard]] constexpr auto adaptive_interval_operations() const noexcept
			-> std::size_t {
		return counters_.adaptive_interval_operations;
	}
	[[nodiscard]] constexpr auto exact_geometry_proofs() const noexcept
			-> std::size_t {
		return counters_.exact_geometry_proofs;
	}
	[[nodiscard]] constexpr auto fft_twiddles() const noexcept -> std::size_t {
		return counters_.fft_twiddles;
	}
	[[nodiscard]] constexpr auto fft_butterflies() const noexcept -> std::size_t {
		return counters_.fft_butterflies;
	}
	[[nodiscard]] constexpr auto arcs_constructed() const noexcept
			-> std::size_t {
		return counters_.arcs_constructed;
	}
	[[nodiscard]] constexpr auto arcs_evaluated() const noexcept -> std::size_t {
		return counters_.arcs_evaluated;
	}
	[[nodiscard]] constexpr auto initial_grid_size() const noexcept
			-> std::size_t {
		return counters_.initial_grid_size;
	}
	[[nodiscard]] constexpr auto final_grid_size() const noexcept -> std::size_t {
		return counters_.final_grid_size;
	}
	[[nodiscard]] constexpr auto largest_grid_size() const noexcept
			-> std::size_t {
		return counters_.largest_grid_size;
	}
	[[nodiscard]] constexpr auto arc_refinements() const noexcept -> std::size_t {
		return counters_.arc_refinements;
	}
	[[nodiscard]] constexpr auto uniform_rebuilds() const noexcept
			-> std::size_t {
		return counters_.uniform_rebuilds;
	}
	[[nodiscard]] constexpr auto current_live_arcs() const noexcept
			-> std::size_t {
		return counters_.current_live_arcs;
	}
	[[nodiscard]] constexpr auto peak_live_arcs() const noexcept -> std::size_t {
		return counters_.peak_live_arcs;
	}

 private:
	SupNormWorkCounters counters_{};
};

/**
 * @brief Logical memory accounting for coefficient payload and workspace.
 *
 * The source field counts only coefficient payload bytes, not the complete
 * immutable snapshot allocation. The workspace field is the deterministic
 * peak-live logical payload admitted by the algorithm's explicit lifetimes.
 * Component fields are diagnostic maxima and need not be simultaneously live.
 * The peak excludes the source coefficient payload and allocator metadata.
 */
struct SupNormMemoryCounters {
	std::size_t source_coefficient_payload_bytes{};
	std::size_t logical_workspace_peak_bytes{};
	std::size_t prepared_coefficient_bytes{};
	std::size_t fft_buffer_bytes{};
	std::size_t fft_scratch_bytes{};
	std::size_t twiddle_table_bytes{};
	std::size_t arc_pool_bytes{};
	std::size_t heap_id_bytes{};
	std::size_t pending_child_bytes{};
	/** Exact parent/frontier-ID scratch retained during an atomic transition. */
	std::size_t transition_index_bytes{};
};

class SupNormMemoryEvidence {
 public:
	explicit constexpr SupNormMemoryEvidence(SupNormMemoryCounters counters)
			: counters_{counters} {}

	[[nodiscard]] constexpr auto source_coefficient_payload_bytes() const noexcept
			-> std::size_t {
		return counters_.source_coefficient_payload_bytes;
	}
	[[nodiscard]] constexpr auto logical_workspace_peak_bytes() const noexcept
			-> std::size_t {
		return counters_.logical_workspace_peak_bytes;
	}
	[[nodiscard]] constexpr auto prepared_coefficient_bytes() const noexcept
			-> std::size_t {
		return counters_.prepared_coefficient_bytes;
	}
	[[nodiscard]] constexpr auto fft_buffer_bytes() const noexcept
			-> std::size_t {
		return counters_.fft_buffer_bytes;
	}
	[[nodiscard]] constexpr auto fft_scratch_bytes() const noexcept
			-> std::size_t {
		return counters_.fft_scratch_bytes;
	}
	[[nodiscard]] constexpr auto twiddle_table_bytes() const noexcept
			-> std::size_t {
		return counters_.twiddle_table_bytes;
	}
	[[nodiscard]] constexpr auto arc_pool_bytes() const noexcept -> std::size_t {
		return counters_.arc_pool_bytes;
	}
	[[nodiscard]] constexpr auto heap_id_bytes() const noexcept -> std::size_t {
		return counters_.heap_id_bytes;
	}
	[[nodiscard]] constexpr auto pending_child_bytes() const noexcept
			-> std::size_t {
		return counters_.pending_child_bytes;
	}
	[[nodiscard]] constexpr auto transition_index_bytes() const noexcept
			-> std::size_t {
		return counters_.transition_index_bytes;
	}

 private:
	SupNormMemoryCounters counters_{};
};

/** @brief Estimate-only norm value, intentionally unrelated to evidence. */
template <quest_qsvt::intervals::production_interval_endpoint Real>
class SupNormEstimate {
 public:
	using real_type = Real;

	[[nodiscard]] static auto create(Real value, std::complex<Real> argmax)
			-> std::expected<SupNormEstimate, SupNormFailure> {
		if (!std::isfinite(value) || value < Real{} ||
		    !std::isfinite(argmax.real()) || !std::isfinite(argmax.imag())) {
			return std::unexpected(SupNormFailure::InvalidInput);
		}
		return SupNormEstimate{value, argmax};
	}

	[[nodiscard]] constexpr auto value() const noexcept -> Real { return value_; }
	[[nodiscard]] constexpr auto argmax() const noexcept -> std::complex<Real> {
		return argmax_;
	}

 private:
	SupNormEstimate(Real value, std::complex<Real> argmax)
			: value_{value}, argmax_{argmax} {}
	Real value_{};
	std::complex<Real> argmax_{};
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class CertifiedDiscNormInput;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class SupNormEnclosure;

namespace detail {
template <quest_qsvt::intervals::production_interval_endpoint Real>
using DiscNormPolynomialVariant =
		std::variant<Polynomial<std::complex<Real>, Basis::Monomial>,
		             Polynomial<std::complex<Real>, Basis::Chebyshev>,
		             Polynomial<std::complex<Real>, Basis::Hermite>,
		             Polynomial<std::complex<Real>, Basis::Laguerre>,
		             Polynomial<std::complex<Real>, Basis::Jacobi>,
		             Polynomial<std::complex<Real>, Basis::Laurent>>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct CertifiedDiscNormInputState {
	DiscNormPolynomialVariant<Real> polynomial;
	std::complex<Real> center;
	Real radius;
	std::optional<ExponentRange> source_allocated_range;
	std::optional<CoefficientSupport> source_nonzero_support;
	std::size_t source_coefficient_payload_bytes;
};

class FloatDiscNormInputFactory;
class DoubleDiscNormInputFactory;
class LongDoubleDiscNormInputFactory;

class FloatDiscNormCore;
class DoubleDiscNormCore;
class LongDoubleDiscNormCore;
}  // namespace detail

/** @brief Factory-owned immutable snapshot of one polynomial and closed disc.
 */
template <quest_qsvt::intervals::production_interval_endpoint Real>
class CertifiedDiscNormInput {
 public:
	using real_type = Real;
	using complex_type = std::complex<Real>;

	CertifiedDiscNormInput(CertifiedDiscNormInput const&) noexcept = default;
	CertifiedDiscNormInput(CertifiedDiscNormInput&& other) noexcept
			: state_{other.state_} {}
	auto operator=(CertifiedDiscNormInput const&) noexcept
			-> CertifiedDiscNormInput& = default;
	auto operator=(CertifiedDiscNormInput&& other) noexcept
			-> CertifiedDiscNormInput& {
		if (this != &other) {
			state_ = other.state_;
		}
		return *this;
	}
	~CertifiedDiscNormInput() = default;

	[[nodiscard]] auto basis() const noexcept -> Basis {
		return std::visit([](auto const& value) { return value.basis_v; },
		                  state_->polynomial);
	}
	[[nodiscard]] auto center() const noexcept -> complex_type {
		return state_->center;
	}
	[[nodiscard]] auto radius() const noexcept -> Real { return state_->radius; }
	[[nodiscard]] auto coefficients() const noexcept
			-> std::span<complex_type const> {
		return std::visit(
				[](auto const& value) -> std::span<complex_type const> {
					return {value.coeffs_dense().data(),
					        static_cast<std::size_t>(value.coeffs_dense().size())};
				},
				state_->polynomial);
	}

 private:
	friend class detail::FloatDiscNormInputFactory;
	friend class detail::DoubleDiscNormInputFactory;
	friend class detail::LongDoubleDiscNormInputFactory;
	friend class detail::FloatDiscNormCore;
	friend class detail::DoubleDiscNormCore;
	friend class detail::LongDoubleDiscNormCore;

	explicit CertifiedDiscNormInput(
			std::shared_ptr<detail::CertifiedDiscNormInputState<Real> const> state)
			: state_{std::move(state)} {}

	[[nodiscard]] auto polynomial() const noexcept
			-> detail::DiscNormPolynomialVariant<Real> const& {
		return state_->polynomial;
	}
	[[nodiscard]] auto source_allocated_range() const noexcept
			-> std::optional<ExponentRange> const& {
		return state_->source_allocated_range;
	}
	[[nodiscard]] auto source_nonzero_support() const noexcept
			-> std::optional<CoefficientSupport> const& {
		return state_->source_nonzero_support;
	}
	[[nodiscard]] auto source_coefficient_payload_bytes() const noexcept
			-> std::size_t {
		return state_->source_coefficient_payload_bytes;
	}

	std::shared_ptr<detail::CertifiedDiscNormInputState<Real> const> state_;
};

namespace detail {
template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto make_input_state(DiscNormPolynomialVariant<Real> polynomial,
                                    std::complex<Real> center,
                                    Real radius)
		-> std::expected<std::shared_ptr<CertifiedDiscNormInputState<Real> const>,
		                 SupNormFailure> {
	if (!std::isfinite(center.real()) || !std::isfinite(center.imag())) {
		return std::unexpected(SupNormFailure::NonFiniteCenter);
	}
	if (!std::isfinite(radius) || radius < Real{}) {
		return std::unexpected(SupNormFailure::InvalidRadius);
	}
	struct Metadata {
		std::optional<ExponentRange> allocated_range;
		std::optional<CoefficientSupport> nonzero_support;
		std::size_t coefficient_payload_bytes;
	};
	auto metadata = std::visit(
			[](auto const& value) -> std::expected<Metadata, SupNormFailure> {
				if constexpr (std::remove_cvref_t<decltype(value)>::basis_v ==
				              Basis::Hermite) {
					switch (value.params().hermite_convention()) {
						case HermiteConvention::Probabilists:
						case HermiteConvention::Physicists:
							break;
						default:
							return std::unexpected(SupNormFailure::InvalidBasisParameters);
					}
				} else if constexpr (std::remove_cvref_t<decltype(value)>::basis_v ==
				                     Basis::Laguerre) {
					auto const alpha = value.params().laguerre_alpha();
					if (!std::isfinite(alpha) || !(alpha > Real{-1})) {
						return std::unexpected(SupNormFailure::InvalidBasisParameters);
					}
				} else if constexpr (std::remove_cvref_t<decltype(value)>::basis_v ==
				                     Basis::Jacobi) {
					auto const alpha = value.params().jacobi_alpha();
					auto const beta = value.params().jacobi_beta();
					if (!std::isfinite(alpha) || !std::isfinite(beta) ||
					    !(alpha > Real{-1}) || !(beta > Real{-1})) {
						return std::unexpected(SupNormFailure::InvalidBasisParameters);
					}
				}
				auto const dense_size = value.coeffs_dense().size();
				using dense_size_type = decltype(dense_size);
				if (dense_size < dense_size_type{} ||
				    dense_size >
				        static_cast<dense_size_type>(std::numeric_limits<int>::max())) {
					return std::unexpected(SupNormFailure::InvalidSupport);
				}
				auto const size = static_cast<std::int64_t>(dense_size);
				auto const first = static_cast<std::int64_t>(value.offset());
				if (size < 0 ||
				    (size > 0 &&
				     (first + size - 1 < std::numeric_limits<int>::min() ||
				      first + size - 1 > std::numeric_limits<int>::max()))) {
					return std::unexpected(SupNormFailure::InvalidSupport);
				}
				auto const coefficient_count = static_cast<std::size_t>(size);
				if (coefficient_count > std::numeric_limits<std::size_t>::max() /
				                            sizeof(std::complex<Real>)) {
					return std::unexpected(SupNormFailure::ResourceOverflow);
				}
				auto nonzero_count = std::size_t{};
				auto first_nonzero = int{};
				auto last_nonzero = int{};
				for (auto index = std::size_t{}; index < coefficient_count; ++index) {
					auto const coefficient =
							value.coeffs_dense()[static_cast<Eigen::Index>(index)];
					if (!std::isfinite(coefficient.real()) ||
					    !std::isfinite(coefficient.imag())) {
						return std::unexpected(SupNormFailure::NonFiniteCoefficient);
					}
					if (coefficient != std::complex<Real>{}) {
						auto const exponent =
								static_cast<int>(first + static_cast<std::int64_t>(index));
						if (nonzero_count == 0) {
							first_nonzero = exponent;
						}
						last_nonzero = exponent;
						++nonzero_count;
					}
				}
				auto const allocated = coefficient_count == 0
				                           ? std::optional<ExponentRange>{}
				                           : std::optional<ExponentRange>{ExponentRange{
																				 static_cast<int>(first),
																				 static_cast<int>(first + size - 1)}};
				auto const support =
						nonzero_count == 0
				        ? std::optional<CoefficientSupport>{}
				        : std::optional<CoefficientSupport>{CoefficientSupport{
											first_nonzero, last_nonzero, nonzero_count}};
				return Metadata{allocated, support,
				                coefficient_count * sizeof(std::complex<Real>)};
			},
			polynomial);
	if (!metadata) {
		return std::unexpected(metadata.error());
	}
	try {
		auto state = std::make_shared<CertifiedDiscNormInputState<Real> const>(
				CertifiedDiscNormInputState<Real>{
						std::move(polynomial), center, radius, metadata->allocated_range,
						metadata->nonzero_support, metadata->coefficient_payload_bytes});
		return state;
	} catch (std::bad_alloc const&) {
		return std::unexpected(SupNormFailure::AllocationFailure);
	}
}

class FloatDiscNormInputFactory final {
 public:
	[[nodiscard]] static auto create(DiscNormPolynomialVariant<float> polynomial,
	                                 std::complex<float> center,
	                                 float radius)
			-> std::expected<CertifiedDiscNormInput<float>, SupNormFailure> {
		return make_input_state<float>(std::move(polynomial), center, radius)
		    .transform([](auto state) {
					return CertifiedDiscNormInput<float>{std::move(state)};
				});
	}
};

class DoubleDiscNormInputFactory final {
 public:
	[[nodiscard]] static auto create(DiscNormPolynomialVariant<double> polynomial,
	                                 std::complex<double> center,
	                                 double radius)
			-> std::expected<CertifiedDiscNormInput<double>, SupNormFailure> {
		return make_input_state<double>(std::move(polynomial), center, radius)
		    .transform([](auto state) {
					return CertifiedDiscNormInput<double>{std::move(state)};
				});
	}
};

class LongDoubleDiscNormInputFactory final {
 public:
	[[nodiscard]] static auto create(
			DiscNormPolynomialVariant<long double> polynomial,
			std::complex<long double> center,
			long double radius)
			-> std::expected<CertifiedDiscNormInput<long double>, SupNormFailure> {
		return make_input_state<long double>(std::move(polynomial), center, radius)
		    .transform([](auto state) {
					return CertifiedDiscNormInput<long double>{std::move(state)};
				});
	}
};
}  // namespace detail

/** @brief Snapshot a complex polynomial and closed disc into certified
 * typestate. */
template <quest_qsvt::intervals::production_interval_endpoint Real, Basis B>
[[nodiscard]] auto make_certified_disc_norm_input(
		Polynomial<std::complex<Real>, B> const& polynomial,
		std::complex<Real> center,
		Real radius)
		-> std::expected<CertifiedDiscNormInput<Real>, SupNormFailure> {
	try {
		auto snapshot = detail::DiscNormPolynomialVariant<Real>{polynomial};
		if constexpr (std::same_as<Real, float>) {
			return detail::FloatDiscNormInputFactory::create(std::move(snapshot),
			                                                 center, radius);
		} else if constexpr (std::same_as<Real, double>) {
			return detail::DoubleDiscNormInputFactory::create(std::move(snapshot),
			                                                  center, radius);
		} else {
			return detail::LongDoubleDiscNormInputFactory::create(std::move(snapshot),
			                                                      center, radius);
		}
	} catch (std::bad_alloc const&) {
		return std::unexpected(SupNormFailure::AllocationFailure);
	}
}

/** @brief Move a temporary complex polynomial into certified typestate. */
template <quest_qsvt::intervals::production_interval_endpoint Real, Basis B>
[[nodiscard]] auto make_certified_disc_norm_input(
		Polynomial<std::complex<Real>, B>&& polynomial,
		std::complex<Real> center,
		Real radius)
		-> std::expected<CertifiedDiscNormInput<Real>, SupNormFailure> {
	try {
		auto snapshot =
				detail::DiscNormPolynomialVariant<Real>{std::move(polynomial)};
		if constexpr (std::same_as<Real, float>) {
			return detail::FloatDiscNormInputFactory::create(std::move(snapshot),
			                                                 center, radius);
		} else if constexpr (std::same_as<Real, double>) {
			return detail::DoubleDiscNormInputFactory::create(std::move(snapshot),
			                                                  center, radius);
		} else {
			return detail::LongDoubleDiscNormInputFactory::create(std::move(snapshot),
			                                                      center, radius);
		}
	} catch (std::bad_alloc const&) {
		return std::unexpected(SupNormFailure::AllocationFailure);
	}
}

namespace detail {
template <quest_qsvt::intervals::production_interval_endpoint Real>
struct SupNormEnclosureState {
	Real lower_bound;
	Real upper_bound;
	std::complex<Real> center;
	Real radius;
	SupNormRigor rigor;
	SupNormTermination termination;
	std::optional<SupNormAnalyticMethod> analytic_method;
	SupNormSupportEvidence<Real> support;
	SupNormTailEvidence<Real> tail;
	std::optional<SupNormWitness<Real>> witness;
	SupNormWork work;
	SupNormMemoryEvidence memory;
	std::optional<SupNormResourceEvidence> resource_evidence;
	std::optional<SupNormGapCertificate<Real>> gap_certificate;
	SupNormConfig<Real> config;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class SupNormEnclosureStorage {
 public:
	using real_type = Real;

	SupNormEnclosureStorage(SupNormEnclosureStorage const&) noexcept = default;
	SupNormEnclosureStorage(SupNormEnclosureStorage&& other) noexcept
			: state_{other.state_} {}
	auto operator=(SupNormEnclosureStorage const&) noexcept
			-> SupNormEnclosureStorage& = default;
	auto operator=(SupNormEnclosureStorage&& other) noexcept
			-> SupNormEnclosureStorage& {
		if (this != &other) {
			state_ = other.state_;
		}
		return *this;
	}
	~SupNormEnclosureStorage() = default;

	[[nodiscard]] auto lower_bound() const noexcept -> Real {
		return state_->lower_bound;
	}
	[[nodiscard]] auto upper_bound() const noexcept -> Real {
		return state_->upper_bound;
	}
	[[nodiscard]] auto center() const noexcept -> std::complex<Real> {
		return state_->center;
	}
	[[nodiscard]] auto radius() const noexcept -> Real { return state_->radius; }
	[[nodiscard]] auto rigor() const noexcept -> SupNormRigor {
		return state_->rigor;
	}
	[[nodiscard]] auto termination() const noexcept -> SupNormTermination {
		return state_->termination;
	}
	[[nodiscard]] auto analytic_method() const noexcept
			-> std::optional<SupNormAnalyticMethod> {
		return state_->analytic_method;
	}
	[[nodiscard]] auto support() const noexcept
			-> SupNormSupportEvidence<Real> const& {
		return state_->support;
	}
	[[nodiscard]] auto tail() const noexcept -> SupNormTailEvidence<Real> const& {
		return state_->tail;
	}
	[[nodiscard]] auto witness() const noexcept
			-> std::optional<SupNormWitness<Real>> const& {
		return state_->witness;
	}
	[[nodiscard]] auto work() const noexcept -> SupNormWork const& {
		return state_->work;
	}
	[[nodiscard]] auto memory() const noexcept -> SupNormMemoryEvidence const& {
		return state_->memory;
	}
	[[nodiscard]] auto resource_evidence() const noexcept
			-> std::optional<SupNormResourceEvidence> const& {
		return state_->resource_evidence;
	}
	[[nodiscard]] auto gap_certificate() const noexcept
			-> std::optional<SupNormGapCertificate<Real>> const& {
		return state_->gap_certificate;
	}
	[[nodiscard]] auto config() const noexcept -> SupNormConfig<Real> const& {
		return state_->config;
	}

 protected:
	explicit SupNormEnclosureStorage(
			std::shared_ptr<SupNormEnclosureState<Real> const> state)
			: state_{std::move(state)} {}

 private:
	std::shared_ptr<SupNormEnclosureState<Real> const> state_;
};
}  // namespace detail

/** @brief Immutable evidence-bearing enclosure for the float endpoint. */
template <>
class SupNormEnclosure<float> final
    : private detail::SupNormEnclosureStorage<float> {
 public:
	using real_type = float;
	using detail::SupNormEnclosureStorage<float>::analytic_method;
	using detail::SupNormEnclosureStorage<float>::center;
	using detail::SupNormEnclosureStorage<float>::config;
	using detail::SupNormEnclosureStorage<float>::gap_certificate;
	using detail::SupNormEnclosureStorage<float>::lower_bound;
	using detail::SupNormEnclosureStorage<float>::memory;
	using detail::SupNormEnclosureStorage<float>::rigor;
	using detail::SupNormEnclosureStorage<float>::radius;
	using detail::SupNormEnclosureStorage<float>::resource_evidence;
	using detail::SupNormEnclosureStorage<float>::support;
	using detail::SupNormEnclosureStorage<float>::tail;
	using detail::SupNormEnclosureStorage<float>::termination;
	using detail::SupNormEnclosureStorage<float>::upper_bound;
	using detail::SupNormEnclosureStorage<float>::witness;
	using detail::SupNormEnclosureStorage<float>::work;

	SupNormEnclosure(SupNormEnclosure const&) noexcept = default;
	SupNormEnclosure(SupNormEnclosure&&) noexcept = default;
	auto operator=(SupNormEnclosure const&) noexcept
			-> SupNormEnclosure& = default;
	auto operator=(SupNormEnclosure&&) noexcept -> SupNormEnclosure& = default;
	~SupNormEnclosure() = default;

 private:
	friend class detail::FloatDiscNormCore;
	explicit SupNormEnclosure(
			std::shared_ptr<detail::SupNormEnclosureState<float> const> state)
			: SupNormEnclosureStorage{std::move(state)} {}
};

/** @brief Immutable evidence-bearing enclosure for the double endpoint. */
template <>
class SupNormEnclosure<double> final
    : private detail::SupNormEnclosureStorage<double> {
 public:
	using real_type = double;
	using detail::SupNormEnclosureStorage<double>::analytic_method;
	using detail::SupNormEnclosureStorage<double>::center;
	using detail::SupNormEnclosureStorage<double>::config;
	using detail::SupNormEnclosureStorage<double>::gap_certificate;
	using detail::SupNormEnclosureStorage<double>::lower_bound;
	using detail::SupNormEnclosureStorage<double>::memory;
	using detail::SupNormEnclosureStorage<double>::rigor;
	using detail::SupNormEnclosureStorage<double>::radius;
	using detail::SupNormEnclosureStorage<double>::resource_evidence;
	using detail::SupNormEnclosureStorage<double>::support;
	using detail::SupNormEnclosureStorage<double>::tail;
	using detail::SupNormEnclosureStorage<double>::termination;
	using detail::SupNormEnclosureStorage<double>::upper_bound;
	using detail::SupNormEnclosureStorage<double>::witness;
	using detail::SupNormEnclosureStorage<double>::work;

	SupNormEnclosure(SupNormEnclosure const&) noexcept = default;
	SupNormEnclosure(SupNormEnclosure&&) noexcept = default;
	auto operator=(SupNormEnclosure const&) noexcept
			-> SupNormEnclosure& = default;
	auto operator=(SupNormEnclosure&&) noexcept -> SupNormEnclosure& = default;
	~SupNormEnclosure() = default;

 private:
	friend class detail::DoubleDiscNormCore;
	explicit SupNormEnclosure(
			std::shared_ptr<detail::SupNormEnclosureState<double> const> state)
			: SupNormEnclosureStorage{std::move(state)} {}
};

/** @brief Immutable evidence-bearing enclosure for the long-double endpoint. */
template <>
class SupNormEnclosure<long double> final
    : private detail::SupNormEnclosureStorage<long double> {
 public:
	using real_type = long double;
	using detail::SupNormEnclosureStorage<long double>::analytic_method;
	using detail::SupNormEnclosureStorage<long double>::center;
	using detail::SupNormEnclosureStorage<long double>::config;
	using detail::SupNormEnclosureStorage<long double>::gap_certificate;
	using detail::SupNormEnclosureStorage<long double>::lower_bound;
	using detail::SupNormEnclosureStorage<long double>::memory;
	using detail::SupNormEnclosureStorage<long double>::rigor;
	using detail::SupNormEnclosureStorage<long double>::radius;
	using detail::SupNormEnclosureStorage<long double>::resource_evidence;
	using detail::SupNormEnclosureStorage<long double>::support;
	using detail::SupNormEnclosureStorage<long double>::tail;
	using detail::SupNormEnclosureStorage<long double>::termination;
	using detail::SupNormEnclosureStorage<long double>::upper_bound;
	using detail::SupNormEnclosureStorage<long double>::witness;
	using detail::SupNormEnclosureStorage<long double>::work;

	SupNormEnclosure(SupNormEnclosure const&) noexcept = default;
	SupNormEnclosure(SupNormEnclosure&&) noexcept = default;
	auto operator=(SupNormEnclosure const&) noexcept
			-> SupNormEnclosure& = default;
	auto operator=(SupNormEnclosure&&) noexcept -> SupNormEnclosure& = default;
	~SupNormEnclosure() = default;

 private:
	friend class detail::LongDoubleDiscNormCore;
	explicit SupNormEnclosure(
			std::shared_ptr<detail::SupNormEnclosureState<long double> const> state)
			: SupNormEnclosureStorage{std::move(state)} {}
};

namespace detail {
class FloatDiscNormCore final {
 public:
	[[nodiscard]] static auto run(CertifiedDiscNormInput<float> const& input,
	                              SupNormConfig<float> const& config)
			-> std::expected<SupNormEnclosure<float>, SupNormFailure>;
};

class DoubleDiscNormCore final {
 public:
	[[nodiscard]] static auto run(CertifiedDiscNormInput<double> const& input,
	                              SupNormConfig<double> const& config)
			-> std::expected<SupNormEnclosure<double>, SupNormFailure>;
};

class LongDoubleDiscNormCore final {
 public:
	[[nodiscard]] static auto run(
			CertifiedDiscNormInput<long double> const& input,
			SupNormConfig<long double> const& config)
			-> std::expected<SupNormEnclosure<long double>, SupNormFailure>;
};

namespace graph = qsp_tools::detail::graph_execution;

[[nodiscard]] QSP_UTILS_EXPORT auto run_disc_norm_core(
		CertifiedDiscNormInput<float> const& input,
		SupNormConfig<float> const& config)
		-> std::expected<SupNormEnclosure<float>, SupNormFailure>;

[[nodiscard]] QSP_UTILS_EXPORT auto run_disc_norm_core(
		CertifiedDiscNormInput<double> const& input,
		SupNormConfig<double> const& config)
		-> std::expected<SupNormEnclosure<double>, SupNormFailure>;

[[nodiscard]] QSP_UTILS_EXPORT auto run_disc_norm_core(
		CertifiedDiscNormInput<long double> const& input,
		SupNormConfig<long double> const& config)
		-> std::expected<SupNormEnclosure<long double>, SupNormFailure>;

/**
 * The compiled norm core owns and certifies all of its temporary storage via
 * `SupNormConfig` and `SupNormMemoryEvidence`.  It is one serial,
 * non-overlapping leaf, so that storage is deliberately excluded from the
 * graph's transient gate and high-water telemetry.  A graph high-water value
 * therefore is not an aggregate norm-memory measurement.
 */
[[nodiscard]] constexpr auto disc_norm_graph_transient_weight() noexcept
		-> std::size_t {
	return 0;
}

/** Submit one owning norm operation into an existing solver graph. */
template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto submit_certify_sup_norm(
		graph::GraphContext<Executor, Observer> const& context,
		graph::NodeId root_node,
		CertifiedDiscNormInput<Real> input,
		SupNormConfig<Real> config)
		-> graph::IndexedNodeTask<SupNormEnclosure<Real>, SupNormFailure> {
	auto task = graph::submit_leaf_with_completion_metrics(
			context, root_node, graph::SemanticNode::norm_batch,
			graph::transient_resource_metrics(disc_norm_graph_transient_weight()),
			[](auto const& result) noexcept -> graph::GraphEventMetrics {
				if (!result) {
					return {};
				}
				return {.logical_work = result->work().total_work_units(),
				        .has_logical_work = true};
			},
			[](CertifiedDiscNormInput<Real> owned_input,
			   SupNormConfig<Real> owned_config)
					-> std::expected<SupNormEnclosure<Real>, SupNormFailure> {
				return run_disc_norm_core(owned_input, owned_config);
			},
			std::move(input), std::move(config));
	return {root_node, std::move(task)};
}

[[nodiscard]] inline auto map_norm_graph_failure(
		graph::InfrastructureFailure const& failure) noexcept -> SupNormFailure {
	switch (failure.kind) {
		case graph::InfrastructureFailureKind::floating_environment_capture:
		case graph::InfrastructureFailureKind::floating_environment_install:
		case graph::InfrastructureFailureKind::floating_environment_restore:
			return SupNormFailure::DirectedRoundingFailure;
		case graph::InfrastructureFailureKind::allocation_failure:
			return SupNormFailure::AllocationFailure;
		case graph::InfrastructureFailureKind::index_overflow:
			return SupNormFailure::AccountingOverflow;
		case graph::InfrastructureFailureKind::workspace_limit:
		case graph::InfrastructureFailureKind::invalid_block_policy:
		case graph::InfrastructureFailureKind::length_error:
			return SupNormFailure::ResourceOverflow;
		case graph::InfrastructureFailureKind::unexpected_exception:
			return SupNormFailure::InvalidEnclosure;
	}
	return SupNormFailure::InvalidEnclosure;
}
template <quest_qsvt::intervals::production_interval_endpoint Real,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          typename Submitter>
[[nodiscard]] auto finish_disc_norm_root_submission(
		graph::GraphContext<Executor, Observer> const& context,
		graph::NodeId root,
		Submitter&& submitter)
		-> hpx::future<std::expected<SupNormEnclosure<Real>, SupNormFailure>> {
	using Result = std::expected<SupNormEnclosure<Real>, SupNormFailure>;
	using NodeResult = graph::NodeResult<SupNormEnclosure<Real>, SupNormFailure>;
	auto infrastructure_failure = [&](graph::InfrastructureFailure failure) {
		context.finish(root, graph::GraphEventOutcome::infrastructure_failure);
		return hpx::make_ready_future(
				Result{std::unexpected(map_norm_graph_failure(failure))});
	};

	try {
		auto submitted =
				std::invoke(std::forward<Submitter>(submitter), context, root);
		auto shared = std::move(submitted.task).share();
		auto owned_context = context;
		try {
			return hpx::dataflow(
					owned_context.executor(),
					[owned_context,
					 root](hpx::shared_future<NodeResult> completed) mutable -> Result {
						try {
							auto const& ready = completed.get();
							if (ready) {
								owned_context.finish(root);
								return *ready;
							}
							if (auto const* body = ready.error().body_error();
							    body != nullptr) {
								owned_context.finish(root,
								                     graph::GraphEventOutcome::body_failure);
								return std::unexpected(*body);
							}
							owned_context.finish(
									root, graph::GraphEventOutcome::infrastructure_failure);
							return std::unexpected(map_norm_graph_failure(
									*ready.error().infrastructure_error()));
						} catch (...) {
							owned_context.finish(
									root, graph::GraphEventOutcome::infrastructure_failure);
							return std::unexpected(map_norm_graph_failure(
									graph::implementation::classify_current_exception()));
						}
					},
					shared);
		} catch (...) {
			auto const failure = graph::implementation::classify_current_exception();
			// Finalization allocation failed after submission.  Join the already
			// owned leaf before exposing failure so its input and caller-owned
			// runtime cannot be released while numerical work is still live.  No
			// rounding scope or workspace lease is held by this orchestration path.
			shared.wait();
			return infrastructure_failure(failure);
		}
	} catch (...) {
		return infrastructure_failure(
				graph::implementation::classify_current_exception());
	}
}
}  // namespace detail

/** @brief Submit an owning certified disc-norm operation on an HPX executor. */
template <qsp_tools::detail::graph_execution::GraphExecutor Executor,
          quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto certify_sup_norm_on_disc(Executor executor,
                                            CertifiedDiscNormInput<Real> input,
                                            SupNormConfig<Real> config = {})
		-> hpx::future<std::expected<SupNormEnclosure<Real>, SupNormFailure>> {
	namespace graph = qsp_tools::detail::graph_execution;
	auto context = graph::make_graph_context(
			std::move(executor),
			graph::RootDescriptor{
					.domain = std::uint64_t{0x444953434E4F524DULL},
					.instance = static_cast<std::uint64_t>(input.coefficients().size()),
					.attempt = 0,
					.route = static_cast<std::uint64_t>(input.basis())},
			1, 1);
	using Result = std::expected<SupNormEnclosure<Real>, SupNormFailure>;
	if (!context) {
		return hpx::make_ready_future(Result{
				std::unexpected(detail::map_norm_graph_failure(context.error()))});
	}
	auto const root = graph::NodeId{.stage = graph::StageId::norm, .index = 0};
	return detail::finish_disc_norm_root_submission<Real>(
			*context, root,
			[input = std::move(input), config = std::move(config)](
					auto const& owned_context, graph::NodeId owned_root) mutable {
				return detail::submit_certify_sup_norm(
						owned_context, owned_root, std::move(input), std::move(config));
			});
}

/** @brief Certify a rigorous disc norm for the float endpoint. */
[[nodiscard]] QSP_UTILS_EXPORT auto certify_sup_norm_on_disc(
		CertifiedDiscNormInput<float> input,
		SupNormConfig<float> const& config = {})
		-> std::expected<SupNormEnclosure<float>, SupNormFailure>;

/** @brief Certify a rigorous disc norm for the double endpoint. */
[[nodiscard]] QSP_UTILS_EXPORT auto certify_sup_norm_on_disc(
		CertifiedDiscNormInput<double> input,
		SupNormConfig<double> const& config = {})
		-> std::expected<SupNormEnclosure<double>, SupNormFailure>;

/** @brief Certify a rigorous disc norm for the long-double endpoint. */
[[nodiscard]] QSP_UTILS_EXPORT auto certify_sup_norm_on_disc(
		CertifiedDiscNormInput<long double> input,
		SupNormConfig<long double> const& config = {})
		-> std::expected<SupNormEnclosure<long double>, SupNormFailure>;

}  // namespace qsp_tools::polynomial
