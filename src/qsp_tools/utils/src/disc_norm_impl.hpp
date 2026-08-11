#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <new>
#include <numeric>
#include <utility>

#include <boost/multiprecision/cpp_int.hpp>

#include "polynomial/disc_norm.hpp"

namespace qsp_tools::polynomial::detail {

struct DiscNormWorkLedger {
	std::size_t interval_operations{};
	std::size_t exact_geometry_proofs{};

	[[nodiscard]] auto add_interval_operations(std::size_t count = 1)
			-> std::expected<void, SupNormFailure> {
		if (count > std::numeric_limits<std::size_t>::max() - interval_operations) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		interval_operations += count;
		return {};
	}

	[[nodiscard]] auto add_exact_geometry_proofs(std::size_t count = 1)
			-> std::expected<void, SupNormFailure> {
		if (count >
		    std::numeric_limits<std::size_t>::max() - exact_geometry_proofs) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		exact_geometry_proofs += count;
		return {};
	}
};

/** Source-private pure selector for the locked resource-preflight order. */
class DiscNormResourceSelector final {
 public:
	struct ResourcesCleared {};
	struct ResourceInconclusive {};
	using Decision = std::
			variant<ResourcesCleared, ResourceInconclusive, SupNormResourceEvidence>;

	struct Requirements {
		std::optional<SupNormResourceRequirement> workspace_peak_bytes;
		std::optional<SupNormResourceRequirement> live_arcs;
		std::optional<SupNormResourceRequirement> grid_size;
		std::optional<SupNormResourceRequirement> refinement_count;
		std::optional<SupNormResourceRequirement> adaptive_work;
	};

	struct Current {
		std::size_t workspace_peak_bytes;
		std::size_t live_arcs;
		std::size_t grid_size;
		std::size_t refinement_count;
		std::size_t adaptive_work_units;
	};

	template <quest_qsvt::intervals::production_interval_endpoint Real>
	[[nodiscard]] static auto select(Requirements requirements,
	                                 Current current,
	                                 SupNormConfig<Real> const& config)
			-> std::expected<Decision, SupNormFailure> {
		auto const admissible = [](auto const& requirement, std::size_t consumed) {
			return !requirement || requirement->lower_bound() >= consumed;
		};
		if (current.workspace_peak_bytes > config.maximum_workspace_bytes() ||
		    current.live_arcs > config.maximum_arc_count() ||
		    current.grid_size > config.maximum_grid_size() ||
		    current.refinement_count > config.maximum_refinements() ||
		    current.adaptive_work_units > config.maximum_adaptive_work() ||
		    !admissible(requirements.workspace_peak_bytes,
		                current.workspace_peak_bytes) ||
		    !admissible(requirements.live_arcs, current.live_arcs) ||
		    !admissible(requirements.grid_size, current.grid_size) ||
		    !admissible(requirements.refinement_count, current.refinement_count) ||
		    !admissible(requirements.adaptive_work, current.adaptive_work_units)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		auto make_evidence = [&](SupNormResourceKind kind,
		                         SupNormResourceRequirement requirement) {
			auto const selected_current = [&] {
				switch (kind) {
					case SupNormResourceKind::WorkspacePeakBytes:
						return current.workspace_peak_bytes;
					case SupNormResourceKind::LiveArcs:
						return current.live_arcs;
					case SupNormResourceKind::GridSize:
						return current.grid_size;
					case SupNormResourceKind::RefinementCount:
						return current.refinement_count;
					case SupNormResourceKind::AdaptiveWork:
						return current.adaptive_work_units;
				}
				return std::size_t{};
			}();
			return SupNormResourceEvidence{kind,
			                               selected_current,
			                               requirement.lower_bound(),
			                               requirement.upper_bound(),
			                               requirements.workspace_peak_bytes,
			                               requirements.live_arcs,
			                               requirements.grid_size,
			                               requirements.refinement_count,
			                               requirements.adaptive_work};
		};
		struct StageResult {
			std::optional<SupNormResourceEvidence> evidence;
			bool cleared{};
		};
		auto select_stage =
				[&](SupNormResourceKind kind, auto const& requirement,
		        std::size_t cap) -> std::expected<StageResult, SupNormFailure> {
			if (!requirement) {
				return StageResult{};
			}
			if (requirement->lower_bound() > cap) {
				return StageResult{make_evidence(kind, *requirement), false};
			}
			if (kind == SupNormResourceKind::WorkspacePeakBytes &&
			    cap == std::numeric_limits<std::size_t>::max()) {
				// This one public sentinel disables prospective workspace admission.
				// It is a policy skip, not a claim that an unknown upper bound was
				// proved; later representability and allocation checks still run.
				return StageResult{std::nullopt, true};
			}
			if (requirement->upper_bound() && *requirement->upper_bound() <= cap) {
				return StageResult{std::nullopt, true};
			}
			return StageResult{std::nullopt, false};
		};

		auto selected = select_stage(SupNormResourceKind::WorkspacePeakBytes,
		                             requirements.workspace_peak_bytes,
		                             config.maximum_workspace_bytes());
		if (!selected) {
			return std::unexpected(selected.error());
		}
		if (selected->evidence) {
			return Decision{std::move(*selected->evidence)};
		}
		if (!selected->cleared) {
			return Decision{ResourceInconclusive{}};
		}
		selected = select_stage(SupNormResourceKind::LiveArcs,
		                        requirements.live_arcs, config.maximum_arc_count());
		if (!selected) {
			return std::unexpected(selected.error());
		}
		if (selected->evidence) {
			return Decision{std::move(*selected->evidence)};
		}
		if (!selected->cleared) {
			return Decision{ResourceInconclusive{}};
		}
		if (requirements.grid_size.has_value() ==
		    requirements.refinement_count.has_value()) {
			return Decision{ResourceInconclusive{}};
		}
		if (requirements.grid_size) {
			selected =
					select_stage(SupNormResourceKind::GridSize, requirements.grid_size,
			                 config.maximum_grid_size());
		} else {
			selected = select_stage(SupNormResourceKind::RefinementCount,
			                        requirements.refinement_count,
			                        config.maximum_refinements());
		}
		if (!selected) {
			return std::unexpected(selected.error());
		}
		if (selected->evidence) {
			return Decision{std::move(*selected->evidence)};
		}
		if (!selected->cleared) {
			return Decision{ResourceInconclusive{}};
		}
		selected = select_stage(SupNormResourceKind::AdaptiveWork,
		                        requirements.adaptive_work,
		                        config.maximum_adaptive_work());
		if (!selected) {
			return std::unexpected(selected.error());
		}
		return selected->evidence  ? Decision{std::move(*selected->evidence)}
		       : selected->cleared ? Decision{ResourcesCleared{}}
		                           : Decision{ResourceInconclusive{}};
	}
};

[[nodiscard]] inline auto charge_interval_operations(DiscNormWorkLedger* ledger,
                                                     std::size_t count = 1)
		-> std::expected<void, SupNormFailure> {
	return ledger ? ledger->add_interval_operations(count)
	              : std::expected<void, SupNormFailure>{};
}

[[nodiscard]] inline auto charge_exact_geometry_proofs(
		DiscNormWorkLedger* ledger,
		std::size_t count = 1) -> std::expected<void, SupNormFailure> {
	return ledger ? ledger->add_exact_geometry_proofs(count)
	              : std::expected<void, SupNormFailure>{};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto closed_disc_contains_zero_exact(
		std::complex<Real> center,
		Real radius,
		DiscNormWorkLedger* ledger = nullptr)
		-> std::expected<bool, SupNormFailure>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finite_complex_magnitude_enclosure(
		std::complex<Real> value,
		DiscNormWorkLedger* ledger = nullptr)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto validate_disc_norm_floating_environment()
		-> std::expected<void, SupNormFailure> {
	if constexpr (!(std::numeric_limits<Real>::denorm_min() > Real{} &&
	                std::numeric_limits<Real>::denorm_min() <
	                    std::numeric_limits<Real>::min())) {
		// The interval kernels and exact-gap-to-endpoint bridge require gradual
		// underflow. Unsupported endpoint models fail as a typed environment
		// precondition rather than silently weakening an outward bound.
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	} else {
		// Volatile loads force a runtime arithmetic probe without relying on a
		// vendor control register. There is no standard mechanism for tests to
		// toggle FTZ/DAZ, so only the compatible success path is portable.
		Real volatile minimum_normal = std::numeric_limits<Real>::min();
		Real volatile two = Real{2};
		Real volatile half = minimum_normal / two;
		Real volatile smallest_denormal = std::numeric_limits<Real>::denorm_min();
		Real volatile normal_plus_denormal = minimum_normal + smallest_denormal;
		if (!(half > Real{} && half < std::numeric_limits<Real>::min()) ||
		    !(normal_plus_denormal > minimum_normal)) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
	}
	return {};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct SupNormEnclosureCandidate {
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

enum class RadialDirection : std::uint8_t { Outward, Inward };

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto radial_boundary_point_enclosure(
		std::complex<Real> center,
		Real radius,
		RadialDirection direction,
		DiscNormWorkLedger* ledger = nullptr)
		-> std::expected<ComplexRectangle<Real>, SupNormFailure> {
	if (!std::isfinite(center.real()) || !std::isfinite(center.imag())) {
		return std::unexpected(SupNormFailure::NonFiniteCenter);
	}
	if (!std::isfinite(radius) || radius < Real{}) {
		return std::unexpected(SupNormFailure::InvalidRadius);
	}
	if (center == std::complex<Real>{}) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto const real = Interval::point(center.real());
	auto const imaginary = Interval::point(center.imag());
	auto const radial_sign =
			direction == RadialDirection::Outward ? Real{1} : Real{-1};
	auto const signed_radius = Interval::point(radial_sign * radius);
	auto result = [&]() -> ComplexRectangle<Real> {
		if (center.imag() == Real{}) {
			auto const unit = std::signbit(center.real()) ? Real{-1} : Real{1};
			return {real + (signed_radius * Interval::point(unit)), imaginary};
		}
		if (center.real() == Real{}) {
			auto const unit = std::signbit(center.imag()) ? Real{-1} : Real{1};
			return {real, imaginary + (signed_radius * Interval::point(unit))};
		}
		auto magnitude = finite_complex_magnitude_enclosure(center, ledger);
		if (!magnitude) {
			return {Interval::empty(), Interval::empty()};
		}
		auto const norm = *magnitude;
		auto const factor = signed_radius / norm;
		return {real + (real * factor), imaginary + (imaginary * factor)};
	}();
	auto const valid_component = [](auto const& value) {
		return !value.is_empty() && std::isfinite(value.lower_unchecked()) &&
		       std::isfinite(value.upper_unchecked());
	};
	if (!valid_component(result.real()) || !valid_component(result.imaginary())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto charged = charge_interval_operations(
			ledger, center.real() == Real{} || center.imag() == Real{} ? 2 : 5);
	if (!charged) {
		return std::unexpected(charged.error());
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto theta_zero_boundary_point_enclosure(
		std::complex<Real> center,
		Real radius,
		DiscNormWorkLedger* ledger = nullptr)
		-> std::expected<ComplexRectangle<Real>, SupNormFailure> {
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto const real = Interval::point(center.real()) + Interval::point(radius);
	auto const imaginary = Interval::point(center.imag());
	if (real.is_empty() || !std::isfinite(real.lower_unchecked()) ||
	    !std::isfinite(real.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto charged = charge_interval_operations(ledger);
	if (!charged) {
		return std::unexpected(charged.error());
	}
	return ComplexRectangle<Real>{real, imaginary};
}

namespace report_validation {
[[nodiscard]] constexpr auto valid_basis(Basis basis) -> bool {
	switch (basis) {
		case Basis::Monomial:
		case Basis::Chebyshev:
		case Basis::Hermite:
		case Basis::Laguerre:
		case Basis::Jacobi:
		case Basis::Laurent:
			return true;
	}
	return false;
}

[[nodiscard]] constexpr auto valid_rigor(SupNormRigor rigor) -> bool {
	switch (rigor) {
		case SupNormRigor::Exact:
		case SupNormRigor::OutwardRounded:
			return true;
	}
	return false;
}

[[nodiscard]] constexpr auto valid_termination(SupNormTermination termination)
		-> bool {
	switch (termination) {
		case SupNormTermination::LaurentPole:
		case SupNormTermination::AnalyticCompletion:
		case SupNormTermination::CertifiedTolerance:
		case SupNormTermination::PrecisionStall:
		case SupNormTermination::MemoryLimit:
		case SupNormTermination::GridLimit:
		case SupNormTermination::RefinementLimit:
		case SupNormTermination::WorkLimit:
			return true;
	}
	return false;
}

[[nodiscard]] constexpr auto valid_analytic_method(SupNormAnalyticMethod method)
		-> bool {
	switch (method) {
		case SupNormAnalyticMethod::Zero:
		case SupNormAnalyticMethod::Constant:
		case SupNormAnalyticMethod::PointDisc:
		case SupNormAnalyticMethod::SingleMonomial:
			return true;
	}
	return false;
}

[[nodiscard]] constexpr auto valid_policy(CoefficientTailPolicy policy)
		-> bool {
	switch (policy) {
		case CoefficientTailPolicy::ExactZero:
		case CoefficientTailPolicy::Threshold:
			return true;
	}
	return false;
}

template <typename OptionalRange>
[[nodiscard]] constexpr auto valid_range(OptionalRange const& range) -> bool {
	return !range || range->first_exponent() <= range->last_exponent();
}

[[nodiscard]] constexpr auto support_size(CoefficientSupport const& support)
		-> std::uint64_t {
	return static_cast<std::uint64_t>(
			static_cast<std::int64_t>(support.last_exponent()) -
			static_cast<std::int64_t>(support.first_exponent()) + 1);
}

[[nodiscard]] constexpr auto range_contains(ExponentRange const& outer,
                                            CoefficientSupport const& inner)
		-> bool {
	return outer.first_exponent() <= inner.first_exponent() &&
	       inner.last_exponent() <= outer.last_exponent();
}

[[nodiscard]] constexpr auto support_contains(CoefficientSupport const& outer,
                                              CoefficientSupport const& inner)
		-> bool {
	return outer.first_exponent() <= inner.first_exponent() &&
	       inner.last_exponent() <= outer.last_exponent() &&
	       inner.nonzero_count() <= outer.nonzero_count();
}

[[nodiscard]] constexpr auto same_support(CoefficientSupport const& left,
                                          CoefficientSupport const& right)
		-> bool {
	return left.first_exponent() == right.first_exponent() &&
	       left.last_exponent() == right.last_exponent() &&
	       left.nonzero_count() == right.nonzero_count();
}

[[nodiscard]] constexpr auto valid_support(CoefficientSupport const& support)
		-> bool {
	return support.first_exponent() <= support.last_exponent() &&
	       support.nonzero_count() > 0 &&
	       support.nonzero_count() <= support_size(support) &&
	       ((support.first_exponent() == support.last_exponent()) ==
	        (support.nonzero_count() == 1));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_parameters(Basis basis,
                                    BasisParams<Real> const& parameters)
		-> bool {
	switch (basis) {
		case Basis::Hermite:
			switch (parameters.hermite_convention()) {
				case HermiteConvention::Probabilists:
				case HermiteConvention::Physicists:
					return true;
			}
			return false;
		case Basis::Laguerre:
			return std::isfinite(parameters.laguerre_alpha()) &&
			       parameters.laguerre_alpha() > Real{-1};
		case Basis::Jacobi:
			return std::isfinite(parameters.jacobi_alpha()) &&
			       std::isfinite(parameters.jacobi_beta()) &&
			       parameters.jacobi_alpha() > Real{-1} &&
			       parameters.jacobi_beta() > Real{-1};
		default:
			return true;
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_support_evidence(
		SupNormSupportEvidence<Real> const& evidence) -> bool {
	if (!valid_basis(evidence.source_basis()) ||
	    !valid_basis(evidence.working_basis()) ||
	    !valid_parameters(evidence.source_basis(),
	                      evidence.source_parameters()) ||
	    (evidence.source_basis() == Basis::Laurent
	         ? evidence.working_basis() != Basis::Laurent
	         : evidence.working_basis() != evidence.source_basis() &&
	               evidence.working_basis() != Basis::Monomial) ||
	    !valid_range(evidence.source_allocated_range())) {
		return false;
	}
	auto const& allocated = evidence.source_allocated_range();
	auto const& source = evidence.source_nonzero_support();
	auto const& converted = evidence.converted_nonzero_support();
	auto const& retained = evidence.retained_nonzero_support();
	auto const ordinary_source = evidence.source_basis() != Basis::Laurent;
	auto const ordinary_working = evidence.working_basis() != Basis::Laurent;
	if ((source && (!valid_support(*source) || !allocated ||
	                !range_contains(*allocated, *source))) ||
	    (converted && !valid_support(*converted)) ||
	    (retained && !valid_support(*retained)) || (!source && converted) ||
	    (!source && retained) ||
	    (evidence.working_basis() == evidence.source_basis() && converted) ||
	    (evidence.working_basis() != evidence.source_basis() && !converted) ||
	    (ordinary_source && allocated && allocated->first_exponent() < 0) ||
	    (ordinary_source && source && source->first_exponent() < 0) ||
	    (ordinary_working && converted && converted->first_exponent() < 0) ||
	    (ordinary_working && retained && retained->first_exponent() < 0) ||
	    (converted && allocated && !range_contains(*allocated, *converted)) ||
	    (evidence.source_basis() != Basis::Monomial &&
	     evidence.source_basis() != Basis::Laurent && allocated &&
	     allocated->first_exponent() != 0) ||
	    (retained && !(converted ? support_contains(*converted, *retained)
	                             : support_contains(*source, *retained)))) {
		return false;
	}
	return true;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_tail(SupNormTailEvidence<Real> const& tail,
                              SupNormSupportEvidence<Real> const& support,
                              SupNormConfig<Real> const& config,
                              bool pole) -> bool {
	if (!valid_policy(tail.policy()) || tail.policy() != config.tail_policy() ||
	    tail.requested_threshold() != config.coefficient_threshold() ||
	    !std::isfinite(tail.requested_threshold()) ||
	    tail.requested_threshold() < Real{} ||
	    !std::isfinite(tail.discarded_l1_upper_bound()) ||
	    !std::isfinite(tail.disc_weighted_upper_bound()) ||
	    tail.discarded_l1_upper_bound() < Real{} ||
	    tail.disc_weighted_upper_bound() < Real{}) {
		return false;
	}
	if (!tail.applied()) {
		return pole && tail.discarded_coefficient_count() == 0 &&
		       tail.discarded_l1_upper_bound() == Real{} &&
		       tail.disc_weighted_upper_bound() == Real{};
	}
	if (pole ||
	    (tail.discarded_coefficient_count() == 0 &&
	     (tail.discarded_l1_upper_bound() != Real{} ||
	      tail.disc_weighted_upper_bound() != Real{})) ||
	    (tail.policy() == CoefficientTailPolicy::ExactZero &&
	     (tail.requested_threshold() != Real{} ||
	      tail.discarded_l1_upper_bound() != Real{} ||
	      tail.disc_weighted_upper_bound() != Real{}))) {
		return false;
	}
	if (auto const& allocated = support.source_allocated_range(); allocated) {
		auto const allocated_size = static_cast<std::uint64_t>(
				static_cast<std::int64_t>(allocated->last_exponent()) -
				static_cast<std::int64_t>(allocated->first_exponent()) + 1);
		if (tail.discarded_coefficient_count() > allocated_size) {
			return false;
		}
		{
			auto const& working_support = support.converted_nonzero_support()
			                                  ? support.converted_nonzero_support()
			                                  : support.source_nonzero_support();
			auto const working_count =
					working_support ? working_support->nonzero_count() : std::size_t{};
			auto const retained_count =
					support.retained_nonzero_support()
							? support.retained_nonzero_support()->nonzero_count()
							: std::size_t{};
			if (retained_count > allocated_size ||
			    tail.discarded_coefficient_count() !=
			        allocated_size - retained_count) {
				return false;
			}
			if (tail.policy() == CoefficientTailPolicy::ExactZero) {
				if (static_cast<bool>(working_support) !=
				    static_cast<bool>(support.retained_nonzero_support())) {
					return false;
				}
				if (working_support &&
				    !same_support(*working_support,
				                  *support.retained_nonzero_support())) {
					return false;
				}
			} else if (retained_count < working_count &&
			           tail.discarded_l1_upper_bound() == Real{}) {
				return false;
			} else if (retained_count == working_count && working_support &&
			           !same_support(*working_support,
			                         *support.retained_nonzero_support())) {
				return false;
			}
		}
		return true;
	}
	return tail.discarded_coefficient_count() == 0;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_witness(SupNormWitness<Real> const& witness,
                                 Real lower_bound,
                                 std::complex<Real> center,
                                 Real radius) -> bool {
	auto const& real = witness.point().real();
	auto const& imaginary = witness.point().imaginary();
	if (real.is_empty() || imaginary.is_empty() ||
	    !std::isfinite(real.lower_unchecked()) ||
	    !std::isfinite(real.upper_unchecked()) ||
	    !std::isfinite(imaginary.lower_unchecked()) ||
	    !std::isfinite(imaginary.upper_unchecked()) ||
	    !std::isfinite(witness.display_point().real()) ||
	    !std::isfinite(witness.display_point().imag()) ||
	    !real.contains(witness.display_point().real()) ||
	    !imaginary.contains(witness.display_point().imag()) ||
	    !std::isfinite(witness.magnitude_lower_bound()) ||
	    witness.magnitude_lower_bound() < Real{} ||
	    witness.magnitude_lower_bound() != lower_bound) {
		return false;
	}
	auto const angle = witness.angle();
	auto const rectangle_contains = [](ComplexRectangle<Real> const& outer,
	                                   ComplexRectangle<Real> const& inner) {
		return outer.real().lower_unchecked() <= inner.real().lower_unchecked() &&
		       inner.real().upper_unchecked() <= outer.real().upper_unchecked() &&
		       outer.imaginary().lower_unchecked() <=
		           inner.imaginary().lower_unchecked() &&
		       inner.imaginary().upper_unchecked() <=
		           outer.imaginary().upper_unchecked();
	};
	auto const display_in = [&](ComplexRectangle<Real> const& expected) {
		return expected.real().contains(witness.display_point().real()) &&
		       expected.imaginary().contains(witness.display_point().imag());
	};
	switch (witness.kind()) {
		case SupNormWitnessKind::CenterPoint:
			return !angle && real.contains(center.real()) &&
			       imaginary.contains(center.imag()) &&
			       witness.display_point() == center;
		case SupNormWitnessKind::AnalyticRadialOutward: {
			auto expected = radial_boundary_point_enclosure(center, radius,
			                                                RadialDirection::Outward);
			return !angle && expected &&
			       rectangle_contains(witness.point(), *expected) &&
			       display_in(*expected);
		}
		case SupNormWitnessKind::AnalyticRadialInward: {
			auto expected = radial_boundary_point_enclosure(center, radius,
			                                                RadialDirection::Inward);
			return !angle && expected &&
			       rectangle_contains(witness.point(), *expected) &&
			       display_in(*expected);
		}
		case SupNormWitnessKind::DyadicBoundaryPoint: {
			auto expected = theta_zero_boundary_point_enclosure(center, radius);
			return angle && angle->numerator() == 0 && expected &&
			       rectangle_contains(witness.point(), *expected) &&
			       display_in(*expected);
		}
	}
	return false;
}

[[nodiscard]] inline auto checked_sum(std::span<std::size_t const> values)
		-> std::expected<std::size_t, SupNormFailure> {
	auto total = std::size_t{};
	for (auto value : values) {
		if (value > std::numeric_limits<std::size_t>::max() - total) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		total += value;
	}
	return total;
}

[[nodiscard]] inline auto retained_coefficient_count(
		std::optional<CoefficientSupport> const& support)
		-> std::expected<std::size_t, SupNormFailure> {
	if (!support) {
		return std::size_t{};
	}
	auto const difference = static_cast<std::int64_t>(support->last_exponent()) -
	                        static_cast<std::int64_t>(support->first_exponent());
	if (difference < 0 || static_cast<std::uint64_t>(difference) >=
	                          std::numeric_limits<std::size_t>::max()) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	return static_cast<std::size_t>(difference) + 1;
}

[[nodiscard]] inline auto initial_grid_requirement(
		std::optional<CoefficientSupport> const& retained_support,
		std::size_t minimum_grid_size)
		-> std::expected<std::size_t, SupNormFailure> {
	auto retained_count = retained_coefficient_count(retained_support);
	if (!retained_count) {
		return std::unexpected(retained_count.error());
	}
	if (*retained_count > std::numeric_limits<std::size_t>::max() / 4) {
		return std::unexpected(SupNormFailure::ResourceOverflow);
	}
	auto const requested = std::max(minimum_grid_size, *retained_count * 4);
	auto const largest_power_of_two =
			std::bit_floor(std::numeric_limits<std::size_t>::max());
	if (requested == 0 || requested > largest_power_of_two) {
		return std::unexpected(SupNormFailure::ResourceOverflow);
	}
	return std::bit_ceil(requested);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] inline auto valid_work(
		SupNormWork const& work,
		SupNormConfig<Real> const& config,
		SupNormSupportEvidence<Real> const& support)
		-> std::expected<bool, SupNormFailure> {
	auto const categories =
			std::array{work.coefficient_scans(),     work.native_recurrence_steps(),
	               work.point_evaluations(),     work.interval_operations(),
	               work.exact_geometry_proofs(), work.fft_twiddles(),
	               work.fft_butterflies(),       work.arcs_constructed(),
	               work.arcs_evaluated(),        work.arc_refinements(),
	               work.uniform_rebuilds()};
	auto total = checked_sum(categories);
	if (!total) {
		return std::unexpected(total.error());
	}
	auto const adaptive_categories =
			std::array{work.adaptive_coefficient_scans(),
	               work.adaptive_native_recurrence_steps(),
	               work.adaptive_point_evaluations(),
	               work.adaptive_interval_operations(),
	               work.fft_twiddles(),
	               work.fft_butterflies(),
	               work.arcs_constructed(),
	               work.arcs_evaluated(),
	               work.arc_refinements(),
	               work.uniform_rebuilds()};
	auto adaptive = checked_sum(adaptive_categories);
	if (!adaptive) {
		return std::unexpected(adaptive.error());
	}
	auto required_initial_grid = initial_grid_requirement(
			support.retained_nonzero_support(), config.minimum_grid_size());
	if (!required_initial_grid) {
		return std::unexpected(required_initial_grid.error());
	}
	return [&] {
		auto const valid_grid = [](std::size_t size) {
			return size == 0 || std::has_single_bit(size);
		};
		auto const grids_all_zero = work.initial_grid_size() == 0 &&
		                            work.final_grid_size() == 0 &&
		                            work.largest_grid_size() == 0;
		auto const grids_all_nonzero = work.initial_grid_size() != 0 &&
		                               work.final_grid_size() != 0 &&
		                               work.largest_grid_size() != 0;
		return *total == work.total_work_units() &&
		       *adaptive == work.adaptive_work_units() &&
		       work.adaptive_coefficient_scans() <= work.coefficient_scans() &&
		       work.adaptive_native_recurrence_steps() <=
		           work.native_recurrence_steps() &&
		       work.adaptive_point_evaluations() <= work.point_evaluations() &&
		       work.adaptive_interval_operations() <= work.interval_operations() &&
		       work.adaptive_work_units() <= *total &&
		       work.adaptive_work_units() <= config.maximum_adaptive_work() &&
		       work.initial_grid_size() <= work.final_grid_size() &&
		       work.final_grid_size() <= work.largest_grid_size() &&
		       (grids_all_zero || grids_all_nonzero) &&
		       (grids_all_zero ||
		        work.initial_grid_size() >= *required_initial_grid) &&
		       valid_grid(work.initial_grid_size()) &&
		       valid_grid(work.final_grid_size()) &&
		       valid_grid(work.largest_grid_size()) &&
		       work.largest_grid_size() <= config.maximum_grid_size() &&
		       work.arc_refinements() <= config.maximum_refinements() &&
		       work.current_live_arcs() <= work.peak_live_arcs() &&
		       work.peak_live_arcs() <= config.maximum_arc_count();
	}();
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] inline auto valid_memory(
		SupNormMemoryEvidence const& memory,
		SupNormSupportEvidence<Real> const& support)
		-> std::expected<bool, SupNormFailure> {
	auto expected_payload_bytes = std::size_t{};
	if (auto const& allocated = support.source_allocated_range(); allocated) {
		auto const count = static_cast<std::uint64_t>(
				static_cast<std::int64_t>(allocated->last_exponent()) -
				static_cast<std::int64_t>(allocated->first_exponent()) + 1);
		if (count >
		    std::numeric_limits<std::size_t>::max() / sizeof(std::complex<Real>)) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		expected_payload_bytes =
				static_cast<std::size_t>(count) * sizeof(std::complex<Real>);
	}
	auto const components = std::array{memory.prepared_coefficient_bytes(),
	                                   memory.fft_buffer_bytes(),
	                                   memory.fft_scratch_bytes(),
	                                   memory.twiddle_table_bytes(),
	                                   memory.arc_pool_bytes(),
	                                   memory.heap_id_bytes(),
	                                   memory.pending_child_bytes()};
	return checked_sum(components).transform([&](auto total) {
		auto const largest_component = *std::ranges::max_element(components);
		auto const peak = memory.logical_workspace_peak_bytes();
		return memory.source_coefficient_payload_bytes() ==
		           expected_payload_bytes &&
		       (total == 0 ? peak == 0
		                   : largest_component <= peak && peak <= total);
	});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_resource_evidence(
		SupNormEnclosureCandidate<Real> const& candidate) -> bool {
	auto const resource_termination = [&] {
		switch (candidate.termination) {
			case SupNormTermination::MemoryLimit:
			case SupNormTermination::GridLimit:
			case SupNormTermination::RefinementLimit:
			case SupNormTermination::WorkLimit:
				return true;
			case SupNormTermination::LaurentPole:
			case SupNormTermination::AnalyticCompletion:
			case SupNormTermination::CertifiedTolerance:
			case SupNormTermination::PrecisionStall:
				return false;
		}
		return false;
	}();
	if (resource_termination != candidate.resource_evidence.has_value()) {
		return false;
	}
	if (!candidate.resource_evidence) {
		return true;
	}
	auto const& evidence = *candidate.resource_evidence;
	auto const requirements = DiscNormResourceSelector::Requirements{
			.workspace_peak_bytes = evidence.workspace_peak_bytes_requirement(),
			.live_arcs = evidence.live_arcs_requirement(),
			.grid_size = evidence.grid_size_requirement(),
			.refinement_count = evidence.refinement_count_requirement(),
			.adaptive_work = evidence.adaptive_work_requirement()};
	auto const current = DiscNormResourceSelector::Current{
			.workspace_peak_bytes = candidate.memory.logical_workspace_peak_bytes(),
			.live_arcs = candidate.work.current_live_arcs(),
			.grid_size = candidate.work.final_grid_size(),
			.refinement_count = candidate.work.arc_refinements(),
			.adaptive_work_units = candidate.work.adaptive_work_units()};
	if (!requirements.workspace_peak_bytes ||
	    (requirements.grid_size && requirements.refinement_count)) {
		return false;
	}
	if (requirements.grid_size) {
		auto const required_grid = *requirements.grid_size;
		if (!required_grid.upper_bound() ||
		    required_grid.lower_bound() != *required_grid.upper_bound() ||
		    !std::has_single_bit(required_grid.lower_bound())) {
			return false;
		}
		if (current.grid_size == 0) {
			auto initial_grid =
					initial_grid_requirement(candidate.support.retained_nonzero_support(),
			                             candidate.config.minimum_grid_size());
			auto retained_count = retained_coefficient_count(
					candidate.support.retained_nonzero_support());
			if (!initial_grid || !retained_count ||
			    *retained_count > std::numeric_limits<std::size_t>::max() /
			                          sizeof(ComplexRectangle<Real>)) {
				return false;
			}
			auto const required_workspace =
					*retained_count * sizeof(ComplexRectangle<Real>);
			if (required_grid.lower_bound() != *initial_grid ||
			    requirements.workspace_peak_bytes->lower_bound() !=
			        required_workspace ||
			    requirements.workspace_peak_bytes->upper_bound() ||
			    !requirements.live_arcs ||
			    requirements.live_arcs->lower_bound() != *initial_grid ||
			    !requirements.live_arcs->upper_bound() ||
			    *requirements.live_arcs->upper_bound() != *initial_grid ||
			    !requirements.adaptive_work ||
			    requirements.adaptive_work->lower_bound() < *initial_grid) {
				return false;
			}
		} else if (current.grid_size >
		               std::numeric_limits<std::size_t>::max() / 2 ||
		           required_grid.lower_bound() != current.grid_size * 2) {
			return false;
		}
	}
	if (requirements.refinement_count) {
		if (current.grid_size == 0 ||
		    current.refinement_count == std::numeric_limits<std::size_t>::max() ||
		    requirements.refinement_count->lower_bound() !=
		        current.refinement_count + 1 ||
		    !requirements.refinement_count->upper_bound() ||
		    *requirements.refinement_count->upper_bound() !=
		        current.refinement_count + 1) {
			return false;
		}
	}
	auto selected =
			DiscNormResourceSelector::select(requirements, current, candidate.config);
	if (!selected ||
	    !std::holds_alternative<SupNormResourceEvidence>(*selected)) {
		return false;
	}
	auto const& selected_evidence = std::get<SupNormResourceEvidence>(*selected);
	auto const expected_termination = [&] {
		switch (selected_evidence.kind()) {
			case SupNormResourceKind::WorkspacePeakBytes:
			case SupNormResourceKind::LiveArcs:
				return SupNormTermination::MemoryLimit;
			case SupNormResourceKind::GridSize:
				return SupNormTermination::GridLimit;
			case SupNormResourceKind::RefinementCount:
				return SupNormTermination::RefinementLimit;
			case SupNormResourceKind::AdaptiveWork:
				return SupNormTermination::WorkLimit;
		}
		return SupNormTermination::PrecisionStall;
	}();
	return candidate.termination == expected_termination &&
	       evidence.kind() == selected_evidence.kind() &&
	       evidence.current() == selected_evidence.current() &&
	       evidence.required_next_lower_bound() ==
	           selected_evidence.required_next_lower_bound() &&
	       evidence.required_next_upper_bound() ==
	           selected_evidence.required_next_upper_bound();
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_analytic_evidence(
		SupNormEnclosureCandidate<Real> const& candidate) -> bool {
	auto const analytic = candidate.analytic_method;
	auto const& source = candidate.support.source_nonzero_support();
	auto const applicable = [&]() -> std::optional<SupNormAnalyticMethod> {
		if (!source) {
			return SupNormAnalyticMethod::Zero;
		}
		if (source->nonzero_count() == 1 && source->first_exponent() == 0 &&
		    source->last_exponent() == 0) {
			return SupNormAnalyticMethod::Constant;
		}
		if (candidate.radius == Real{}) {
			return SupNormAnalyticMethod::PointDisc;
		}
		if (source->nonzero_count() == 1 &&
		    source->first_exponent() == source->last_exponent() &&
		    source->first_exponent() != 0 &&
		    (candidate.support.source_basis() == Basis::Monomial ||
		     candidate.support.source_basis() == Basis::Laurent)) {
			return SupNormAnalyticMethod::SingleMonomial;
		}
		return std::nullopt;
	}();
	if (candidate.termination == SupNormTermination::LaurentPole) {
		return !analytic;
	}
	if (candidate.termination == SupNormTermination::AnalyticCompletion) {
		if (!analytic || !applicable || *analytic != *applicable ||
		    !valid_analytic_method(*analytic)) {
			return false;
		}
	} else {
		return !analytic && !applicable;
	}
	auto const witness_kind = candidate.witness
	                              ? std::optional{candidate.witness->kind()}
	                              : std::nullopt;
	switch (*analytic) {
		case SupNormAnalyticMethod::Zero:
			return !source && candidate.lower_bound == Real{} &&
			       candidate.upper_bound == Real{} &&
			       candidate.rigor == SupNormRigor::Exact &&
			       witness_kind == SupNormWitnessKind::CenterPoint;
		case SupNormAnalyticMethod::Constant:
			return source && source->nonzero_count() == 1 &&
			       source->first_exponent() == 0 && source->last_exponent() == 0 &&
			       witness_kind == SupNormWitnessKind::CenterPoint;
		case SupNormAnalyticMethod::PointDisc:
			return source &&
			       !(source->nonzero_count() == 1 && source->first_exponent() == 0 &&
			         source->last_exponent() == 0) &&
			       candidate.radius == Real{} &&
			       witness_kind == SupNormWitnessKind::CenterPoint;
		case SupNormAnalyticMethod::SingleMonomial: {
			if (candidate.radius == Real{} || !source ||
			    source->nonzero_count() != 1 ||
			    source->first_exponent() != source->last_exponent() ||
			    (candidate.support.source_basis() != Basis::Monomial &&
			     candidate.support.source_basis() != Basis::Laurent)) {
				return false;
			}
			auto const exponent = source->first_exponent();
			if (exponent > 0) {
				return candidate.center == std::complex<Real>{}
				           ? witness_kind == SupNormWitnessKind::DyadicBoundaryPoint
				           : witness_kind == SupNormWitnessKind::AnalyticRadialOutward;
			}
			return exponent < 0 &&
			       witness_kind == SupNormWitnessKind::AnalyticRadialInward;
		}
	}
	return false;
}
}  // namespace report_validation

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto make_validated_enclosure_state(
		SupNormEnclosureCandidate<Real> candidate)
		-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
                     SupNormFailure> {
	auto const pole = candidate.termination == SupNormTermination::LaurentPole;
	auto const positive_infinity = [](Real value) {
		return std::isinf(value) && value > Real{};
	};
	if (!std::isfinite(candidate.center.real()) ||
	    !std::isfinite(candidate.center.imag()) ||
	    !std::isfinite(candidate.radius) || candidate.radius < Real{} ||
	    !report_validation::valid_rigor(candidate.rigor) ||
	    !report_validation::valid_termination(candidate.termination) ||
	    !report_validation::valid_support_evidence(candidate.support) ||
	    !report_validation::valid_tail(candidate.tail, candidate.support,
	                                   candidate.config, pole) ||
	    !report_validation::valid_resource_evidence(candidate) ||
	    !report_validation::valid_analytic_evidence(candidate) ||
	    (pole
	         ? (!positive_infinity(candidate.lower_bound) ||
	            !positive_infinity(candidate.upper_bound) ||
	            candidate.rigor != SupNormRigor::Exact || candidate.witness ||
	            candidate.gap_certificate ||
	            candidate.support.source_basis() != Basis::Laurent ||
	            !candidate.support.source_nonzero_support() ||
	            candidate.support.source_nonzero_support()->first_exponent() >= 0)
	         : (!std::isfinite(candidate.lower_bound) ||
	            !std::isfinite(candidate.upper_bound) ||
	            candidate.lower_bound < Real{} ||
	            candidate.lower_bound > candidate.upper_bound ||
	            (candidate.rigor == SupNormRigor::Exact &&
	             candidate.lower_bound != candidate.upper_bound) ||
	            !candidate.witness || !candidate.gap_certificate ||
	            !report_validation::valid_witness(
									*candidate.witness, candidate.lower_bound, candidate.center,
									candidate.radius)))) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto const negative_laurent_support =
			candidate.support.source_basis() == Basis::Laurent &&
			candidate.support.source_nonzero_support() &&
			candidate.support.source_nonzero_support()->first_exponent() < 0;
	if (negative_laurent_support) {
		auto contains_zero =
				closed_disc_contains_zero_exact(candidate.center, candidate.radius);
		if (!contains_zero) {
			return std::unexpected(contains_zero.error());
		}
		if (*contains_zero != pole) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
	} else if (pole) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	if (!pole) {
		auto expected_gap = SupNormGapCertificate<Real>::create(
				candidate.lower_bound, candidate.upper_bound, candidate.config);
		if (!expected_gap) {
			return std::unexpected(expected_gap.error());
		}
		if (candidate.gap_certificate->gap_upper_bound() !=
		        expected_gap->gap_upper_bound() ||
		    candidate.gap_certificate->tolerance_lower_bound() !=
		        expected_gap->tolerance_lower_bound() ||
		    (candidate.termination == SupNormTermination::CertifiedTolerance &&
		     !candidate.gap_certificate->certified()) ||
		    (candidate.termination != SupNormTermination::CertifiedTolerance &&
		     candidate.termination != SupNormTermination::AnalyticCompletion &&
		     candidate.gap_certificate->certified()) ||
		    (candidate.rigor == SupNormRigor::Exact &&
		     candidate.gap_certificate->certified() &&
		     candidate.termination != SupNormTermination::AnalyticCompletion)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
	}
	auto work_valid = report_validation::valid_work(
			candidate.work, candidate.config, candidate.support);
	if (!work_valid) {
		return std::unexpected(work_valid.error());
	}
	auto memory_valid =
			report_validation::valid_memory(candidate.memory, candidate.support);
	if (!memory_valid) {
		return std::unexpected(memory_valid.error());
	}
	if (!*work_valid || !*memory_valid ||
	    candidate.memory.logical_workspace_peak_bytes() >
	        candidate.config.maximum_workspace_bytes()) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	try {
		auto state = std::make_shared<SupNormEnclosureState<Real> const>(
				SupNormEnclosureState<Real>{
						.lower_bound = candidate.lower_bound,
						.upper_bound = candidate.upper_bound,
						.center = candidate.center,
						.radius = candidate.radius,
						.rigor = candidate.rigor,
						.termination = candidate.termination,
						.analytic_method = candidate.analytic_method,
						.support = std::move(candidate.support),
						.tail = std::move(candidate.tail),
						.witness = std::move(candidate.witness),
						.work = std::move(candidate.work),
						.memory = std::move(candidate.memory),
						.resource_evidence = std::move(candidate.resource_evidence),
						.gap_certificate = std::move(candidate.gap_certificate),
						.config = std::move(candidate.config)});
		return state;
	} catch (std::bad_alloc const&) {
		return std::unexpected(SupNormFailure::AllocationFailure);
	}
}

namespace exact_geometry {
using boost::multiprecision::cpp_int;

struct BinaryRational {
	cpp_int significand{};
	int exponent{};
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
consteval void verify_binary_endpoint_bounds() {
	static_assert(std::numeric_limits<Real>::radix == 2,
	              "Exact disc geometry requires a binary endpoint");
	static_assert(std::numeric_limits<Real>::digits > 0);
	constexpr auto digits =
			static_cast<std::int64_t>(std::numeric_limits<Real>::digits);
	constexpr auto conservative_minimum =
			static_cast<std::int64_t>(std::numeric_limits<Real>::min_exponent) -
			(2 * digits);
	constexpr auto conservative_maximum =
			static_cast<std::int64_t>(std::numeric_limits<Real>::max_exponent);
	static_assert(conservative_minimum >=
	              static_cast<std::int64_t>(std::numeric_limits<int>::min()) / 2);
	static_assert(conservative_maximum <=
	              static_cast<std::int64_t>(std::numeric_limits<int>::max()) / 2);
	constexpr auto squared_span =
			2 * (conservative_maximum - conservative_minimum);
	static_assert(squared_span <= static_cast<std::int64_t>(
																		std::numeric_limits<unsigned>::max()));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto decompose(Real value)
		-> std::expected<BinaryRational, SupNormFailure> {
	verify_binary_endpoint_bounds<Real>();
	if (value == Real{}) {
		return BinaryRational{};
	}
	auto exponent = 0;
	auto fraction = std::frexp(std::fabs(value), &exponent);
	auto significand = cpp_int{};
	// A finite binary Real is a dyadic. Scaling by two and subtracting one are
	// exact for this normalized fraction, including when intermediates use
	// excess binary precision; assignment never depends on object layout.
	for (auto bit = 0; bit < std::numeric_limits<Real>::digits; ++bit) {
		fraction = std::ldexp(fraction, 1);
		significand <<= 1U;
		if (fraction >= Real{1}) {
			++significand;
			fraction -= Real{1};
		}
	}
	exponent -= std::numeric_limits<Real>::digits;
	if (fraction != Real{} || significand == 0) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	while ((significand & 1) == 0) {
		significand >>= 1U;
		++exponent;
	}
	return BinaryRational{std::move(significand), exponent};
}

[[nodiscard]] inline auto square(BinaryRational const& value)
		-> std::expected<BinaryRational, SupNormFailure> {
	if (value.significand == 0) {
		return BinaryRational{};
	}
	if (value.exponent < std::numeric_limits<int>::min() / 2 ||
	    value.exponent > std::numeric_limits<int>::max() / 2) {
		return std::unexpected(SupNormFailure::ResourceOverflow);
	}
	return BinaryRational{value.significand * value.significand,
	                      value.exponent * 2};
}

[[nodiscard]] inline auto add(BinaryRational const& left,
                              BinaryRational const& right)
		-> std::expected<BinaryRational, SupNormFailure> {
	if (left.significand == 0) {
		return right;
	}
	if (right.significand == 0) {
		return left;
	}
	auto const exponent = std::min(left.exponent, right.exponent);
	auto const left_difference =
			static_cast<std::int64_t>(left.exponent) - exponent;
	auto const right_difference =
			static_cast<std::int64_t>(right.exponent) - exponent;
	if (left_difference < 0 || right_difference < 0 ||
	    left_difference > std::numeric_limits<unsigned>::max() ||
	    right_difference > std::numeric_limits<unsigned>::max()) {
		return std::unexpected(SupNormFailure::ResourceOverflow);
	}
	auto const left_shift = static_cast<unsigned>(left_difference);
	auto const right_shift = static_cast<unsigned>(right_difference);
	return BinaryRational{
			(left.significand << left_shift) + (right.significand << right_shift),
			exponent};
}

[[nodiscard]] inline auto less_equal(BinaryRational const& left,
                                     BinaryRational const& right)
		-> std::expected<bool, SupNormFailure> {
	if (left.significand == 0) {
		return true;
	}
	if (right.significand == 0) {
		return false;
	}
	auto const exponent = std::min(left.exponent, right.exponent);
	auto const left_difference =
			static_cast<std::int64_t>(left.exponent) - exponent;
	auto const right_difference =
			static_cast<std::int64_t>(right.exponent) - exponent;
	if (left_difference < 0 || right_difference < 0 ||
	    left_difference > std::numeric_limits<unsigned>::max() ||
	    right_difference > std::numeric_limits<unsigned>::max()) {
		return std::unexpected(SupNormFailure::ResourceOverflow);
	}
	auto const left_shift = static_cast<unsigned>(left_difference);
	auto const right_shift = static_cast<unsigned>(right_difference);
	return (left.significand << left_shift) <= (right.significand << right_shift);
}

[[nodiscard]] inline auto subtract_positive(BinaryRational const& left,
                                            BinaryRational const& right)
		-> std::expected<BinaryRational, SupNormFailure> {
	if (left.significand == 0) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto const exponent = std::min(left.exponent, right.exponent);
	auto const left_difference =
			static_cast<std::int64_t>(left.exponent) - exponent;
	auto const right_difference =
			static_cast<std::int64_t>(right.exponent) - exponent;
	if (left_difference < 0 || right_difference < 0 ||
	    left_difference > std::numeric_limits<unsigned>::max() ||
	    right_difference > std::numeric_limits<unsigned>::max()) {
		return std::unexpected(SupNormFailure::ResourceOverflow);
	}
	cpp_int const left_aligned = left.significand
	                             << static_cast<unsigned>(left_difference);
	cpp_int const right_aligned = right.significand
	                              << static_cast<unsigned>(right_difference);
	if (left_aligned <= right_aligned) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	cpp_int difference = left_aligned - right_aligned;
	auto normalized_exponent = exponent;
	while ((difference & 1) == 0) {
		difference >>= 1U;
		if (normalized_exponent == std::numeric_limits<int>::max()) {
			return std::unexpected(SupNormFailure::ResourceOverflow);
		}
		++normalized_exponent;
	}
	return BinaryRational{std::move(difference), normalized_exponent};
}
}  // namespace exact_geometry

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto closed_disc_contains_zero_exact(std::complex<Real> center,
                                                   Real radius,
                                                   DiscNormWorkLedger* ledger)
		-> std::expected<bool, SupNormFailure> {
	if (!std::isfinite(center.real()) || !std::isfinite(center.imag())) {
		return std::unexpected(SupNormFailure::NonFiniteCenter);
	}
	if (!std::isfinite(radius) || radius < Real{}) {
		return std::unexpected(SupNormFailure::InvalidRadius);
	}
	try {
		auto const squared = [](Real value) {
			return exact_geometry::decompose(value).and_then(
					[](auto const& binary) { return exact_geometry::square(binary); });
		};
		auto real_square = squared(center.real());
		if (!real_square) {
			return std::unexpected(real_square.error());
		}
		auto imaginary_square = squared(center.imag());
		if (!imaginary_square) {
			return std::unexpected(imaginary_square.error());
		}
		auto center_square = exact_geometry::add(*real_square, *imaginary_square);
		if (!center_square) {
			return std::unexpected(center_square.error());
		}
		auto radius_square = squared(radius);
		if (!radius_square) {
			return std::unexpected(radius_square.error());
		}
		auto comparison =
				exact_geometry::less_equal(*center_square, *radius_square);
		if (!comparison) {
			return std::unexpected(comparison.error());
		}
		auto charged = charge_exact_geometry_proofs(ledger);
		if (!charged) {
			return std::unexpected(charged.error());
		}
		return *comparison;
	} catch (std::bad_alloc const&) {
		return std::unexpected(SupNormFailure::AllocationFailure);
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finite_complex_magnitude_enclosure(
		std::complex<Real> value,
		DiscNormWorkLedger* ledger)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (!std::isfinite(value.real()) || !std::isfinite(value.imag())) {
		return std::unexpected(SupNormFailure::NonFiniteCoefficient);
	}
	auto finish =
			[&](Interval result,
	        bool exact_dyadic_proof) -> std::expected<Interval, SupNormFailure> {
		auto interval_charged = charge_interval_operations(ledger);
		if (!interval_charged) {
			return std::unexpected(interval_charged.error());
		}
		if (exact_dyadic_proof) {
			auto proof_charged = charge_exact_geometry_proofs(ledger);
			if (!proof_charged) {
				return std::unexpected(proof_charged.error());
			}
		}
		return result;
	};
	if (value.imag() == Real{}) {
		return finish(Interval::point(std::fabs(value.real())), false);
	}
	if (value.real() == Real{}) {
		return finish(Interval::point(std::fabs(value.imag())), false);
	}
	try {
		auto const squared = [](Real component) {
			return exact_geometry::decompose(component).and_then(
					[](auto const& binary) { return exact_geometry::square(binary); });
		};
		auto real_square = squared(value.real());
		if (!real_square) {
			return std::unexpected(real_square.error());
		}
		auto imaginary_square = squared(value.imag());
		if (!imaginary_square) {
			return std::unexpected(imaginary_square.error());
		}
		auto sum = exact_geometry::add(*real_square, *imaginary_square);
		if (!sum) {
			return std::unexpected(sum.error());
		}
		auto compare_square = [&](Real candidate)
				-> std::expected<std::pair<bool, bool>, SupNormFailure> {
			auto candidate_square = squared(candidate);
			if (!candidate_square) {
				return std::unexpected(candidate_square.error());
			}
			auto candidate_le_sum =
					exact_geometry::less_equal(*candidate_square, *sum);
			if (!candidate_le_sum) {
				return std::unexpected(candidate_le_sum.error());
			}
			auto sum_le_candidate =
					exact_geometry::less_equal(*sum, *candidate_square);
			if (!sum_le_candidate) {
				return std::unexpected(sum_le_candidate.error());
			}
			return std::pair{*candidate_le_sum, *sum_le_candidate};
		};

		auto candidate = std::hypot(value.real(), value.imag());
		if (!std::isfinite(candidate)) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		auto ordering = compare_square(candidate);
		if (!ordering) {
			return std::unexpected(ordering.error());
		}
		if (ordering->first && ordering->second) {
			return finish(Interval::point(candidate), true);
		}
		// The libm value is only a starting point. Every accepted endpoint is
		// proved by exact dyadic square comparison; failure to find an adjacent
		// bracket is a typed arithmetic failure, never an unverified estimate.
		for (auto step = 0; step < (std::numeric_limits<Real>::digits + 4);
		     ++step) {
			if (ordering->first) {
				auto const upper =
						std::nextafter(candidate, std::numeric_limits<Real>::infinity());
				if (!std::isfinite(upper)) {
					return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
				}
				auto upper_ordering = compare_square(upper);
				if (!upper_ordering) {
					return std::unexpected(upper_ordering.error());
				}
				if (upper_ordering->second) {
					return finish(Interval{candidate, upper}, true);
				}
				candidate = upper;
				ordering = upper_ordering;
			} else {
				auto const lower = std::nextafter(candidate, Real{});
				auto lower_ordering = compare_square(lower);
				if (!lower_ordering) {
					return std::unexpected(lower_ordering.error());
				}
				if (lower_ordering->first) {
					return finish(Interval{lower, candidate}, true);
				}
				candidate = lower;
				ordering = lower_ordering;
			}
		}
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	} catch (std::bad_alloc const&) {
		return std::unexpected(SupNormFailure::AllocationFailure);
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto positive_distance_from_origin_to_disc_enclosure(
		std::complex<Real> center,
		Real radius,
		DiscNormWorkLedger* ledger = nullptr)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	if (!std::isfinite(center.real()) || !std::isfinite(center.imag())) {
		return std::unexpected(SupNormFailure::NonFiniteCenter);
	}
	if (!std::isfinite(radius) || radius < Real{}) {
		return std::unexpected(SupNormFailure::InvalidRadius);
	}
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto magnitude = finite_complex_magnitude_enclosure(center, ledger);
	if (!magnitude) {
		return std::unexpected(magnitude.error());
	}
	auto const coarse = *magnitude - Interval::point(radius);
	if (coarse.is_empty() || !std::isfinite(coarse.upper_unchecked()) ||
	    coarse.upper_unchecked() <= Real{}) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto coarse_charged = charge_interval_operations(ledger);
	if (!coarse_charged) {
		return std::unexpected(coarse_charged.error());
	}
	if (coarse.lower_unchecked() > Real{}) {
		return coarse;
	}
	try {
		auto const squared = [](Real value) {
			return exact_geometry::decompose(value).and_then(
					[](auto const& binary) { return exact_geometry::square(binary); });
		};
		auto real_square = squared(center.real());
		if (!real_square) {
			return std::unexpected(real_square.error());
		}
		auto imaginary_square = squared(center.imag());
		if (!imaginary_square) {
			return std::unexpected(imaginary_square.error());
		}
		auto center_square = exact_geometry::add(*real_square, *imaginary_square);
		if (!center_square) {
			return std::unexpected(center_square.error());
		}
		auto radius_square = squared(radius);
		if (!radius_square) {
			return std::unexpected(radius_square.error());
		}
		auto squared_gap =
				exact_geometry::subtract_positive(*center_square, *radius_square);
		if (!squared_gap) {
			return std::unexpected(squared_gap.error());
		}
		auto proof_charged = charge_exact_geometry_proofs(ledger);
		if (!proof_charged) {
			return std::unexpected(proof_charged.error());
		}
		auto const denominator = *magnitude + Interval::point(radius);
		if (denominator.is_empty() ||
		    !std::isfinite(denominator.upper_unchecked()) ||
		    denominator.upper_unchecked() <= Real{}) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		auto denominator_charged = charge_interval_operations(ledger);
		if (!denominator_charged) {
			return std::unexpected(denominator_charged.error());
		}
		// For S=|c|^2-R^2>0, delta=S/(|c|+R).  If
		// 2^a <= S and |c|+R < 2^b, then 2^(a-b) is a strict,
		// representable lower bound whenever that power is supported by Real.
		// This avoids overflowing S near the largest finite endpoint.
		auto const significand_msb =
				boost::multiprecision::msb(squared_gap->significand);
		auto const numerator_floor_exponent =
				static_cast<std::int64_t>(squared_gap->exponent) +
				static_cast<std::int64_t>(significand_msb);
		auto denominator_ceiling_exponent = 0;
		(void)std::frexp(denominator.upper_unchecked(),
		                 &denominator_ceiling_exponent);
		auto const lower_exponent =
				numerator_floor_exponent - denominator_ceiling_exponent;
		constexpr auto minimum_subnormal_exponent =
				static_cast<std::int64_t>(std::numeric_limits<Real>::min_exponent) -
				static_cast<std::int64_t>(std::numeric_limits<Real>::digits);
		if (lower_exponent < minimum_subnormal_exponent) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		if (lower_exponent < std::numeric_limits<int>::min() ||
		    lower_exponent > std::numeric_limits<int>::max()) {
			return std::unexpected(SupNormFailure::ResourceOverflow);
		}
		auto const positive_lower =
				std::ldexp(Real{1}, static_cast<int>(lower_exponent));
		if (!std::isfinite(positive_lower) || positive_lower <= Real{} ||
		    positive_lower > coarse.upper_unchecked()) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		return Interval{positive_lower, coarse.upper_unchecked()};
	} catch (std::bad_alloc const&) {
		return std::unexpected(SupNormFailure::AllocationFailure);
	}
}

namespace rectangular {
template <quest_qsvt::intervals::production_interval_endpoint Real>
using Interval = quest_qsvt::intervals::interval<Real>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto point(std::complex<Real> value) -> ComplexRectangle<Real> {
	return {Interval<Real>::point(value.real()),
	        Interval<Real>::point(value.imag())};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto real(Interval<Real> value) -> ComplexRectangle<Real> {
	return {value, Interval<Real>::point(Real{})};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto add(ComplexRectangle<Real> const& left,
                       ComplexRectangle<Real> const& right)
		-> ComplexRectangle<Real> {
	return {left.real() + right.real(), left.imaginary() + right.imaginary()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto subtract(ComplexRectangle<Real> const& left,
                            ComplexRectangle<Real> const& right)
		-> ComplexRectangle<Real> {
	return {left.real() - right.real(), left.imaginary() - right.imaginary()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto multiply(ComplexRectangle<Real> const& left,
                            ComplexRectangle<Real> const& right)
		-> ComplexRectangle<Real> {
	return {
			(left.real() * right.real()) - (left.imaginary() * right.imaginary()),
			(left.real() * right.imaginary()) + (left.imaginary() * right.real())};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto scale(ComplexRectangle<Real> const& value,
                         Interval<Real> const& factor)
		-> ComplexRectangle<Real> {
	return {value.real() * factor, value.imaginary() * factor};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto divide(ComplexRectangle<Real> const& value,
                          Interval<Real> const& divisor)
		-> ComplexRectangle<Real> {
	return {value.real() / divisor, value.imaginary() / divisor};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finite(ComplexRectangle<Real> const& value) -> bool {
	return !value.real().is_empty() && !value.imaginary().is_empty() &&
	       std::isfinite(value.real().lower_unchecked()) &&
	       std::isfinite(value.real().upper_unchecked()) &&
	       std::isfinite(value.imaginary().lower_unchecked()) &&
	       std::isfinite(value.imaginary().upper_unchecked());
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto reciprocal(ComplexRectangle<Real> const& value)
		-> std::expected<ComplexRectangle<Real>, SupNormFailure> {
	auto const denominator =
			(value.real() * value.real()) + (value.imaginary() * value.imaginary());
	if (denominator.is_empty() || denominator.lower_unchecked() <= Real{} ||
	    !std::isfinite(denominator.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto result = ComplexRectangle<Real>{
			value.real() / denominator,
			(Interval<Real>::point(Real{}) - value.imaginary()) / denominator};
	if (!finite(result)) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto power_nonnegative(ComplexRectangle<Real> base,
                                     std::uint64_t exponent)
		-> std::expected<ComplexRectangle<Real>, SupNormFailure> {
	auto result = point(std::complex<Real>{Real{1}, Real{}});
	while (exponent != 0) {
		if ((exponent & 1U) != 0U) {
			result = multiply(result, base);
			if (!finite(result)) {
				return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
			}
		}
		exponent >>= 1U;
		if (exponent != 0) {
			base = multiply(base, base);
			if (!finite(base)) {
				return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
			}
		}
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto magnitude(ComplexRectangle<Real> const& value)
		-> std::expected<Interval<Real>, SupNormFailure> {
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	if (!finite(value)) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto const component_magnitude = [](Interval<Real> const& component) {
		auto const lower = component.contains(Real{})
		                       ? Real{}
		                       : std::min(std::fabs(component.lower_unchecked()),
		                                  std::fabs(component.upper_unchecked()));
		auto const upper = std::max(std::fabs(component.lower_unchecked()),
		                            std::fabs(component.upper_unchecked()));
		return Interval<Real>{lower, upper};
	};
	auto const real_magnitude = component_magnitude(value.real());
	auto const imaginary_magnitude = component_magnitude(value.imaginary());
	auto result =
			quest_qsvt::intervals::sqrt((real_magnitude * real_magnitude) +
	                                (imaginary_magnitude * imaginary_magnitude));
	if (result.is_empty() || !std::isfinite(result.lower_unchecked()) ||
	    !std::isfinite(result.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return result;
}
}  // namespace rectangular

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto nonnegative_index_interval(std::uint64_t value)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (value > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	auto const candidate = static_cast<Real>(value);
	if (!std::isfinite(candidate) || candidate < Real{}) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto const candidate_integer = static_cast<std::uint64_t>(candidate);
	if (candidate_integer == value) {
		return Interval::point(candidate);
	}
	if (candidate_integer < value) {
		auto const upper =
				std::nextafter(candidate, std::numeric_limits<Real>::infinity());
		if (!std::isfinite(upper) || static_cast<std::uint64_t>(upper) < value) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		return Interval{candidate, upper};
	}
	auto const lower = std::nextafter(candidate, Real{});
	if (lower < Real{} || static_cast<std::uint64_t>(lower) > value) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return Interval{lower, candidate};
}

template <quest_qsvt::intervals::production_interval_endpoint Real, Basis B>
[[nodiscard]] auto evaluate_native_at_rectangle(
		Polynomial<std::complex<Real>, B> const& polynomial,
		ComplexRectangle<Real> const& z,
		std::optional<CoefficientSupport> const& active_support)
		-> std::expected<ComplexRectangle<Real>, SupNormFailure> {
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	using Interval = rectangular::Interval<Real>;
	auto const zero = rectangular::point(std::complex<Real>{});
	auto const one = rectangular::point(std::complex<Real>{Real{1}, Real{}});
	if (!rectangular::finite(z)) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto const coefficient = [&](std::size_t index) {
		return rectangular::point(
				polynomial.coeffs_dense()[static_cast<Eigen::Index>(index)]);
	};
	auto const count = static_cast<std::size_t>(polynomial.coeffs_dense().size());
	auto result = zero;
	if (!active_support) {
		return result;
	}
	if constexpr (B == Basis::Monomial || B == Basis::Laurent) {
		auto const offset = static_cast<std::int64_t>(polynomial.offset());
		auto const first_exponent =
				static_cast<std::int64_t>(active_support->first_exponent());
		auto const last_exponent =
				static_cast<std::int64_t>(active_support->last_exponent());
		if (first_exponent < offset || last_exponent < first_exponent ||
		    last_exponent - offset >= static_cast<std::int64_t>(count)) {
			return std::unexpected(SupNormFailure::InvalidSupport);
		}
		auto const first_index = static_cast<std::size_t>(first_exponent - offset);
		auto const last_index = static_cast<std::size_t>(last_exponent - offset);
		result = coefficient(last_index);
		for (auto index = last_index; index != first_index; --index) {
			result = rectangular::add(coefficient(index - 1),
			                          rectangular::multiply(z, result));
		}
		if (first_exponent != 0) {
			auto factor = rectangular::power_nonnegative(
					z, static_cast<std::uint64_t>(first_exponent > 0 ? first_exponent
			                                                     : -first_exponent));
			if (!factor) {
				return std::unexpected(factor.error());
			}
			if (first_exponent < 0) {
				factor = rectangular::reciprocal(*factor);
				if (!factor) {
					return std::unexpected(factor.error());
				}
			}
			result = rectangular::multiply(result, *factor);
		}
	} else {
		auto accumulate = [&](std::size_t index,
		                      ComplexRectangle<Real> const& basis_value) {
			result = rectangular::add(
					result, rectangular::multiply(coefficient(index), basis_value));
		};
		auto const first_exponent = active_support->first_exponent();
		auto const last_exponent = active_support->last_exponent();
		if (first_exponent < 0 || last_exponent < first_exponent ||
		    static_cast<std::uint64_t>(last_exponent) >= count) {
			return std::unexpected(SupNormFailure::InvalidSupport);
		}
		auto const active_count = static_cast<std::size_t>(last_exponent) + 1;
		if (active_count != 0) {
			auto previous_previous = one;
			accumulate(0, previous_previous);
			if (active_count > 1) {
				auto previous = [&] {
					if constexpr (B == Basis::Chebyshev) {
						return z;
					} else if constexpr (B == Basis::Hermite) {
						auto const multiplier = polynomial.params().hermite_convention() ==
						                                HermiteConvention::Physicists
						                            ? Real{2}
						                            : Real{1};
						return rectangular::scale(z, Interval::point(multiplier));
					} else if constexpr (B == Basis::Laguerre) {
						return rectangular::subtract(
								rectangular::real(
										Interval::point(Real{1}) +
										Interval::point(polynomial.params().laguerre_alpha())),
								z);
					} else {
						auto const alpha =
								Interval::point(polynomial.params().jacobi_alpha());
						auto const beta =
								Interval::point(polynomial.params().jacobi_beta());
						auto const two = Interval::point(Real{2});
						return rectangular::add(
								rectangular::real((alpha - beta) / two),
								rectangular::scale(z, (alpha + beta + two) / two));
					}
				}();
				accumulate(1, previous);
				for (auto index = std::size_t{2}; index < active_count; ++index) {
					auto index_interval = nonnegative_index_interval<Real>(index);
					if (!index_interval) {
						return std::unexpected(index_interval.error());
					}
					auto const one_interval = Interval::point(Real{1});
					auto const two_interval = Interval::point(Real{2});
					auto const n = *index_interval;
					auto const k = n - one_interval;
					auto current = [&] {
						if constexpr (B == Basis::Chebyshev) {
							return rectangular::subtract(
									rectangular::scale(rectangular::multiply(z, previous),
							                       Interval::point(Real{2})),
									previous_previous);
						} else if constexpr (B == Basis::Hermite) {
							auto const physicists =
									polynomial.params().hermite_convention() ==
									HermiteConvention::Physicists;
							return rectangular::subtract(
									rectangular::scale(
											rectangular::multiply(z, previous),
											Interval::point(physicists ? Real{2} : Real{1})),
									rectangular::scale(previous_previous,
							                       physicists ? two_interval * k : k));
						} else if constexpr (B == Basis::Laguerre) {
							auto const alpha =
									Interval::point(polynomial.params().laguerre_alpha());
							// Form the recurrence coefficient as an interval expression;
							// source parameters and integer degrees are not point-rounded.
							auto const leading = (two_interval * k) + one_interval + alpha;
							auto numerator = rectangular::subtract(
									rectangular::multiply(
											rectangular::subtract(rectangular::real(leading), z),
											previous),
									rectangular::scale(previous_previous, k + alpha));
							return rectangular::divide(numerator, k + one_interval);
						} else {
							auto const alpha =
									Interval::point(polynomial.params().jacobi_alpha());
							auto const beta =
									Interval::point(polynomial.params().jacobi_beta());
							auto const two = two_interval;
							auto const two_n_ab = (two * n) + alpha + beta;
							auto const denominator =
									two * n * (n + alpha + beta) * (two_n_ab - two);
							auto const x_coefficient =
									((two_n_ab - one_interval) * two_n_ab * (two_n_ab - two)) /
									denominator;
							auto const constant_coefficient =
									((two_n_ab - one_interval) *
							     ((alpha * alpha) - (beta * beta))) /
									denominator;
							auto const previous_coefficient =
									(two * (n + alpha - one_interval) *
							     (n + beta - one_interval) * two_n_ab) /
									denominator;
							return rectangular::subtract(
									rectangular::multiply(
											rectangular::add(rectangular::scale(z, x_coefficient),
							                         rectangular::real(constant_coefficient)),
											previous),
									rectangular::scale(previous_previous, previous_coefficient));
						}
					}();
					if (!rectangular::finite(current)) {
						return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
					}
					accumulate(index, current);
					previous_previous = previous;
					previous = current;
				}
			}
		}
	}
	if (!rectangular::finite(result)) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real, Basis B>
[[nodiscard]] auto evaluate_native_at_point(
		Polynomial<std::complex<Real>, B> const& polynomial,
		std::complex<Real> point,
		std::optional<CoefficientSupport> const& active_support)
		-> std::expected<ComplexRectangle<Real>, SupNormFailure> {
	return evaluate_native_at_rectangle(polynomial, rectangular::point(point),
	                                    active_support);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct DiscNormSourceMetadata {
	Basis basis;
	BasisParams<Real> parameters;
	std::optional<ExponentRange> allocated_range;
	std::optional<CoefficientSupport> nonzero_support;
	std::optional<std::complex<Real>> sole_nonzero_coefficient;
	std::size_t coefficient_payload_bytes;
	std::size_t coefficient_count;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto native_point_recurrence_steps(
		DiscNormSourceMetadata<Real> const& source)
		-> std::expected<std::size_t, SupNormFailure> {
	if (!source.nonzero_support) {
		return std::size_t{};
	}
	auto const first = source.nonzero_support->first_exponent();
	auto const last = source.nonzero_support->last_exponent();
	if (last < first) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	if (source.basis == Basis::Monomial || source.basis == Basis::Laurent) {
		return static_cast<std::size_t>(static_cast<std::int64_t>(last) -
		                                static_cast<std::int64_t>(first));
	}
	if (first < 0) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	return static_cast<std::size_t>(last);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto rescan_disc_norm_source(
		DiscNormPolynomialVariant<Real> const& polynomial)
		-> std::expected<DiscNormSourceMetadata<Real>, SupNormFailure> {
	return std::visit(
			[](auto const& value)
					-> std::expected<DiscNormSourceMetadata<Real>, SupNormFailure> {
				using PolynomialType = std::remove_cvref_t<decltype(value)>;
				if constexpr (PolynomialType::basis_v == Basis::Hermite) {
					switch (value.params().hermite_convention()) {
						case HermiteConvention::Probabilists:
						case HermiteConvention::Physicists:
							break;
						default:
							return std::unexpected(SupNormFailure::InvalidBasisParameters);
					}
				} else if constexpr (PolynomialType::basis_v == Basis::Laguerre) {
					auto const alpha = value.params().laguerre_alpha();
					if (!std::isfinite(alpha) || alpha <= Real{-1}) {
						return std::unexpected(SupNormFailure::InvalidBasisParameters);
					}
				} else if constexpr (PolynomialType::basis_v == Basis::Jacobi) {
					auto const alpha = value.params().jacobi_alpha();
					auto const beta = value.params().jacobi_beta();
					if (!std::isfinite(alpha) || !std::isfinite(beta) ||
			        alpha <= Real{-1} || beta <= Real{-1}) {
						return std::unexpected(SupNormFailure::InvalidBasisParameters);
					}
				}
				auto const dense_size = value.coeffs_dense().size();
				if (dense_size < 0 ||
		        dense_size > static_cast<decltype(dense_size)>(
														 std::numeric_limits<int>::max())) {
					return std::unexpected(SupNormFailure::InvalidSupport);
				}
				auto const count = static_cast<std::size_t>(dense_size);
				if (count > std::numeric_limits<std::size_t>::max() /
		                    sizeof(std::complex<Real>)) {
					return std::unexpected(SupNormFailure::ResourceOverflow);
				}
				auto const first = static_cast<std::int64_t>(value.offset());
				auto const size = static_cast<std::int64_t>(dense_size);
				if (size > 0 && (first + size - 1 < std::numeric_limits<int>::min() ||
		                     first + size - 1 > std::numeric_limits<int>::max())) {
					return std::unexpected(SupNormFailure::InvalidSupport);
				}
				auto nonzero_count = std::size_t{};
				auto first_nonzero = int{};
				auto last_nonzero = int{};
				auto sole_coefficient = std::optional<std::complex<Real>>{};
				for (auto index = std::size_t{}; index < count; ++index) {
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
							sole_coefficient = coefficient;
						} else {
							sole_coefficient.reset();
						}
						last_nonzero = exponent;
						++nonzero_count;
					}
				}
				auto const allocated = count == 0
		                               ? std::optional<ExponentRange>{}
		                               : std::optional<ExponentRange>{ExponentRange{
																				 static_cast<int>(first),
																				 static_cast<int>(first + size - 1)}};
				auto const support =
						nonzero_count == 0
								? std::optional<CoefficientSupport>{}
								: std::optional<CoefficientSupport>{CoefficientSupport{
											first_nonzero, last_nonzero, nonzero_count}};
				return DiscNormSourceMetadata<Real>{PolynomialType::basis_v,
		                                        value.params(),
		                                        allocated,
		                                        support,
		                                        sole_coefficient,
		                                        count * sizeof(std::complex<Real>),
		                                        count};
			},
			polynomial);
}

[[nodiscard]] constexpr auto same_range(ExponentRange const& left,
                                        ExponentRange const& right) -> bool {
	return left.first_exponent() == right.first_exponent() &&
	       left.last_exponent() == right.last_exponent();
}

template <typename T, typename Equal>
[[nodiscard]] auto same_optional(std::optional<T> const& left,
                                 std::optional<T> const& right,
                                 Equal equal) -> bool {
	return left.has_value() == right.has_value() &&
	       (!left || equal(*left, *right));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct PreparedTail {
	std::optional<CoefficientSupport> retained_support;
	std::size_t discarded_count;
	Real discarded_l1_upper;
	Real weighted_upper;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct NativeDiscUpperBound {
	Real upper_bound;
	std::size_t coefficient_scans;
	std::size_t recurrence_steps;
};

[[nodiscard]] inline auto power_multiplication_work(std::uint64_t exponent)
		-> std::expected<std::size_t, SupNormFailure> {
	if (exponent == 0) {
		return std::size_t{};
	}
	auto const ones = static_cast<std::size_t>(std::popcount(exponent));
	auto const width = static_cast<std::size_t>(std::bit_width(exponent));
	auto const squares = width - 1;
	if (ones > std::numeric_limits<std::size_t>::max() - squares) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	return ones + squares;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto interval_power_nonnegative(
		quest_qsvt::intervals::interval<Real> base,
		std::uint64_t exponent,
		DiscNormWorkLedger* ledger = nullptr)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto multiplication_work = power_multiplication_work(exponent);
	if (!multiplication_work) {
		return std::unexpected(multiplication_work.error());
	}
	auto result = Interval::point(Real{1});
	while (exponent != 0) {
		if ((exponent & 1U) != 0U) {
			result = result * base;
		}
		exponent >>= 1U;
		if (exponent != 0) {
			base = base * base;
		}
		if (result.is_empty() || base.is_empty() ||
		    !std::isfinite(result.upper_unchecked()) ||
		    !std::isfinite(base.upper_unchecked())) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
	}
	auto charged = charge_interval_operations(ledger, *multiplication_work);
	if (!charged) {
		return std::unexpected(charged.error());
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto prepare_tail(
		DiscNormPolynomialVariant<Real> const& polynomial,
		DiscNormSourceMetadata<Real> const& source,
		std::complex<Real> center,
		Real radius,
		SupNormConfig<Real> const& config,
		DiscNormWorkLedger* ledger)
		-> std::expected<PreparedTail<Real>, SupNormFailure> {
	auto const allocated_count =
			source.allocated_range
					? static_cast<std::size_t>(
								static_cast<std::int64_t>(
										source.allocated_range->last_exponent()) -
								static_cast<std::int64_t>(
										source.allocated_range->first_exponent()) +
								1)
					: std::size_t{};
	if (config.tail_policy() == CoefficientTailPolicy::ExactZero) {
		auto const retained_count = source.nonzero_support
		                                ? source.nonzero_support->nonzero_count()
		                                : std::size_t{};
		return PreparedTail<Real>{source.nonzero_support,
		                          allocated_count - retained_count, Real{}, Real{}};
	}
	auto const native_constant = source.nonzero_support &&
	                             source.nonzero_support->nonzero_count() == 1 &&
	                             source.nonzero_support->first_exponent() == 0 &&
	                             source.nonzero_support->last_exponent() == 0;
	if (source.basis != Basis::Monomial && source.basis != Basis::Laurent &&
	    source.nonzero_support && !native_constant) {
		return std::unexpected(SupNormFailure::UnsupportedCertifiedBasis);
	}
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto rho = std::optional<Interval>{};
	auto delta = std::optional<Interval>{};
	auto discarded_count = std::size_t{};
	auto retained_count = std::size_t{};
	auto first_retained = int{};
	auto last_retained = int{};
	auto discarded_l1 = Interval::point(Real{});
	auto weighted_tail = Interval::point(Real{});
	auto scanned = std::visit(
			[&](auto const& value) -> std::expected<void, SupNormFailure> {
				auto const count =
						static_cast<std::size_t>(value.coeffs_dense().size());
				for (auto index = std::size_t{}; index < count; ++index) {
					auto const exponent =
							static_cast<int>(static_cast<std::int64_t>(value.offset()) +
			                         static_cast<std::int64_t>(index));
					auto magnitude = finite_complex_magnitude_enclosure(
							value.coeffs_dense()[static_cast<Eigen::Index>(index)], ledger);
					if (!magnitude) {
						return std::unexpected(magnitude.error());
					}
					if (magnitude->upper_unchecked() <= config.coefficient_threshold()) {
						++discarded_count;
						discarded_l1 = discarded_l1 + *magnitude;
						auto l1_charged = charge_interval_operations(ledger);
						if (!l1_charged) {
							return std::unexpected(l1_charged.error());
						}
						if (magnitude->upper_unchecked() == Real{}) {
							continue;
						}
						auto weight = [&]() -> std::expected<Interval, SupNormFailure> {
							if (exponent == 0) {
								return Interval::point(Real{1});
							}
							if (exponent > 0) {
								if (!rho) {
									auto center_magnitude =
											finite_complex_magnitude_enclosure(center, ledger);
									if (!center_magnitude) {
										return std::unexpected(center_magnitude.error());
									}
									rho = *center_magnitude + Interval::point(radius);
									if (rho->is_empty() ||
							        !std::isfinite(rho->upper_unchecked())) {
										return std::unexpected(
												SupNormFailure::OutwardArithmeticFailure);
									}
									auto rho_charged = charge_interval_operations(ledger);
									if (!rho_charged) {
										return std::unexpected(rho_charged.error());
									}
								}
								return interval_power_nonnegative(
										*rho, static_cast<std::uint64_t>(exponent), ledger);
							}
							if (!delta) {
								auto distance = positive_distance_from_origin_to_disc_enclosure(
										center, radius, ledger);
								if (!distance) {
									return std::unexpected(distance.error());
								}
								delta = *distance;
							}
							auto positive_power = interval_power_nonnegative(
									*delta,
									static_cast<std::uint64_t>(
											-static_cast<std::int64_t>(exponent)),
									ledger);
							if (!positive_power) {
								return std::unexpected(positive_power.error());
							}
							auto reciprocal = Interval::point(Real{1}) / *positive_power;
							auto reciprocal_charged = charge_interval_operations(ledger);
							if (!reciprocal_charged) {
								return std::unexpected(reciprocal_charged.error());
							}
							return reciprocal;
						}();
						if (!weight) {
							return std::unexpected(weight.error());
						}
						weighted_tail = weighted_tail + (*magnitude * *weight);
						auto weighted_charged = charge_interval_operations(ledger, 2);
						if (!weighted_charged) {
							return std::unexpected(weighted_charged.error());
						}
					} else {
						if (retained_count == 0) {
							first_retained = exponent;
						}
						last_retained = exponent;
						++retained_count;
					}
				}
				return {};
			},
			polynomial);
	if (!scanned) {
		return std::unexpected(scanned.error());
	}
	if (discarded_l1.is_empty() || weighted_tail.is_empty() ||
	    !std::isfinite(discarded_l1.upper_unchecked()) ||
	    !std::isfinite(weighted_tail.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto retained = retained_count == 0
	                    ? std::optional<CoefficientSupport>{}
	                    : std::optional<CoefficientSupport>{CoefficientSupport{
														first_retained, last_retained, retained_count}};
	return PreparedTail<Real>{retained, discarded_count,
	                          discarded_l1.upper_unchecked(),
	                          weighted_tail.upper_unchecked()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto nonnegative_absolute_enclosure(
		quest_qsvt::intervals::interval<Real> const& value)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (value.is_empty() || !std::isfinite(value.lower_unchecked()) ||
	    !std::isfinite(value.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto const upper = std::max(std::fabs(value.lower_unchecked()),
	                            std::fabs(value.upper_unchecked()));
	if (!std::isfinite(upper)) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return Interval{Real{}, upper};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto disc_radius_upper_enclosure(std::complex<Real> center,
                                               Real radius,
                                               DiscNormWorkLedger* ledger)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto magnitude = finite_complex_magnitude_enclosure(center, ledger);
	if (!magnitude) {
		return std::unexpected(magnitude.error());
	}
	auto result = *magnitude + Interval::point(radius);
	auto charged = charge_interval_operations(ledger);
	if (!charged) {
		return std::unexpected(charged.error());
	}
	if (result.is_empty() || !std::isfinite(result.upper_unchecked()) ||
	    result.lower_unchecked() < Real{}) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto native_disc_upper_bound(
		DiscNormPolynomialVariant<Real> const& polynomial,
		PreparedTail<Real> const& tail,
		std::complex<Real> center,
		Real radius,
		SupNormConfig<Real> const& config,
		DiscNormWorkLedger* ledger)
		-> std::expected<NativeDiscUpperBound<Real>, SupNormFailure> {
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto sum = Interval::point(Real{});
	auto coefficient_scans = std::size_t{};
	auto recurrence_steps = std::size_t{};

	auto accumulate =
			[&](std::complex<Real> coefficient,
	        Interval const& basis_bound) -> std::expected<void, SupNormFailure> {
		if (coefficient_scans == std::numeric_limits<std::size_t>::max()) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		++coefficient_scans;
		auto magnitude = finite_complex_magnitude_enclosure(coefficient, ledger);
		if (!magnitude) {
			return std::unexpected(magnitude.error());
		}
		auto const retained =
				config.tail_policy() == CoefficientTailPolicy::ExactZero
						? magnitude->upper_unchecked() != Real{}
						: magnitude->upper_unchecked() > config.coefficient_threshold();
		if (!retained) {
			return {};
		}
		auto contribution = *magnitude * basis_bound;
		sum = sum + contribution;
		auto charged = charge_interval_operations(ledger, 2);
		if (!charged) {
			return std::unexpected(charged.error());
		}
		if (sum.is_empty() || !std::isfinite(sum.upper_unchecked())) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		return {};
	};

	auto evaluated = std::visit(
			[&](auto const& value) -> std::expected<void, SupNormFailure> {
				using PolynomialType = std::remove_cvref_t<decltype(value)>;
				constexpr auto basis = PolynomialType::basis_v;
				auto const count =
						static_cast<std::size_t>(value.coeffs_dense().size());
				if constexpr (basis == Basis::Monomial || basis == Basis::Laurent) {
					if (!tail.retained_support) {
						return {};
					}
					auto const first = tail.retained_support->first_exponent();
					auto const last = tail.retained_support->last_exponent();
					auto const offset = value.offset();
					if (first < offset || last < first ||
			        static_cast<std::int64_t>(last) - offset >=
			            static_cast<std::int64_t>(count)) {
						return std::unexpected(SupNormFailure::InvalidSupport);
					}
					auto rho = std::optional<Interval>{};
					auto delta = std::optional<Interval>{};
					auto radial_weight =
							[&](int exponent) -> std::expected<Interval, SupNormFailure> {
						if (exponent == 0) {
							return Interval::point(Real{1});
						}
						if (exponent > 0) {
							if (!rho) {
								auto value =
										disc_radius_upper_enclosure(center, radius, ledger);
								if (!value) {
									return std::unexpected(value.error());
								}
								rho = *value;
							}
							return interval_power_nonnegative(
									*rho, static_cast<std::uint64_t>(exponent), ledger);
						}
						if (!delta) {
							auto value = positive_distance_from_origin_to_disc_enclosure(
									center, radius, ledger);
							if (!value) {
								return std::unexpected(value.error());
							}
							delta = *value;
						}
						auto power = interval_power_nonnegative(
								*delta,
								static_cast<std::uint64_t>(
										-static_cast<std::int64_t>(exponent)),
								ledger);
						if (!power) {
							return std::unexpected(power.error());
						}
						auto reciprocal = Interval::point(Real{1}) / *power;
						auto charged = charge_interval_operations(ledger);
						if (!charged) {
							return std::unexpected(charged.error());
						}
						if (reciprocal.is_empty() ||
				        !std::isfinite(reciprocal.upper_unchecked())) {
							return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
						}
						return reciprocal;
					};
					auto weight = radial_weight(first);
					if (!weight) {
						return std::unexpected(weight.error());
					}
					for (auto exponent = first;; ++exponent) {
						auto const index = static_cast<std::size_t>(
								static_cast<std::int64_t>(exponent) - offset);
						auto accumulated = accumulate(
								value.coeffs_dense()[static_cast<Eigen::Index>(index)],
								*weight);
						if (!accumulated) {
							return std::unexpected(accumulated.error());
						}
						if (exponent == last) {
							break;
						}
						auto const next = exponent + 1;
						if (next == 0) {
							weight = Interval::point(Real{1});
						} else if (next > 0) {
							if (!rho) {
								auto next_rho =
										disc_radius_upper_enclosure(center, radius, ledger);
								if (!next_rho) {
									return std::unexpected(next_rho.error());
								}
								rho = *next_rho;
							}
							weight = *weight * *rho;
						} else {
							if (!delta) {
								auto next_delta =
										positive_distance_from_origin_to_disc_enclosure(
												center, radius, ledger);
								if (!next_delta) {
									return std::unexpected(next_delta.error());
								}
								delta = *next_delta;
							}
							weight = *weight * *delta;
						}
						if (!weight || weight->is_empty() ||
				        !std::isfinite(weight->upper_unchecked())) {
							return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
						}
						if (recurrence_steps == std::numeric_limits<std::size_t>::max()) {
							return std::unexpected(SupNormFailure::AccountingOverflow);
						}
						++recurrence_steps;
					}
					return {};
				} else {
					if (!tail.retained_support) {
						return {};
					}
					auto const first = tail.retained_support->first_exponent();
					auto const last = tail.retained_support->last_exponent();
					if (first < 0 || last < first ||
			        static_cast<std::uint64_t>(last) >= count) {
						return std::unexpected(SupNormFailure::InvalidSupport);
					}
					auto const active_count = static_cast<std::size_t>(last) + 1;
					auto rho = disc_radius_upper_enclosure(center, radius, ledger);
					if (!rho) {
						return std::unexpected(rho.error());
					}
					auto const one = Interval::point(Real{1});
					auto const two = Interval::point(Real{2});
					auto previous_previous = one;
					auto accumulated = accumulate(value.coeffs_dense()[0], one);
					if (!accumulated) {
						return std::unexpected(accumulated.error());
					}
					if (active_count == 1) {
						return {};
					}
					auto previous = [&]() -> std::expected<Interval, SupNormFailure> {
						if constexpr (basis == Basis::Chebyshev) {
							return *rho;
						} else if constexpr (basis == Basis::Hermite) {
							return (value.params().hermite_convention() ==
					                    HermiteConvention::Physicists
					                ? two
					                : one) *
					           *rho;
						} else if constexpr (basis == Basis::Laguerre) {
							auto absolute = nonnegative_absolute_enclosure(
									one + Interval::point(value.params().laguerre_alpha()));
							if (!absolute) {
								return std::unexpected(absolute.error());
							}
							return *absolute + *rho;
						} else {
							auto const alpha = Interval::point(value.params().jacobi_alpha());
							auto const beta = Interval::point(value.params().jacobi_beta());
							auto constant =
									nonnegative_absolute_enclosure((alpha - beta) / two);
							auto slope =
									nonnegative_absolute_enclosure((alpha + beta + two) / two);
							if (!constant || !slope) {
								return std::unexpected(!constant ? constant.error()
						                                     : slope.error());
							}
							return *constant + (*slope * *rho);
						}
					}();
					if (!previous || previous->is_empty() ||
			        !std::isfinite(previous->upper_unchecked())) {
						return std::unexpected(
								previous ? SupNormFailure::OutwardArithmeticFailure
												 : previous.error());
					}
					++recurrence_steps;
					accumulated = accumulate(value.coeffs_dense()[1], *previous);
					if (!accumulated) {
						return std::unexpected(accumulated.error());
					}
					for (auto index = std::size_t{2}; index < active_count; ++index) {
						auto n = nonnegative_index_interval<Real>(index);
						if (!n) {
							return std::unexpected(n.error());
						}
						auto const k = *n - one;
						auto current = [&]() -> std::expected<Interval, SupNormFailure> {
							if constexpr (basis == Basis::Chebyshev) {
								return (two * *rho * *previous) + previous_previous;
							} else if constexpr (basis == Basis::Hermite) {
								auto const physicists = value.params().hermite_convention() ==
						                            HermiteConvention::Physicists;
								return ((physicists ? two : one) * *rho * *previous) +
						           ((physicists ? two : one) * k * previous_previous);
							} else if constexpr (basis == Basis::Laguerre) {
								auto const alpha =
										Interval::point(value.params().laguerre_alpha());
								auto leading =
										nonnegative_absolute_enclosure((two * k) + one + alpha);
								auto trailing = nonnegative_absolute_enclosure(k + alpha);
								if (!leading || !trailing || n->lower_unchecked() <= Real{}) {
									return std::unexpected(
											!leading    ? leading.error()
											: !trailing ? trailing.error()
																	: SupNormFailure::OutwardArithmeticFailure);
								}
								return (((*leading + *rho) * *previous) +
						            (*trailing * previous_previous)) /
						           *n;
							} else {
								auto const alpha =
										Interval::point(value.params().jacobi_alpha());
								auto const beta = Interval::point(value.params().jacobi_beta());
								auto const two_n_ab = (two * *n) + alpha + beta;
								auto const denominator =
										two * *n * (*n + alpha + beta) * (two_n_ab - two);
								if (denominator.is_empty() ||
						        denominator.lower_unchecked() <= Real{}) {
									return std::unexpected(
											SupNormFailure::OutwardArithmeticFailure);
								}
								auto a = nonnegative_absolute_enclosure(
										((two_n_ab - one) * two_n_ab * (two_n_ab - two)) /
										denominator);
								auto c = nonnegative_absolute_enclosure(
										((two_n_ab - one) * ((alpha * alpha) - (beta * beta))) /
										denominator);
								auto d = nonnegative_absolute_enclosure(
										(two * (*n + alpha - one) * (*n + beta - one) * two_n_ab) /
										denominator);
								if (!a || !c || !d) {
									return std::unexpected(!a   ? a.error()
							                           : !c ? c.error()
							                                : d.error());
								}
								return (((*a * *rho) + *c) * *previous) +
						           (*d * previous_previous);
							}
						}();
						if (!current || current->is_empty() ||
				        !std::isfinite(current->upper_unchecked())) {
							return std::unexpected(
									current ? SupNormFailure::OutwardArithmeticFailure
													: current.error());
						}
						if (recurrence_steps == std::numeric_limits<std::size_t>::max()) {
							return std::unexpected(SupNormFailure::AccountingOverflow);
						}
						++recurrence_steps;
						accumulated = accumulate(
								value.coeffs_dense()[static_cast<Eigen::Index>(index)],
								*current);
						if (!accumulated) {
							return std::unexpected(accumulated.error());
						}
						previous_previous = *previous;
						previous = *current;
					}
					return {};
				}
			},
			polynomial);
	if (!evaluated) {
		return std::unexpected(evaluated.error());
	}
	sum = sum + Interval::point(tail.weighted_upper);
	auto tail_charged = charge_interval_operations(ledger);
	if (!tail_charged) {
		return std::unexpected(tail_charged.error());
	}
	if (sum.is_empty() || !std::isfinite(sum.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return NativeDiscUpperBound<Real>{sum.upper_unchecked(), coefficient_scans,
	                                  recurrence_steps};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto analytic_monomial_norm(std::complex<Real> coefficient,
                                          int exponent,
                                          std::complex<Real> center,
                                          Real radius,
                                          DiscNormWorkLedger* ledger)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	auto coefficient_magnitude =
			finite_complex_magnitude_enclosure(coefficient, ledger);
	if (!coefficient_magnitude) {
		return std::unexpected(coefficient_magnitude.error());
	}
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (exponent > 0) {
		auto center_magnitude = finite_complex_magnitude_enclosure(center, ledger);
		if (!center_magnitude) {
			return std::unexpected(center_magnitude.error());
		}
		auto radius_enclosure = *center_magnitude + Interval::point(radius);
		auto radius_charged = charge_interval_operations(ledger);
		if (!radius_charged) {
			return std::unexpected(radius_charged.error());
		}
		auto power = interval_power_nonnegative(
				radius_enclosure, static_cast<std::uint64_t>(exponent), ledger);
		if (!power) {
			return std::unexpected(power.error());
		}
		auto result = *coefficient_magnitude * *power;
		if (result.is_empty() || !std::isfinite(result.upper_unchecked())) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		auto result_charged = charge_interval_operations(ledger);
		if (!result_charged) {
			return std::unexpected(result_charged.error());
		}
		return result;
	}
	auto radius_enclosure =
			positive_distance_from_origin_to_disc_enclosure(center, radius, ledger);
	if (!radius_enclosure) {
		return std::unexpected(radius_enclosure.error());
	}
	auto power = interval_power_nonnegative(
			*radius_enclosure,
			static_cast<std::uint64_t>(-static_cast<std::int64_t>(exponent)), ledger);
	if (!power) {
		return std::unexpected(power.error());
	}
	auto result = *coefficient_magnitude / *power;
	if (result.is_empty() || !std::isfinite(result.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto result_charged = charge_interval_operations(ledger);
	if (!result_charged) {
		return std::unexpected(result_charged.error());
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto rectangle_display_point(
		ComplexRectangle<Real> const& rectangle) -> std::complex<Real> {
	return {std::midpoint(rectangle.real().lower_unchecked(),
	                      rectangle.real().upper_unchecked()),
	        std::midpoint(rectangle.imaginary().lower_unchecked(),
	                      rectangle.imaginary().upper_unchecked())};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto analytic_disc_norm_state(
		DiscNormPolynomialVariant<Real> const& polynomial,
		std::complex<Real> center,
		Real radius,
		std::optional<ExponentRange> const& cached_allocated_range,
		std::optional<CoefficientSupport> const& cached_nonzero_support,
		std::size_t cached_coefficient_payload_bytes,
		SupNormConfig<Real> const& config)
		-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
                     SupNormFailure> {
	if (!std::isfinite(center.real()) || !std::isfinite(center.imag())) {
		return std::unexpected(SupNormFailure::NonFiniteCenter);
	}
	if (!std::isfinite(radius) || radius < Real{}) {
		return std::unexpected(SupNormFailure::InvalidRadius);
	}
	auto environment = validate_disc_norm_floating_environment<Real>();
	if (!environment) {
		return std::unexpected(environment.error());
	}
	auto source = rescan_disc_norm_source(polynomial);
	if (!source) {
		return std::unexpected(source.error());
	}
	if (!same_optional(source->allocated_range, cached_allocated_range,
	                   same_range) ||
	    !same_optional(source->nonzero_support, cached_nonzero_support,
	                   report_validation::same_support) ||
	    source->coefficient_payload_bytes != cached_coefficient_payload_bytes) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	auto ledger = DiscNormWorkLedger{};
	auto const negative_laurent_support =
			source->basis == Basis::Laurent && source->nonzero_support &&
			source->nonzero_support->first_exponent() < 0;
	if (negative_laurent_support) {
		auto contains_zero =
				closed_disc_contains_zero_exact(center, radius, &ledger);
		if (!contains_zero) {
			return std::unexpected(contains_zero.error());
		}
		if (*contains_zero) {
			auto const scans = source->coefficient_count;
			auto const pole_categories = std::array{scans, ledger.interval_operations,
			                                        ledger.exact_geometry_proofs};
			auto total = report_validation::checked_sum(pole_categories);
			if (!total) {
				return std::unexpected(total.error());
			}
			return make_validated_enclosure_state(SupNormEnclosureCandidate<Real>{
					.lower_bound = std::numeric_limits<Real>::infinity(),
					.upper_bound = std::numeric_limits<Real>::infinity(),
					.center = center,
					.radius = radius,
					.rigor = SupNormRigor::Exact,
					.termination = SupNormTermination::LaurentPole,
					.analytic_method = std::nullopt,
					.support =
							SupNormSupportEvidence<Real>{
									source->basis, source->basis, source->parameters,
									source->allocated_range, source->nonzero_support,
									std::nullopt, source->nonzero_support},
					.tail = SupNormTailEvidence<Real>{config.tail_policy(),
			                                      config.coefficient_threshold(),
			                                      false, 0, Real{}, Real{}},
					.witness = std::nullopt,
					.work =
							SupNormWork{
									{.total_work_units = *total,
			             .coefficient_scans = scans,
			             .interval_operations = ledger.interval_operations,
			             .exact_geometry_proofs = ledger.exact_geometry_proofs}},
					.memory =
							SupNormMemoryEvidence{{.source_coefficient_payload_bytes =
			                                   source->coefficient_payload_bytes}},
					.resource_evidence = std::nullopt,
					.gap_certificate = std::nullopt,
					.config = config});
		}
	}
	auto tail =
			prepare_tail(polynomial, *source, center, radius, config, &ledger);
	if (!tail) {
		return std::unexpected(tail.error());
	}
	auto method = [&]() -> std::optional<SupNormAnalyticMethod> {
		if (!source->nonzero_support) {
			return SupNormAnalyticMethod::Zero;
		}
		if (source->nonzero_support->nonzero_count() == 1 &&
		    source->nonzero_support->first_exponent() == 0 &&
		    source->nonzero_support->last_exponent() == 0) {
			return SupNormAnalyticMethod::Constant;
		}
		if (radius == Real{}) {
			return SupNormAnalyticMethod::PointDisc;
		}
		if (source->nonzero_support->nonzero_count() == 1 &&
		    (source->basis == Basis::Monomial || source->basis == Basis::Laurent)) {
			return SupNormAnalyticMethod::SingleMonomial;
		}
		return std::nullopt;
	}();
	if (!method) {
		auto upper = native_disc_upper_bound(polynomial, *tail, center, radius,
		                                     config, &ledger);
		if (!upper) {
			return std::unexpected(upper.error());
		}
		auto theta_zero =
				theta_zero_boundary_point_enclosure(center, radius, &ledger);
		if (!theta_zero) {
			return std::unexpected(theta_zero.error());
		}
		auto point_value = std::visit(
				[&](auto const& source_polynomial) {
					return evaluate_native_at_rectangle(source_polynomial, *theta_zero,
			                                        source->nonzero_support);
				},
				polynomial);
		if (!point_value) {
			return std::unexpected(point_value.error());
		}
		auto point_magnitude = rectangular::magnitude(*point_value);
		if (!point_magnitude) {
			return std::unexpected(point_magnitude.error());
		}
		auto point_charged = charge_interval_operations(&ledger);
		if (!point_charged) {
			return std::unexpected(point_charged.error());
		}
		auto const lower_bound = point_magnitude->lower_unchecked();
		auto const upper_bound = upper->upper_bound;
		if (!std::isfinite(lower_bound) || !std::isfinite(upper_bound) ||
		    lower_bound < Real{} || lower_bound > upper_bound) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		if ((source->basis == Basis::Monomial || source->basis == Basis::Laurent) &&
		    source->nonzero_support) {
			auto const first = source->nonzero_support->first_exponent();
			if (first != 0) {
				auto const magnitude = static_cast<std::uint64_t>(
						first > 0 ? static_cast<std::int64_t>(first)
											: -static_cast<std::int64_t>(first));
				auto power_work = power_multiplication_work(magnitude);
				if (!power_work) {
					return std::unexpected(power_work.error());
				}
				auto charged = charge_interval_operations(&ledger, *power_work);
				if (!charged) {
					return std::unexpected(charged.error());
				}
				if (first < 0) {
					charged = charge_interval_operations(&ledger);
					if (!charged) {
						return std::unexpected(charged.error());
					}
				}
			}
		}

		auto witness = SupNormWitness<Real>::dyadic_boundary(
				DyadicAngleProvenance{0, 0, 0}, *theta_zero,
				rectangle_display_point(*theta_zero), lower_bound);
		auto gap =
				SupNormGapCertificate<Real>::create(lower_bound, upper_bound, config);
		if (!gap) {
			return std::unexpected(gap.error());
		}
		auto gap_charged = charge_interval_operations(&ledger, 3);
		if (!gap_charged) {
			return std::unexpected(gap_charged.error());
		}

		auto coefficient_scans = report_validation::checked_sum(
				std::array{source->coefficient_count,
		               config.tail_policy() == CoefficientTailPolicy::Threshold
		                   ? source->coefficient_count
		                   : std::size_t{},
		               upper->coefficient_scans});
		if (!coefficient_scans) {
			return std::unexpected(coefficient_scans.error());
		}
		auto point_recurrence_steps = native_point_recurrence_steps(*source);
		if (!point_recurrence_steps) {
			return std::unexpected(point_recurrence_steps.error());
		}
		auto recurrence_steps = report_validation::checked_sum(
				std::array{*point_recurrence_steps, upper->recurrence_steps});
		if (!recurrence_steps) {
			return std::unexpected(recurrence_steps.error());
		}
		auto total_work = report_validation::checked_sum(
				std::array{*coefficient_scans, *recurrence_steps, std::size_t{1},
		               ledger.interval_operations, ledger.exact_geometry_proofs});
		if (!total_work) {
			return std::unexpected(total_work.error());
		}

		auto retained_count =
				report_validation::retained_coefficient_count(tail->retained_support);
		if (!retained_count) {
			return std::unexpected(retained_count.error());
		}
		if (*retained_count > std::numeric_limits<std::size_t>::max() /
		                          sizeof(ComplexRectangle<Real>)) {
			return std::unexpected(SupNormFailure::ResourceOverflow);
		}
		auto const required_workspace =
				*retained_count * sizeof(ComplexRectangle<Real>);
		auto initial_grid = report_validation::initial_grid_requirement(
				tail->retained_support, config.minimum_grid_size());
		if (!initial_grid) {
			return std::unexpected(initial_grid.error());
		}
		auto termination = SupNormTermination::PrecisionStall;
		auto resource = std::optional<SupNormResourceEvidence>{};
		if (gap->certified()) {
			termination = SupNormTermination::CertifiedTolerance;
		} else {
			auto selected = DiscNormResourceSelector::select(
					DiscNormResourceSelector::Requirements{
							.workspace_peak_bytes =
									SupNormResourceRequirement::at_least(required_workspace),
							.live_arcs = SupNormResourceRequirement::exact(*initial_grid),
							.grid_size = SupNormResourceRequirement::exact(*initial_grid),
							.refinement_count = std::nullopt,
							.adaptive_work =
									SupNormResourceRequirement::at_least(*initial_grid)},
					DiscNormResourceSelector::Current{0, 0, 0, 0, 0}, config);
			if (!selected) {
				return std::unexpected(selected.error());
			}
			if (!std::holds_alternative<SupNormResourceEvidence>(*selected)) {
				return std::unexpected(SupNormFailure::UnsupportedCertifiedBasis);
			}
			resource = std::get<SupNormResourceEvidence>(std::move(*selected));
			switch (resource->kind()) {
				case SupNormResourceKind::WorkspacePeakBytes:
				case SupNormResourceKind::LiveArcs:
					termination = SupNormTermination::MemoryLimit;
					break;
				case SupNormResourceKind::GridSize:
					termination = SupNormTermination::GridLimit;
					break;
				case SupNormResourceKind::RefinementCount:
					termination = SupNormTermination::RefinementLimit;
					break;
				case SupNormResourceKind::AdaptiveWork:
					termination = SupNormTermination::WorkLimit;
					break;
			}
		}

		return make_validated_enclosure_state(SupNormEnclosureCandidate<Real>{
				.lower_bound = lower_bound,
				.upper_bound = upper_bound,
				.center = center,
				.radius = radius,
				.rigor = SupNormRigor::OutwardRounded,
				.termination = termination,
				.analytic_method = std::nullopt,
				.support =
						SupNormSupportEvidence<Real>{
								source->basis, source->basis, source->parameters,
								source->allocated_range, source->nonzero_support, std::nullopt,
								tail->retained_support},
				.tail = SupNormTailEvidence<Real>{config.tail_policy(),
		                                      config.coefficient_threshold(), true,
		                                      tail->discarded_count,
		                                      tail->discarded_l1_upper,
		                                      tail->weighted_upper},
				.witness = std::move(witness),
				.work = SupNormWork{{.total_work_units = *total_work,
		                         .coefficient_scans = *coefficient_scans,
		                         .native_recurrence_steps = *recurrence_steps,
		                         .point_evaluations = 1,
		                         .interval_operations = ledger.interval_operations,
		                         .exact_geometry_proofs =
		                             ledger.exact_geometry_proofs}},
				.memory =
						SupNormMemoryEvidence{{.source_coefficient_payload_bytes =
		                                   source->coefficient_payload_bytes}},
				.resource_evidence = std::move(resource),
				.gap_certificate = *gap,
				.config = config});
	}
	auto bounds = [&]()
			-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
		switch (*method) {
			case SupNormAnalyticMethod::Zero:
				return quest_qsvt::intervals::interval<Real>::point(Real{});
			case SupNormAnalyticMethod::Constant: {
				auto const& coefficient = source->sole_nonzero_coefficient;
				if (!coefficient) {
					return std::unexpected(SupNormFailure::InvalidSupport);
				}
				return finite_complex_magnitude_enclosure(*coefficient, &ledger);
			}
			case SupNormAnalyticMethod::PointDisc: {
				auto value = std::visit(
						[&](auto const& source_polynomial) {
							return evaluate_native_at_point(source_polynomial, center,
					                                    source->nonzero_support);
						},
						polynomial);
				if (!value) {
					return std::unexpected(value.error());
				}
				return rectangular::magnitude(*value);
			}
			case SupNormAnalyticMethod::SingleMonomial: {
				auto const& coefficient = source->sole_nonzero_coefficient;
				if (!coefficient) {
					return std::unexpected(SupNormFailure::InvalidSupport);
				}
				return analytic_monomial_norm(*coefficient,
				                              source->nonzero_support->first_exponent(),
				                              center, radius, &ledger);
			}
		}
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}();
	if (!bounds || bounds->is_empty() ||
	    !std::isfinite(bounds->lower_unchecked()) ||
	    !std::isfinite(bounds->upper_unchecked())) {
		return std::unexpected(bounds ? SupNormFailure::OutwardArithmeticFailure
		                              : bounds.error());
	}
	if (*method == SupNormAnalyticMethod::PointDisc &&
	    (source->basis == Basis::Monomial || source->basis == Basis::Laurent) &&
	    source->nonzero_support) {
		auto const first = source->nonzero_support->first_exponent();
		if (first != 0) {
			auto const magnitude = static_cast<std::uint64_t>(
					first > 0 ? static_cast<std::int64_t>(first)
										: -static_cast<std::int64_t>(first));
			auto offset_work = power_multiplication_work(magnitude);
			if (!offset_work) {
				return std::unexpected(offset_work.error());
			}
			auto offset_charged = charge_interval_operations(&ledger, *offset_work);
			if (!offset_charged) {
				return std::unexpected(offset_charged.error());
			}
			if (first < 0) {
				offset_charged = charge_interval_operations(&ledger);
				if (!offset_charged) {
					return std::unexpected(offset_charged.error());
				}
			}
		}
	}
	auto witness = [&]() -> std::expected<SupNormWitness<Real>, SupNormFailure> {
		auto const lower = bounds->lower_unchecked();
		if (*method == SupNormAnalyticMethod::Zero ||
		    *method == SupNormAnalyticMethod::Constant ||
		    *method == SupNormAnalyticMethod::PointDisc) {
			return SupNormWitness<Real>::center_point(rectangular::point(center),
			                                          center, lower);
		}
		auto const exponent = source->nonzero_support->first_exponent();
		if (exponent > 0 && center == std::complex<Real>{}) {
			auto point = theta_zero_boundary_point_enclosure(center, radius, &ledger);
			if (!point) {
				return std::unexpected(point.error());
			}
			return SupNormWitness<Real>::dyadic_boundary(
					DyadicAngleProvenance{0, 0, 0}, *point,
					rectangle_display_point(*point), lower);
		}
		auto const direction =
				exponent > 0 ? RadialDirection::Outward : RadialDirection::Inward;
		auto point =
				radial_boundary_point_enclosure(center, radius, direction, &ledger);
		if (!point) {
			return std::unexpected(point.error());
		}
		return exponent > 0 ? SupNormWitness<Real>::analytic_radial_outward(
															*point, rectangle_display_point(*point), lower)
		                    : SupNormWitness<Real>::analytic_radial_inward(
															*point, rectangle_display_point(*point), lower);
	}();
	if (!witness) {
		return std::unexpected(witness.error());
	}
	auto gap = SupNormGapCertificate<Real>::create(
			bounds->lower_unchecked(), bounds->upper_unchecked(), config);
	if (!gap) {
		return std::unexpected(gap.error());
	}
	auto gap_charged = charge_interval_operations(&ledger, 3);
	if (!gap_charged) {
		return std::unexpected(gap_charged.error());
	}
	auto coefficient_scans = source->coefficient_count;
	if (config.tail_policy() == CoefficientTailPolicy::Threshold) {
		if (coefficient_scans >
		    std::numeric_limits<std::size_t>::max() - source->coefficient_count) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		coefficient_scans += source->coefficient_count;
	}
	auto recurrence_steps = std::size_t{};
	if (*method == SupNormAnalyticMethod::PointDisc) {
		auto active_steps = native_point_recurrence_steps(*source);
		if (!active_steps) {
			return std::unexpected(active_steps.error());
		}
		recurrence_steps = *active_steps;
	}
	auto const point_evaluations = *method == SupNormAnalyticMethod::PointDisc
	                                   ? std::size_t{1}
	                                   : std::size_t{};
	auto const categories =
			std::array{coefficient_scans, recurrence_steps, point_evaluations,
	               ledger.interval_operations, ledger.exact_geometry_proofs};
	auto total_work = report_validation::checked_sum(categories);
	if (!total_work) {
		return std::unexpected(total_work.error());
	}
	return make_validated_enclosure_state(SupNormEnclosureCandidate<Real>{
			.lower_bound = bounds->lower_unchecked(),
			.upper_bound = bounds->upper_unchecked(),
			.center = center,
			.radius = radius,
			.rigor = bounds->lower_unchecked() == bounds->upper_unchecked()
	                 ? SupNormRigor::Exact
	                 : SupNormRigor::OutwardRounded,
			.termination = SupNormTermination::AnalyticCompletion,
			.analytic_method = method,
			.support =
					SupNormSupportEvidence<Real>{
							source->basis, source->basis, source->parameters,
							source->allocated_range, source->nonzero_support, std::nullopt,
							tail->retained_support},
			.tail = SupNormTailEvidence<Real>{config.tail_policy(),
	                                      config.coefficient_threshold(), true,
	                                      tail->discarded_count,
	                                      tail->discarded_l1_upper,
	                                      tail->weighted_upper},
			.witness = *witness,
			.work =
					SupNormWork{{.total_work_units = *total_work,
	                     .coefficient_scans = coefficient_scans,
	                     .native_recurrence_steps = recurrence_steps,
	                     .point_evaluations = point_evaluations,
	                     .interval_operations = ledger.interval_operations,
	                     .exact_geometry_proofs = ledger.exact_geometry_proofs}},
			.memory = SupNormMemoryEvidence{{.source_coefficient_payload_bytes =
	                                         source->coefficient_payload_bytes}},
			.resource_evidence = std::nullopt,
			.gap_certificate = *gap,
			.config = config});
}

}  // namespace qsp_tools::polynomial::detail
