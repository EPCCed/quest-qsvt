#pragma once

#if (defined(QSP_DISC_NORM_REPORT_GATE_TESTS) +              \
     defined(QSP_DISC_NORM_ADAPTIVE_PROVENANCE_TESTS) +      \
     defined(QSP_DISC_NORM_GENERAL_COVER_EVIDENCE_TESTS) +   \
     defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS) + \
     defined(QSP_DISC_NORM_TRANSITION_FINALIZATION_INPUT_TESTS)) != 1
#error "Select exactly one disc-norm state-test group"
#endif

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "disc_norm_adaptive.hpp"
#include "disc_norm_impl.hpp"
#include "disc_norm_spectral.hpp"

namespace qsp_tools::polynomial::detail::general_disc {

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS)
template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralEvidenceTestAccess {
 public:
	[[nodiscard]] static constexpr auto initial_build(
			GeneralWorkDelta work,
			GeneralCoverProjection projection) -> GeneralActionPlan {
		return GeneralActionPlan::initial_build(work, projection);
	}
};
#endif

}  // namespace qsp_tools::polynomial::detail::general_disc

namespace qsp_tools::polynomial::detail::general_disc_engine {

#if defined(QSP_DISC_NORM_GENERAL_COVER_EVIDENCE_TESTS) ||   \
		defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS) || \
		defined(QSP_DISC_NORM_TRANSITION_FINALIZATION_INPUT_TESTS)
template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralCoverTestAccess final {
 public:
	[[nodiscard]] static auto arc(adaptive::DyadicCell cell,
	                              ComplexRectangle<Real> physical_point,
	                              Real sample_lower,
	                              Real range_upper,
	                              bool unresolved = false) -> Arc<Real> {
		return Arc<Real>{std::move(cell), std::move(physical_point), sample_lower,
		                 range_upper, unresolved};
	}

	static auto replace_cell(Arc<Real>& arc, adaptive::DyadicCell cell) -> void {
		arc.cell_ = std::move(cell);
	}

	static auto replace_physical_point(Arc<Real>& arc,
	                                   ComplexRectangle<Real> point) -> void {
		arc.physical_point_ = std::move(point);
	}

	static auto replace_sample_lower(Arc<Real>& arc, Real value) -> void {
		arc.sample_lower_ = value;
	}

	static auto replace_range_upper(Arc<Real>& arc, Real value) -> void {
		arc.range_upper_ = value;
	}

	static auto replace_unresolved(Arc<Real>& arc, bool value) -> void {
		arc.unresolved_ = value;
	}

	static auto replace_indexed_cell(IndexedCover<Real>& indexed,
	                                 std::size_t id,
	                                 adaptive::DyadicCell cell) -> void {
		replace_cell(indexed.arcs_[id], std::move(cell));
	}

	static auto replace_indexed_range_upper(IndexedCover<Real>& indexed,
	                                        std::size_t id,
	                                        Real value) -> void {
		replace_range_upper(indexed.arcs_[id], value);
	}

	static auto replace_indexed_unresolved(IndexedCover<Real>& indexed,
	                                       std::size_t id,
	                                       bool value) -> void {
		replace_unresolved(indexed.arcs_[id], value);
	}

	template <typename CommittedCover>
	static auto replace_cover_top_cell(CommittedCover& cover,
	                                   adaptive::DyadicCell cell) -> void {
		auto const top_id = cover.heap_order().front();
		replace_cell(cover.indexed_.arcs_[top_id], std::move(cell));
	}

	template <typename CommittedCover>
	static auto replace_cover_historical_witness(CommittedCover& cover,
	                                             SupNormWitness<Real> witness)
			-> void {
		cover.historical_witness_ = std::move(witness);
	}

	template <typename CommittedCover>
	[[nodiscard]] static auto valid_indexed_cover(
			CommittedCover const& cover) noexcept -> bool {
		return cover.indexed_.valid_heap();
	}

	template <typename CommittedCover>
	[[nodiscard]] static auto working(CommittedCover const& cover) noexcept
			-> general_disc::TrimmedWorkingPolynomial<Real> const& {
		return cover.working_;
	}

	[[nodiscard]] static auto prepared_problem(
			std::shared_ptr<CertifiedDiscNormInputState<Real> const> source,
			general_disc::TrimmedWorkingPolynomial<Real> working,
			general_disc::GeneralEvidenceCertificate<Real> certificate,
			NativeBaseline<Real> baseline,
			GeometryContext<Real> geometry) -> PreparedGeneralProblem<Real> {
		return PreparedGeneralProblem<Real>{
				std::move(source), std::move(working), std::move(certificate),
				std::move(baseline), std::move(geometry)};
	}

	static auto replace_working(
			PreparedGeneralProblem<Real>& problem,
			general_disc::TrimmedWorkingPolynomial<Real> working) -> void {
		problem.working_ = std::move(working);
	}

	static auto replace_source_owner(
			PreparedGeneralProblem<Real>& problem,
			std::shared_ptr<CertifiedDiscNormInputState<Real> const> source) -> void {
		problem.source_ = std::move(source);
	}

	static auto replace_native_upper(PreparedGeneralProblem<Real>& problem,
	                                 Real value) -> void {
		problem.baseline_.upper_bound = value;
	}

	static auto replace_geometry(PreparedGeneralProblem<Real>& problem,
	                             GeometryContext<Real> geometry) -> void {
		problem.geometry_ = std::move(geometry);
	}

	[[nodiscard]] static auto native_witness(
			PreparedGeneralProblem<Real> const& problem)
			-> SupNormWitness<Real> const& {
		return problem.baseline_.witness;
	}

	[[nodiscard]] static auto has_bound_pending_gap(
			PreparedGeneralProblem<Real> const& problem,
			SupNormConfig<Real> const& config) -> bool {
		return problem.baseline_.pending_gap.bound_to(
				problem.baseline_.lower_bound, problem.baseline_.upper_bound, config);
	}

	[[nodiscard]] static auto has_bound_pending_gap(
			InitialCoverAssembly<Real> const& assembly,
			SupNormConfig<Real> const& config) -> bool {
		return has_bound_pending_gap(assembly.problem_, config);
	}

	[[nodiscard]] static auto assembly(
			PreparedGeneralProblem<Real> problem,
			IndexedCover<Real> indexed,
			general_disc::GeneralActionPlan plan,
			general_disc::GeneralLedgerSnapshot expected)
			-> InitialCoverAssembly<Real> {
		return InitialCoverAssembly<Real>{std::move(problem), std::move(indexed),
		                                  std::move(plan), expected};
	}
};
#endif

}  // namespace qsp_tools::polynomial::detail::general_disc_engine

namespace polynomial = qsp_tools::polynomial;
namespace adaptive = qsp_tools::polynomial::detail::adaptive;
namespace adaptive_engine = qsp_tools::polynomial::detail::adaptive_engine;
namespace general = qsp_tools::polynomial::detail::general_disc;
namespace general_engine = qsp_tools::polynomial::detail::general_disc_engine;
namespace spectral = qsp_tools::polynomial::detail::spectral;

namespace {
using Real = double;
using Interval = quest_qsvt::intervals::interval<Real>;
using Candidate = polynomial::detail::SupNormEnclosureCandidate<Real>;
using ResourceSelector = polynomial::detail::DiscNormResourceSelector;

#if defined(QSP_DISC_NORM_GENERAL_COVER_EVIDENCE_TESTS)
template <typename Evaluator>
concept WholeWorkingGeneralArcEvaluator = requires(
		polynomial::detail::CertifiedDiscNormInputState<Real> const& source,
		general::TrimmedWorkingPolynomial<Real> const& working,
		general_engine::GeometryContext<Real> const& geometry,
		adaptive::DyadicCell const& cell) {
	{
		Evaluator::evaluate(source, working, geometry, Real{1}, cell)
	} -> std::same_as<
			std::expected<general_engine::Arc<Real>, polynomial::SupNormFailure>>;
};

template <typename Evaluator>
concept SplitWorkingGeneralArcEvaluator = requires(
		polynomial::detail::CertifiedDiscNormInputState<Real> const& source,
		std::span<polynomial::ComplexRectangle<Real> const> coefficients,
		general_engine::GeometryContext<Real> const& geometry,
		adaptive::DyadicCell const& cell) {
	Evaluator::evaluate(source, coefficients, int{}, Real{}, geometry, Real{1},
	                    cell);
};

#if defined(QSP_DISC_NORM_GENERAL_COVER_EVIDENCE_TESTS)
static_assert(
		WholeWorkingGeneralArcEvaluator<general_engine::GeneralArcEvaluator<Real>>);
static_assert(!SplitWorkingGeneralArcEvaluator<
							general_engine::GeneralArcEvaluator<Real>>);
#endif
#endif

#if defined(QSP_DISC_NORM_REPORT_GATE_TESTS) || \
		defined(QSP_DISC_NORM_GENERAL_COVER_EVIDENCE_TESTS)
template <typename Range>
concept MaterializedResizableRange = requires(Range& range, std::size_t size) {
	range.capacity();
	range.reserve(size);
};
#endif

#if defined(QSP_DISC_NORM_REPORT_GATE_TESTS) || \
		defined(QSP_DISC_NORM_GENERAL_COVER_EVIDENCE_TESTS)
auto require_resource(std::expected<ResourceSelector::Decision,
                                    polynomial::SupNormFailure> result)
		-> polynomial::SupNormResourceEvidence {
	REQUIRE(result.has_value());
	REQUIRE(std::holds_alternative<polynomial::SupNormResourceEvidence>(*result));
	return std::get<polynomial::SupNormResourceEvidence>(std::move(*result));
}
#endif

#if defined(QSP_DISC_NORM_REPORT_GATE_TESTS)
auto initial_requirements(
		std::size_t workspace = 2 * sizeof(polynomial::ComplexRectangle<Real>))
		-> ResourceSelector::Requirements {
	return {
			.workspace_peak_bytes =
					polynomial::SupNormResourceRequirement::at_least(workspace),
			.live_arcs = polynomial::SupNormResourceRequirement::exact(16),
			.grid_size = polynomial::SupNormResourceRequirement::exact(16),
			.refinement_count = std::nullopt,
			.adaptive_work = polynomial::SupNormResourceRequirement::at_least(16)};
}

auto current_resources(Candidate const& candidate)
		-> ResourceSelector::Current {
	return {
			.workspace_peak_bytes = candidate.memory.logical_workspace_peak_bytes(),
			.live_arcs = candidate.work.current_live_arcs(),
			.grid_size = candidate.work.final_grid_size(),
			.refinement_count = candidate.work.arc_refinements(),
			.adaptive_work_units = candidate.work.adaptive_work_units()};
}

auto valid_candidate() -> Candidate {
	auto const config = polynomial::SupNormConfig<Real>{};
	auto gap = polynomial::SupNormGapCertificate<Real>::create(1.0, 1.0, config);
	REQUIRE(gap.has_value());
	auto const support = polynomial::CoefficientSupport{0, 0, 1};
	return Candidate{
			.lower_bound = 1.0,
			.upper_bound = 1.0,
			.center = {0.0, 0.0},
			.radius = 1.0,
			.rigor = polynomial::SupNormRigor::Exact,
			.termination = polynomial::SupNormTermination::AnalyticCompletion,
			.analytic_method = polynomial::SupNormAnalyticMethod::Constant,
			.support =
					polynomial::SupNormSupportEvidence<Real>{
							polynomial::Basis::Monomial, polynomial::Basis::Monomial,
							polynomial::BasisParams<Real>{}, polynomial::ExponentRange{0, 0},
							support, std::nullopt, support},
			.tail =
					polynomial::SupNormTailEvidence<Real>{
							polynomial::CoefficientTailPolicy::ExactZero, 0.0, true, 0, 0.0,
							0.0},
			.witness = polynomial::SupNormWitness<Real>::center_point(
					polynomial::ComplexRectangle<Real>{Interval::point(0.0),
					                                   Interval::point(0.0)},
					{0.0, 0.0}, 1.0),
			.work = polynomial::SupNormWork{{.total_work_units = 1,
			                                 .coefficient_scans = 1}},
			.memory =
					polynomial::SupNormMemoryEvidence{
							{.source_coefficient_payload_bytes = sizeof(std::complex<Real>)}},
			.resource_evidence = std::nullopt,
			.gap_certificate = *gap,
			.adaptive_certificate = std::nullopt,
			.general_certificate = std::nullopt,
			.general_replay = std::nullopt,
			.config = config};
}

auto nonanalytic_candidate() -> Candidate {
	auto candidate = valid_candidate();
	auto options = polynomial::SupNormOptions<Real>{};
	options.maximum_grid_size = 8;
	options.maximum_workspace_bytes = std::numeric_limits<std::size_t>::max();
	auto config = polynomial::SupNormConfig<Real>::create(options);
	REQUIRE(config.has_value());
	candidate.config = *config;
	candidate.upper_bound = 2.0;
	candidate.rigor = polynomial::SupNormRigor::OutwardRounded;
	candidate.termination = polynomial::SupNormTermination::GridLimit;
	candidate.analytic_method.reset();
	auto const support = polynomial::CoefficientSupport{0, 1, 2};
	candidate.support =
			polynomial::SupNormSupportEvidence<Real>{polynomial::Basis::Chebyshev,
			                                         polynomial::Basis::Chebyshev,
			                                         polynomial::BasisParams<Real>{},
			                                         polynomial::ExponentRange{0, 1},
			                                         support,
			                                         std::nullopt,
			                                         support};
	candidate.tail = polynomial::SupNormTailEvidence<Real>{
			polynomial::CoefficientTailPolicy::ExactZero, 0.0, true, 0, 0.0, 0.0};
	candidate.witness = polynomial::SupNormWitness<Real>::dyadic_boundary(
			polynomial::DyadicAngleProvenance{0, 0, 0},
			polynomial::ComplexRectangle<Real>{Interval::point(1.0),
			                                   Interval::point(0.0)},
			{1.0, 0.0}, 1.0);
	candidate.work =
			polynomial::SupNormWork{{.total_work_units = 2, .coefficient_scans = 2}};
	candidate.memory = polynomial::SupNormMemoryEvidence{
			{.source_coefficient_payload_bytes = 2 * sizeof(std::complex<Real>)}};
	candidate.resource_evidence = require_resource(ResourceSelector::select(
			initial_requirements(), current_resources(candidate), candidate.config));
	candidate.gap_certificate = *polynomial::SupNormGapCertificate<Real>::create(
			1.0, 2.0, candidate.config);
	return candidate;
}

auto adaptive_candidate() -> Candidate {
	auto candidate = valid_candidate();
	auto const support = polynomial::CoefficientSupport{0, 1, 2};
	candidate.lower_bound = 1.0;
	candidate.upper_bound = 1.0;
	candidate.center = {};
	candidate.radius = 1.0;
	candidate.rigor = polynomial::SupNormRigor::OutwardRounded;
	candidate.termination = polynomial::SupNormTermination::CertifiedTolerance;
	candidate.analytic_method.reset();
	candidate.support =
			polynomial::SupNormSupportEvidence<Real>{polynomial::Basis::Monomial,
			                                         polynomial::Basis::Monomial,
			                                         polynomial::BasisParams<Real>{},
			                                         polynomial::ExponentRange{0, 1},
			                                         support,
			                                         std::nullopt,
			                                         support};
	candidate.tail = polynomial::SupNormTailEvidence<Real>{
			polynomial::CoefficientTailPolicy::ExactZero, 0.0, true, 0, 0.0, 0.0};
	auto root = spectral::dyadic_root_of_unity<Real>(-1, 4);
	REQUIRE(root.has_value());
	auto const display =
			std::complex{std::midpoint(root->real().lower_unchecked(),
			                           root->real().upper_unchecked()),
			             std::midpoint(root->imaginary().lower_unchecked(),
			                           root->imaginary().upper_unchecked())};
	candidate.witness = polynomial::SupNormWitness<Real>::dyadic_boundary(
			polynomial::DyadicAngleProvenance{-1, 4, 7}, *root, display, 1.0);
	auto evidence = adaptive::make_initial_evidence<Real>(
			2, 16, 2 * sizeof(std::complex<Real>));
	REQUIRE(evidence.has_value());
	auto reported_snapshot = evidence->certificate().snapshot();
	reported_snapshot.work.total_work_units += 3;
	reported_snapshot.work.interval_operations += 3;
	candidate.work = polynomial::SupNormWork{reported_snapshot.work};
	candidate.memory = evidence->memory();
	candidate.adaptive_certificate =
			evidence->certificate().with_reported_snapshot(reported_snapshot);
	candidate.resource_evidence.reset();
	candidate.gap_certificate = *polynomial::SupNormGapCertificate<Real>::create(
			candidate.lower_bound, candidate.upper_bound, candidate.config);
	return candidate;
}

auto with_live_counts(polynomial::SupNormWork const& work,
                      std::size_t current_live_arcs,
                      std::size_t peak_live_arcs) -> polynomial::SupNormWork {
	return polynomial::SupNormWork{
			{.total_work_units = work.total_work_units(),
			 .adaptive_work_units = work.adaptive_work_units(),
			 .coefficient_scans = work.coefficient_scans(),
			 .adaptive_coefficient_scans = work.adaptive_coefficient_scans(),
			 .native_recurrence_steps = work.native_recurrence_steps(),
			 .adaptive_native_recurrence_steps =
			     work.adaptive_native_recurrence_steps(),
			 .point_evaluations = work.point_evaluations(),
			 .adaptive_point_evaluations = work.adaptive_point_evaluations(),
			 .interval_operations = work.interval_operations(),
			 .adaptive_interval_operations = work.adaptive_interval_operations(),
			 .exact_geometry_proofs = work.exact_geometry_proofs(),
			 .fft_twiddles = work.fft_twiddles(),
			 .fft_butterflies = work.fft_butterflies(),
			 .arcs_constructed = work.arcs_constructed(),
			 .arcs_evaluated = work.arcs_evaluated(),
			 .arc_refinements = work.arc_refinements(),
			 .uniform_rebuilds = work.uniform_rebuilds(),
			 .initial_grid_size = work.initial_grid_size(),
			 .final_grid_size = work.final_grid_size(),
			 .largest_grid_size = work.largest_grid_size(),
			 .current_live_arcs = current_live_arcs,
			 .peak_live_arcs = peak_live_arcs}};
}

auto validate(Candidate candidate) -> std::expected<
		std::shared_ptr<polynomial::detail::SupNormEnclosureState<Real> const>,
		polynomial::SupNormFailure> {
	return polynomial::detail::make_validated_enclosure_state(
			std::move(candidate));
}

void require_invalid(Candidate candidate) {
	auto result = validate(std::move(candidate));
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == polynomial::SupNormFailure::InvalidEnclosure);
}
#endif

}  // namespace

#if defined(QSP_DISC_NORM_REPORT_GATE_TESTS)
TEST_CASE("Disc-norm report state has one validated construction gate",
          "[unit][supnorm][disc][certified][foundation][state]") {
	auto valid = validate(valid_candidate());
	REQUIRE(valid.has_value());
	CHECK((*valid)->lower_bound == 1.0);
	CHECK((*valid)->upper_bound == 1.0);

	SECTION("bounds and enums") {
		auto nonfinite = valid_candidate();
		nonfinite.lower_bound = std::numeric_limits<Real>::quiet_NaN();
		CHECK(validate(std::move(nonfinite)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto reversed = valid_candidate();
		reversed.upper_bound = 0.5;
		CHECK(validate(std::move(reversed)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto false_exact = valid_candidate();
		false_exact.upper_bound = std::nextafter(1.0, 2.0);
		false_exact.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(
						1.0, false_exact.upper_bound, false_exact.config);
		CHECK(validate(std::move(false_exact)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto bad_rigor = valid_candidate();
		bad_rigor.rigor = static_cast<polynomial::SupNormRigor>(255);
		CHECK(validate(std::move(bad_rigor)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto bad_termination = valid_candidate();
		bad_termination.termination =
				static_cast<polynomial::SupNormTermination>(255);
		CHECK(validate(std::move(bad_termination)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto bad_center = valid_candidate();
		bad_center.center = {std::numeric_limits<Real>::infinity(), 0.0};
		CHECK(validate(std::move(bad_center)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto bad_radius = valid_candidate();
		bad_radius.radius = -1.0;
		CHECK(validate(std::move(bad_radius)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto negative_ordinary_exponent = valid_candidate();
		negative_ordinary_exponent.support =
				polynomial::SupNormSupportEvidence<Real>{
						polynomial::Basis::Monomial,
						polynomial::Basis::Monomial,
						polynomial::BasisParams<Real>{},
						polynomial::ExponentRange{-1, 0},
						polynomial::CoefficientSupport{-1, 0, 1},
						std::nullopt,
						polynomial::CoefficientSupport{0, 0, 1}};
		require_invalid(std::move(negative_ordinary_exponent));

		auto shifted_chebyshev_allocation = valid_candidate();
		shifted_chebyshev_allocation.support =
				polynomial::SupNormSupportEvidence<Real>{
						polynomial::Basis::Chebyshev,
						polynomial::Basis::Chebyshev,
						polynomial::BasisParams<Real>{},
						polynomial::ExponentRange{1, 1},
						polynomial::CoefficientSupport{1, 1, 1},
						std::nullopt,
						polynomial::CoefficientSupport{1, 1, 1}};
		require_invalid(std::move(shifted_chebyshev_allocation));
	}

	SECTION("pole and tolerance evidence") {
		auto false_pole = valid_candidate();
		false_pole.termination = polynomial::SupNormTermination::LaurentPole;
		CHECK(validate(std::move(false_pole)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto pole = valid_candidate();
		pole.lower_bound = std::numeric_limits<Real>::infinity();
		pole.upper_bound = std::numeric_limits<Real>::infinity();
		pole.termination = polynomial::SupNormTermination::LaurentPole;
		pole.analytic_method.reset();
		auto const negative_support = polynomial::CoefficientSupport{-1, -1, 1};
		pole.support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Laurent,
				polynomial::Basis::Laurent,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{-1, -1},
				negative_support,
				std::nullopt,
				negative_support};
		pole.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero, 0.0, false, 0, 0.0, 0.0};
		pole.witness.reset();
		pole.gap_certificate.reset();
		CHECK(validate(std::move(pole)).has_value());

		auto outside_false_pole = valid_candidate();
		outside_false_pole.lower_bound = std::numeric_limits<Real>::infinity();
		outside_false_pole.upper_bound = std::numeric_limits<Real>::infinity();
		outside_false_pole.center = {2.0, 0.0};
		outside_false_pole.radius = 0.5;
		outside_false_pole.termination =
				polynomial::SupNormTermination::LaurentPole;
		outside_false_pole.analytic_method.reset();
		outside_false_pole.support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Laurent,
				polynomial::Basis::Laurent,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{-1, -1},
				negative_support,
				std::nullopt,
				negative_support};
		outside_false_pole.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero, 0.0, false, 0, 0.0, 0.0};
		outside_false_pole.witness.reset();
		outside_false_pole.gap_certificate.reset();
		CHECK(validate(std::move(outside_false_pole)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto missed_pole = valid_candidate();
		missed_pole.support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Laurent,
				polynomial::Basis::Laurent,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{-1, -1},
				negative_support,
				std::nullopt,
				negative_support};
		CHECK(validate(std::move(missed_pole)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto false_tolerance = valid_candidate();
		false_tolerance.upper_bound = 2.0;
		false_tolerance.termination =
				polynomial::SupNormTermination::CertifiedTolerance;
		false_tolerance.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(
						1.0, 2.0, false_tolerance.config);
		CHECK(validate(std::move(false_tolerance)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto analytic_without_method = valid_candidate();
		analytic_without_method.analytic_method.reset();
		require_invalid(std::move(analytic_without_method));

		auto inconsistent_zero_completion = valid_candidate();
		inconsistent_zero_completion.analytic_method =
				polynomial::SupNormAnalyticMethod::Zero;
		inconsistent_zero_completion.support =
				polynomial::SupNormSupportEvidence<Real>{
						polynomial::Basis::Monomial,
						polynomial::Basis::Monomial,
						polynomial::BasisParams<Real>{},
						polynomial::ExponentRange{0, 0},
						std::nullopt,
						std::nullopt,
						std::nullopt};
		inconsistent_zero_completion.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero, 0.0, true, 1, 0.0, 0.0};
		require_invalid(std::move(inconsistent_zero_completion));

		auto constant_mislabeled_point_disc = valid_candidate();
		constant_mislabeled_point_disc.radius = 0.0;
		constant_mislabeled_point_disc.analytic_method =
				polynomial::SupNormAnalyticMethod::PointDisc;
		require_invalid(std::move(constant_mislabeled_point_disc));

		auto method_on_nonanalytic = valid_candidate();
		method_on_nonanalytic.rigor = polynomial::SupNormRigor::OutwardRounded;
		method_on_nonanalytic.termination =
				polynomial::SupNormTermination::PrecisionStall;
		require_invalid(std::move(method_on_nonanalytic));

		auto analytic_constant_mislabeled_nonanalytic = valid_candidate();
		analytic_constant_mislabeled_nonanalytic.upper_bound = 2.0;
		analytic_constant_mislabeled_nonanalytic.rigor =
				polynomial::SupNormRigor::OutwardRounded;
		analytic_constant_mislabeled_nonanalytic.termination =
				polynomial::SupNormTermination::PrecisionStall;
		analytic_constant_mislabeled_nonanalytic.analytic_method.reset();
		analytic_constant_mislabeled_nonanalytic.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(
						1.0, 2.0, analytic_constant_mislabeled_nonanalytic.config);
		require_invalid(std::move(analytic_constant_mislabeled_nonanalytic));

		auto false_single_monomial = valid_candidate();
		false_single_monomial.analytic_method =
				polynomial::SupNormAnalyticMethod::SingleMonomial;
		false_single_monomial.support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Monomial,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 1},
				polynomial::CoefficientSupport{0, 1, 2},
				std::nullopt,
				polynomial::CoefficientSupport{0, 1, 2}};
		false_single_monomial.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero, 0.0, true, 0, 0.0, 0.0};
		require_invalid(std::move(false_single_monomial));

		auto positive_monomial_inward = valid_candidate();
		positive_monomial_inward.center = {2.0, 0.0};
		positive_monomial_inward.radius = 0.5;
		positive_monomial_inward.analytic_method =
				polynomial::SupNormAnalyticMethod::SingleMonomial;
		positive_monomial_inward.support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Monomial,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{1, 1},
				polynomial::CoefficientSupport{1, 1, 1},
				std::nullopt,
				polynomial::CoefficientSupport{1, 1, 1}};
		positive_monomial_inward.witness =
				polynomial::SupNormWitness<Real>::analytic_radial_inward(
						polynomial::ComplexRectangle<Real>{Interval::point(1.5),
						                                   Interval::point(0.0)},
						{1.5, 0.0}, 1.0);
		require_invalid(std::move(positive_monomial_inward));

		auto point_disc_boundary_witness = valid_candidate();
		point_disc_boundary_witness.radius = 0.0;
		point_disc_boundary_witness.analytic_method =
				polynomial::SupNormAnalyticMethod::PointDisc;
		point_disc_boundary_witness.witness =
				polynomial::SupNormWitness<Real>::dyadic_boundary(
						polynomial::DyadicAngleProvenance{0, 0, 0},
						polynomial::ComplexRectangle<Real>{Interval::point(0.0),
						                                   Interval::point(0.0)},
						{0.0, 0.0}, 1.0);
		require_invalid(std::move(point_disc_boundary_witness));
	}

	SECTION("resource terminations require a rejected next requirement") {
		auto understated_adaptive_initial = nonanalytic_candidate();
		auto const adaptive_support = polynomial::CoefficientSupport{0, 1, 2};
		understated_adaptive_initial.support =
				polynomial::SupNormSupportEvidence<Real>{
						polynomial::Basis::Monomial,
						polynomial::Basis::Monomial,
						polynomial::BasisParams<Real>{},
						polynomial::ExponentRange{0, 1},
						adaptive_support,
						std::nullopt,
						adaptive_support};
		require_invalid(std::move(understated_adaptive_initial));

		auto grid = nonanalytic_candidate();
		auto const ordinary_support = polynomial::CoefficientSupport{0, 1, 2};
		grid.support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Chebyshev,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 1},
				ordinary_support,
				std::nullopt,
				ordinary_support};
		CHECK(validate(grid).has_value());
		REQUIRE(grid.resource_evidence);
		REQUIRE(grid.resource_evidence->workspace_peak_bytes_requirement());
		CHECK(grid.resource_evidence->workspace_peak_bytes_requirement()
		          ->lower_bound() ==
		      initial_requirements().workspace_peak_bytes->lower_bound());
		REQUIRE(grid.resource_evidence->live_arcs_requirement());
		CHECK(grid.resource_evidence->live_arcs_requirement()->lower_bound() == 16);
		REQUIRE(grid.resource_evidence->grid_size_requirement());
		CHECK(grid.resource_evidence->grid_size_requirement()->lower_bound() == 16);
		CHECK_FALSE(grid.resource_evidence->refinement_count_requirement());
		REQUIRE(grid.resource_evidence->adaptive_work_requirement());
		CHECK(grid.resource_evidence->adaptive_work_requirement()->lower_bound() ==
		      16);
		CHECK_FALSE(
				grid.resource_evidence->adaptive_work_requirement()->upper_bound());

		auto inconsistent_exact_baseline_work = grid;
		auto exact_baseline_requirements = initial_requirements();
		exact_baseline_requirements.adaptive_work =
				polynomial::SupNormResourceRequirement::exact(16);
		inconsistent_exact_baseline_work.resource_evidence =
				require_resource(ResourceSelector::select(
						exact_baseline_requirements,
						current_resources(inconsistent_exact_baseline_work),
						inconsistent_exact_baseline_work.config));
		require_invalid(std::move(inconsistent_exact_baseline_work));

		auto inconsistent_stronger_baseline_work = grid;
		auto stronger_baseline_requirements = initial_requirements();
		stronger_baseline_requirements.adaptive_work =
				polynomial::SupNormResourceRequirement::at_least(17);
		inconsistent_stronger_baseline_work.resource_evidence =
				require_resource(ResourceSelector::select(
						stronger_baseline_requirements,
						current_resources(inconsistent_stronger_baseline_work),
						inconsistent_stronger_baseline_work.config));
		require_invalid(std::move(inconsistent_stronger_baseline_work));

		auto reversed_requirement =
				polynomial::SupNormResourceRequirement::enclosed(2, 1);
		REQUIRE_FALSE(reversed_requirement.has_value());
		CHECK(reversed_requirement.error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);
		auto overlap_options = polynomial::SupNormOptions<Real>{};
		overlap_options.maximum_workspace_bytes = 64;
		overlap_options.maximum_grid_size = 8;
		auto overlap_config =
				polynomial::SupNormConfig<Real>::create(overlap_options);
		REQUIRE(overlap_config.has_value());
		auto overlap_requirements = initial_requirements();
		auto overlap_workspace =
				polynomial::SupNormResourceRequirement::enclosed(0, 65);
		REQUIRE(overlap_workspace.has_value());
		overlap_requirements.workspace_peak_bytes = *overlap_workspace;
		auto overlap = ResourceSelector::select(
				overlap_requirements, ResourceSelector::Current{0, 0, 0, 0, 0},
				*overlap_config);
		REQUIRE(overlap.has_value());
		CHECK(std::holds_alternative<ResourceSelector::ResourceInconclusive>(
				*overlap));

		auto disabled_workspace_options = polynomial::SupNormOptions<Real>{};
		disabled_workspace_options.maximum_workspace_bytes =
				std::numeric_limits<std::size_t>::max();
		disabled_workspace_options.maximum_grid_size = 8;
		auto disabled_workspace_config =
				polynomial::SupNormConfig<Real>::create(disabled_workspace_options);
		REQUIRE(disabled_workspace_config.has_value());
		auto disabled_workspace_decision = ResourceSelector::select(
				initial_requirements(), ResourceSelector::Current{0, 0, 0, 0, 0},
				*disabled_workspace_config);
		auto disabled_workspace_resource =
				require_resource(std::move(disabled_workspace_decision));
		CHECK(disabled_workspace_resource.kind() ==
		      polynomial::SupNormResourceKind::GridSize);
		CHECK(disabled_workspace_resource.required_next_lower_bound() == 16);

		auto finite_workspace_options = disabled_workspace_options;
		finite_workspace_options.maximum_workspace_bytes =
				initial_requirements().workspace_peak_bytes->lower_bound();
		auto finite_workspace_config =
				polynomial::SupNormConfig<Real>::create(finite_workspace_options);
		REQUIRE(finite_workspace_config.has_value());
		auto finite_workspace_decision = ResourceSelector::select(
				initial_requirements(), ResourceSelector::Current{0, 0, 0, 0, 0},
				*finite_workspace_config);
		REQUIRE(finite_workspace_decision.has_value());
		CHECK(std::holds_alternative<ResourceSelector::ResourceInconclusive>(
				*finite_workspace_decision));

		auto nonresource_with_evidence = valid_candidate();
		nonresource_with_evidence.resource_evidence = grid.resource_evidence;
		require_invalid(std::move(nonresource_with_evidence));

		auto missing_grid = grid;
		missing_grid.resource_evidence.reset();
		require_invalid(std::move(missing_grid));

		auto skipped_grid_transition = grid;
		auto skipped_requirements = initial_requirements();
		skipped_requirements.grid_size =
				polynomial::SupNormResourceRequirement::exact(32);
		skipped_grid_transition.resource_evidence =
				require_resource(ResourceSelector::select(
						skipped_requirements, current_resources(skipped_grid_transition),
						skipped_grid_transition.config));
		require_invalid(std::move(skipped_grid_transition));

		auto larger_grid_options = polynomial::SupNormOptions<Real>{};
		larger_grid_options.maximum_grid_size = 16;
		auto larger_grid_config =
				polynomial::SupNormConfig<Real>::create(larger_grid_options);
		REQUIRE(larger_grid_config.has_value());
		auto evidence_reused_with_larger_cap = grid;
		evidence_reused_with_larger_cap.config = *larger_grid_config;
		evidence_reused_with_larger_cap.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 2.0,
				                                                 *larger_grid_config);
		require_invalid(std::move(evidence_reused_with_larger_cap));

		auto memory_options = polynomial::SupNormOptions<Real>{};
		memory_options.maximum_workspace_bytes = 0;
		auto memory_config =
				polynomial::SupNormConfig<Real>::create(memory_options);
		REQUIRE(memory_config.has_value());
		auto workspace = grid;
		workspace.config = *memory_config;
		workspace.termination = polynomial::SupNormTermination::MemoryLimit;
		workspace.resource_evidence = require_resource(ResourceSelector::select(
				initial_requirements(), current_resources(workspace),
				workspace.config));
		workspace.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 2.0,
				                                                 *memory_config);
		CHECK(validate(workspace).has_value());

		auto arc_options = polynomial::SupNormOptions<Real>{};
		arc_options.maximum_arc_count = 0;
		arc_options.maximum_workspace_bytes =
				std::numeric_limits<std::size_t>::max();
		auto arc_config = polynomial::SupNormConfig<Real>::create(arc_options);
		REQUIRE(arc_config.has_value());
		auto arcs = grid;
		arcs.config = *arc_config;
		arcs.termination = polynomial::SupNormTermination::MemoryLimit;
		arcs.resource_evidence = require_resource(ResourceSelector::select(
				initial_requirements(), current_resources(arcs), arcs.config));
		arcs.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 2.0, *arc_config);
		CHECK(validate(arcs).has_value());

		auto refinement_options = polynomial::SupNormOptions<Real>{};
		refinement_options.maximum_refinements = 0;
		auto refinement_config =
				polynomial::SupNormConfig<Real>::create(refinement_options);
		REQUIRE(refinement_config.has_value());
		auto refinement = grid;
		refinement.config = *refinement_config;
		refinement.termination = polynomial::SupNormTermination::RefinementLimit;
		refinement.work = polynomial::SupNormWork{{.total_work_units = 2,
		                                           .coefficient_scans = 2,
		                                           .initial_grid_size = 16,
		                                           .final_grid_size = 16,
		                                           .largest_grid_size = 16}};
		auto refinement_requirements = ResourceSelector::Requirements{
				.workspace_peak_bytes =
						polynomial::SupNormResourceRequirement::exact(0),
				.live_arcs = polynomial::SupNormResourceRequirement::exact(0),
				.grid_size = std::nullopt,
				.refinement_count = polynomial::SupNormResourceRequirement::exact(1),
				.adaptive_work = polynomial::SupNormResourceRequirement::at_least(1)};
		refinement.resource_evidence = require_resource(ResourceSelector::select(
				refinement_requirements, current_resources(refinement),
				refinement.config));
		refinement.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 2.0,
				                                                 *refinement_config);
		require_invalid(refinement);
		auto skipped_refinement = refinement;
		refinement_requirements.refinement_count =
				polynomial::SupNormResourceRequirement::exact(2);
		skipped_refinement.resource_evidence =
				require_resource(ResourceSelector::select(
						refinement_requirements, current_resources(skipped_refinement),
						skipped_refinement.config));
		require_invalid(std::move(skipped_refinement));

		auto work_options = polynomial::SupNormOptions<Real>{};
		work_options.maximum_adaptive_work = 0;
		work_options.maximum_workspace_bytes =
				std::numeric_limits<std::size_t>::max();
		auto work_config = polynomial::SupNormConfig<Real>::create(work_options);
		REQUIRE(work_config.has_value());
		auto work = grid;
		work.config = *work_config;
		work.termination = polynomial::SupNormTermination::WorkLimit;
		work.resource_evidence = require_resource(ResourceSelector::select(
				initial_requirements(), current_resources(work), work.config));
		work.gap_certificate = *polynomial::SupNormGapCertificate<Real>::create(
				1.0, 2.0, *work_config);
		CHECK(validate(work).has_value());

		// Evidence selected under a grid-only cap cannot be relabelled when an
		// earlier workspace cap also binds: replay selects workspace first.
		auto simultaneous_options = polynomial::SupNormOptions<Real>{};
		simultaneous_options.maximum_workspace_bytes = 0;
		simultaneous_options.maximum_grid_size = 0;
		simultaneous_options.maximum_adaptive_work = 0;
		auto simultaneous_config =
				polynomial::SupNormConfig<Real>::create(simultaneous_options);
		REQUIRE(simultaneous_config.has_value());
		auto relabelled_grid = grid;
		relabelled_grid.config = *simultaneous_config;
		relabelled_grid.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(
						1.0, 2.0, relabelled_grid.config);
		require_invalid(std::move(relabelled_grid));
		auto simultaneous = grid;
		simultaneous.config = *simultaneous_config;
		simultaneous.termination = polynomial::SupNormTermination::MemoryLimit;
		simultaneous.resource_evidence = require_resource(ResourceSelector::select(
				initial_requirements(), current_resources(simultaneous),
				simultaneous.config));
		simultaneous.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 2.0,
				                                                 simultaneous.config);
		CHECK(validate(simultaneous).has_value());
		CHECK(simultaneous.resource_evidence->kind() ==
		      polynomial::SupNormResourceKind::WorkspacePeakBytes);

		// Current live arcs, not their historical peak, bind the selected
		// evidence's current usage.
		auto live_options = polynomial::SupNormOptions<Real>{};
		live_options.maximum_arc_count = 5;
		live_options.maximum_workspace_bytes =
				std::numeric_limits<std::size_t>::max();
		auto live_config = polynomial::SupNormConfig<Real>::create(live_options);
		REQUIRE(live_config.has_value());
		auto live = grid;
		live.config = *live_config;
		live.termination = polynomial::SupNormTermination::MemoryLimit;
		live.work = polynomial::SupNormWork{{.total_work_units = 2,
		                                     .coefficient_scans = 2,
		                                     .current_live_arcs = 3,
		                                     .peak_live_arcs = 5}};
		live.resource_evidence = require_resource(ResourceSelector::select(
				initial_requirements(), current_resources(live), live.config));
		live.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 2.0, live.config);
		require_invalid(live);
		CHECK(live.resource_evidence->current() == 3);
		auto wrong_current_live = live;
		wrong_current_live.work = polynomial::SupNormWork{{.total_work_units = 2,
		                                                   .coefficient_scans = 2,
		                                                   .current_live_arcs = 4,
		                                                   .peak_live_arcs = 5}};
		require_invalid(std::move(wrong_current_live));
		auto current_exceeds_peak = live;
		current_exceeds_peak.work = polynomial::SupNormWork{{.total_work_units = 2,
		                                                     .coefficient_scans = 2,
		                                                     .current_live_arcs = 6,
		                                                     .peak_live_arcs = 5}};
		require_invalid(std::move(current_exceeds_peak));
	}

	SECTION("witness tail support and accounting") {
		auto witness_mismatch = valid_candidate();
		witness_mismatch.witness = polynomial::SupNormWitness<Real>::center_point(
				polynomial::ComplexRectangle<Real>{Interval::point(0.0),
				                                   Interval::point(0.0)},
				{0.0, 0.0}, 0.5);
		CHECK(validate(std::move(witness_mismatch)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto empty_witness = valid_candidate();
		empty_witness.witness = polynomial::SupNormWitness<Real>::center_point(
				polynomial::ComplexRectangle<Real>{Interval::empty(),
				                                   Interval::point(0.0)},
				{0.0, 0.0}, 1.0);
		CHECK(validate(std::move(empty_witness)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto invalid_display = valid_candidate();
		invalid_display.witness = polynomial::SupNormWitness<Real>::center_point(
				polynomial::ComplexRectangle<Real>{Interval::point(0.0),
				                                   Interval::point(0.0)},
				{std::numeric_limits<Real>::infinity(), 0.0}, 1.0);
		CHECK(validate(std::move(invalid_display)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto off_disc_dyadic = valid_candidate();
		off_disc_dyadic.witness = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{0, 0, 0},
				polynomial::ComplexRectangle<Real>{Interval::point(2.0),
				                                   Interval::point(0.0)},
				{2.0, 0.0}, 1.0);
		require_invalid(std::move(off_disc_dyadic));

		auto unsupported_dyadic_angle = valid_candidate();
		unsupported_dyadic_angle.witness =
				polynomial::SupNormWitness<Real>::dyadic_boundary(
						polynomial::DyadicAngleProvenance{1, 2, 0},
						polynomial::ComplexRectangle<Real>{Interval::point(1.0),
						                                   Interval::point(0.0)},
						{1.0, 0.0}, 1.0);
		require_invalid(std::move(unsupported_dyadic_angle));

		auto valid_dyadic = nonanalytic_candidate();
		valid_dyadic.upper_bound = 2.0;
		valid_dyadic.rigor = polynomial::SupNormRigor::OutwardRounded;
		valid_dyadic.analytic_method.reset();
		valid_dyadic.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 2.0,
				                                                 valid_dyadic.config);
		valid_dyadic.witness = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{0, 17, 42},
				polynomial::ComplexRectangle<Real>{Interval::point(1.0),
				                                   Interval::point(0.0)},
				{1.0, 0.0}, 1.0);
		CHECK(validate(std::move(valid_dyadic)).has_value());

		auto valid_radial = nonanalytic_candidate();
		valid_radial.upper_bound = 2.0;
		valid_radial.center = {2.0, 0.0};
		valid_radial.radius = 0.5;
		valid_radial.rigor = polynomial::SupNormRigor::OutwardRounded;
		valid_radial.analytic_method.reset();
		valid_radial.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 2.0,
				                                                 valid_radial.config);
		valid_radial.witness =
				polynomial::SupNormWitness<Real>::analytic_radial_outward(
						polynomial::ComplexRectangle<Real>{Interval::point(2.5),
						                                   Interval::point(0.0)},
						{2.5, 0.0}, 1.0);
		CHECK(validate(std::move(valid_radial)).has_value());

		auto inconsistent_radial = valid_candidate();
		inconsistent_radial.center = {2.0, 0.0};
		inconsistent_radial.radius = 0.5;
		inconsistent_radial.witness =
				polynomial::SupNormWitness<Real>::analytic_radial_outward(
						polynomial::ComplexRectangle<Real>{Interval::point(1.5),
						                                   Interval::point(0.0)},
						{1.5, 0.0}, 1.0);
		require_invalid(std::move(inconsistent_radial));

		auto undefined_radial = valid_candidate();
		undefined_radial.witness =
				polynomial::SupNormWitness<Real>::analytic_radial_outward(
						polynomial::ComplexRectangle<Real>{Interval::point(1.0),
						                                   Interval::point(0.0)},
						{1.0, 0.0}, 1.0);
		require_invalid(std::move(undefined_radial));

		auto tail_mismatch = valid_candidate();
		tail_mismatch.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::Threshold, 0.25, true, 0, 0.0, 0.0};
		CHECK(validate(std::move(tail_mismatch)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto support_mismatch = valid_candidate();
		support_mismatch.support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Monomial,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 0},
				polynomial::CoefficientSupport{1, 0, 2},
				std::nullopt,
				std::nullopt};
		CHECK(validate(std::move(support_mismatch)).error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto one_nonzero_with_wide_support = valid_candidate();
		one_nonzero_with_wide_support.support =
				polynomial::SupNormSupportEvidence<Real>{
						polynomial::Basis::Monomial,
						polynomial::Basis::Monomial,
						polynomial::BasisParams<Real>{},
						polynomial::ExponentRange{0, 1},
						polynomial::CoefficientSupport{0, 1, 1},
						std::nullopt,
						polynomial::CoefficientSupport{0, 1, 1}};
		one_nonzero_with_wide_support.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero, 0.0, true, 1, 0.0, 0.0};
		require_invalid(std::move(one_nonzero_with_wide_support));

		auto exact_zero_drops_nonzero = valid_candidate();
		exact_zero_drops_nonzero.support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Monomial,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 1},
				polynomial::CoefficientSupport{0, 1, 2},
				std::nullopt,
				polynomial::CoefficientSupport{0, 0, 1}};
		exact_zero_drops_nonzero.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero, 0.0, true, 1, 0.0, 0.0};
		require_invalid(std::move(exact_zero_drops_nonzero));

		auto exact_zero_removes_retained_support = valid_candidate();
		exact_zero_removes_retained_support.support =
				polynomial::SupNormSupportEvidence<Real>{
						polynomial::Basis::Monomial,
						polynomial::Basis::Monomial,
						polynomial::BasisParams<Real>{},
						polynomial::ExponentRange{0, 0},
						polynomial::CoefficientSupport{0, 0, 1},
						std::nullopt,
						std::nullopt};
		exact_zero_removes_retained_support
				.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero, 0.0, true, 1, 0.0, 0.0};
		require_invalid(std::move(exact_zero_removes_retained_support));

		auto threshold_options = polynomial::SupNormOptions<Real>{};
		threshold_options.tail_policy =
				polynomial::CoefficientTailPolicy::Threshold;
		threshold_options.coefficient_threshold = 0.25;
		auto threshold_config =
				polynomial::SupNormConfig<Real>::create(threshold_options);
		REQUIRE(threshold_config.has_value());
		auto threshold_drops_nonzero_without_budget = valid_candidate();
		threshold_drops_nonzero_without_budget.config = *threshold_config;
		threshold_drops_nonzero_without_budget.support =
				polynomial::SupNormSupportEvidence<Real>{
						polynomial::Basis::Monomial,
						polynomial::Basis::Monomial,
						polynomial::BasisParams<Real>{},
						polynomial::ExponentRange{0, 1},
						polynomial::CoefficientSupport{0, 1, 2},
						std::nullopt,
						polynomial::CoefficientSupport{0, 0, 1}};
		threshold_drops_nonzero_without_budget
				.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::Threshold, 0.25, true, 1, 0.0, 0.0};
		threshold_drops_nonzero_without_budget.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 1.0,
				                                                 *threshold_config);
		require_invalid(std::move(threshold_drops_nonzero_without_budget));

		auto converted_exact_zero_drops_nonzero = valid_candidate();
		converted_exact_zero_drops_nonzero.support =
				polynomial::SupNormSupportEvidence<Real>{
						polynomial::Basis::Chebyshev,
						polynomial::Basis::Monomial,
						polynomial::BasisParams<Real>{},
						polynomial::ExponentRange{0, 1},
						polynomial::CoefficientSupport{0, 1, 2},
						polynomial::CoefficientSupport{0, 1, 2},
						polynomial::CoefficientSupport{0, 0, 1}};
		converted_exact_zero_drops_nonzero
				.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero, 0.0, true, 1, 0.0, 0.0};
		converted_exact_zero_drops_nonzero.analytic_method =
				polynomial::SupNormAnalyticMethod::Constant;
		require_invalid(std::move(converted_exact_zero_drops_nonzero));

		auto threshold_replaces_equal_count_support = valid_candidate();
		threshold_replaces_equal_count_support.config = *threshold_config;
		threshold_replaces_equal_count_support.support =
				polynomial::SupNormSupportEvidence<Real>{
						polynomial::Basis::Monomial,
						polynomial::Basis::Monomial,
						polynomial::BasisParams<Real>{},
						polynomial::ExponentRange{0, 2},
						polynomial::CoefficientSupport{0, 1, 2},
						std::nullopt,
						polynomial::CoefficientSupport{1, 2, 2}};
		threshold_replaces_equal_count_support
				.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::Threshold, 0.25, true, 1, 0.0, 0.0};
		threshold_replaces_equal_count_support.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 1.0,
				                                                 *threshold_config);
		require_invalid(std::move(threshold_replaces_equal_count_support));

		auto converted_support_exceeds_degree = nonanalytic_candidate();
		converted_support_exceeds_degree.upper_bound = 2.0;
		converted_support_exceeds_degree.rigor =
				polynomial::SupNormRigor::OutwardRounded;
		converted_support_exceeds_degree.analytic_method.reset();
		converted_support_exceeds_degree.support =
				polynomial::SupNormSupportEvidence<Real>{
						polynomial::Basis::Chebyshev,
						polynomial::Basis::Monomial,
						polynomial::BasisParams<Real>{},
						polynomial::ExponentRange{0, 1},
						polynomial::CoefficientSupport{0, 0, 1},
						polynomial::CoefficientSupport{0, 2, 2},
						polynomial::CoefficientSupport{0, 2, 2}};
		converted_support_exceeds_degree
				.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero, 0.0, true, 0, 0.0, 0.0};
		converted_support_exceeds_degree.witness =
				polynomial::SupNormWitness<Real>::dyadic_boundary(
						polynomial::DyadicAngleProvenance{0, 0, 0},
						polynomial::ComplexRectangle<Real>{Interval::point(1.0),
						                                   Interval::point(0.0)},
						{1.0, 0.0}, 1.0);
		converted_support_exceeds_degree.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(
						1.0, 2.0, converted_support_exceeds_degree.config);
		require_invalid(std::move(converted_support_exceeds_degree));

		auto work_mismatch = valid_candidate();
		work_mismatch.work = polynomial::SupNormWork{
				{.total_work_units = 0, .coefficient_scans = 1}};
		auto work_mismatch_result = validate(std::move(work_mismatch));
		REQUIRE_FALSE(work_mismatch_result.has_value());
		CHECK(work_mismatch_result.error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);

		auto hidden_geometry_work = valid_candidate();
		hidden_geometry_work.work =
				polynomial::SupNormWork{{.total_work_units = 1,
				                         .coefficient_scans = 1,
				                         .exact_geometry_proofs = 1}};
		require_invalid(std::move(hidden_geometry_work));

		auto overflowing_work = valid_candidate();
		overflowing_work.work = polynomial::SupNormWork{
				{.total_work_units = std::numeric_limits<std::size_t>::max(),
				 .coefficient_scans = std::numeric_limits<std::size_t>::max(),
				 .exact_geometry_proofs = 1}};
		auto overflowing_work_result = validate(std::move(overflowing_work));
		REQUIRE_FALSE(overflowing_work_result.has_value());
		CHECK(overflowing_work_result.error() ==
		      polynomial::SupNormFailure::AccountingOverflow);

		auto reversed_grid_topology = valid_candidate();
		reversed_grid_topology.work =
				polynomial::SupNormWork{{.total_work_units = 1,
				                         .coefficient_scans = 1,
				                         .initial_grid_size = 32,
				                         .final_grid_size = 16,
				                         .largest_grid_size = 32}};
		require_invalid(std::move(reversed_grid_topology));

		auto non_radix_two_grid = valid_candidate();
		non_radix_two_grid.work =
				polynomial::SupNormWork{{.total_work_units = 1,
				                         .coefficient_scans = 1,
				                         .initial_grid_size = 24,
				                         .final_grid_size = 24,
				                         .largest_grid_size = 24}};
		require_invalid(std::move(non_radix_two_grid));

		auto undersized_initial_grid = valid_candidate();
		undersized_initial_grid.work =
				polynomial::SupNormWork{{.total_work_units = 1,
				                         .coefficient_scans = 1,
				                         .initial_grid_size = 8,
				                         .final_grid_size = 8,
				                         .largest_grid_size = 8}};
		require_invalid(std::move(undersized_initial_grid));

		auto partially_absent_grid = valid_candidate();
		partially_absent_grid.work =
				polynomial::SupNormWork{{.total_work_units = 1,
				                         .coefficient_scans = 1,
				                         .final_grid_size = 16,
				                         .largest_grid_size = 16}};
		require_invalid(std::move(partially_absent_grid));

		auto hidden_grid_without_certificate = valid_candidate();
		hidden_grid_without_certificate.work =
				polynomial::SupNormWork{{.total_work_units = 1,
				                         .coefficient_scans = 1,
				                         .initial_grid_size = 16,
				                         .final_grid_size = 16,
				                         .largest_grid_size = 16,
				                         .current_live_arcs = 16,
				                         .peak_live_arcs = 16}};
		require_invalid(std::move(hidden_grid_without_certificate));

		auto excessive_refinement = valid_candidate();
		auto refinement_options = polynomial::SupNormOptions<Real>{};
		refinement_options.maximum_refinements = 0;
		auto refinement_config =
				polynomial::SupNormConfig<Real>::create(refinement_options);
		REQUIRE(refinement_config.has_value());
		excessive_refinement.config = *refinement_config;
		excessive_refinement.work = polynomial::SupNormWork{
				{.total_work_units = 2, .coefficient_scans = 1, .arc_refinements = 1}};
		excessive_refinement.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 1.0,
				                                                 *refinement_config);
		require_invalid(std::move(excessive_refinement));

		auto excessive_adaptive_work = valid_candidate();
		auto work_options = polynomial::SupNormOptions<Real>{};
		work_options.maximum_adaptive_work = 0;
		auto work_config = polynomial::SupNormConfig<Real>::create(work_options);
		REQUIRE(work_config.has_value());
		excessive_adaptive_work.config = *work_config;
		excessive_adaptive_work.work =
				polynomial::SupNormWork{{.total_work_units = 2,
				                         .adaptive_work_units = 1,
				                         .coefficient_scans = 1,
				                         .interval_operations = 1,
				                         .adaptive_interval_operations = 1}};
		excessive_adaptive_work.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 1.0,
				                                                 *work_config);
		require_invalid(std::move(excessive_adaptive_work));

		auto hidden_fft_work = valid_candidate();
		hidden_fft_work.work = polynomial::SupNormWork{{.total_work_units = 1,
		                                                .fft_twiddles = 1,
		                                                .initial_grid_size = 16,
		                                                .final_grid_size = 16,
		                                                .largest_grid_size = 16}};
		require_invalid(std::move(hidden_fft_work));

		auto hidden_direct_adaptive_work = valid_candidate();
		hidden_direct_adaptive_work.work =
				polynomial::SupNormWork{{.total_work_units = 1,
				                         .point_evaluations = 1,
				                         .adaptive_point_evaluations = 1}};
		require_invalid(std::move(hidden_direct_adaptive_work));

		auto hidden_adaptive_recurrence_work = valid_candidate();
		hidden_adaptive_recurrence_work.work =
				polynomial::SupNormWork{{.total_work_units = 2,
				                         .adaptive_work_units = 0,
				                         .coefficient_scans = 1,
				                         .native_recurrence_steps = 1,
				                         .adaptive_native_recurrence_steps = 1}};
		require_invalid(std::move(hidden_adaptive_recurrence_work));

		auto hidden_adaptive_scan_work = valid_candidate();
		hidden_adaptive_scan_work.work =
				polynomial::SupNormWork{{.total_work_units = 2,
				                         .adaptive_work_units = 0,
				                         .coefficient_scans = 2,
				                         .adaptive_coefficient_scans = 1}};
		require_invalid(std::move(hidden_adaptive_scan_work));

		auto memory_mismatch = valid_candidate();
		memory_mismatch.memory = polynomial::SupNormMemoryEvidence{
				{.logical_workspace_peak_bytes = 0, .prepared_coefficient_bytes = 1}};
		require_invalid(std::move(memory_mismatch));

		auto nonconcurrent_components = nonanalytic_candidate();
		nonconcurrent_components.memory = polynomial::SupNormMemoryEvidence{
				{.source_coefficient_payload_bytes = 2 * sizeof(std::complex<Real>),
				 .logical_workspace_peak_bytes = 16,
				 .prepared_coefficient_bytes = 8,
				 .fft_buffer_bytes = 16}};
		CHECK(validate(std::move(nonconcurrent_components)).has_value());

		auto peak_exceeds_all_component_lifetimes = nonanalytic_candidate();
		peak_exceeds_all_component_lifetimes.memory =
				polynomial::SupNormMemoryEvidence{
						{.source_coefficient_payload_bytes = 2 * sizeof(std::complex<Real>),
						 .logical_workspace_peak_bytes = 25,
						 .prepared_coefficient_bytes = 8,
						 .fft_buffer_bytes = 16}};
		require_invalid(std::move(peak_exceeds_all_component_lifetimes));

		auto snapshot_is_not_workspace = valid_candidate();
		auto no_workspace_options = polynomial::SupNormOptions<Real>{};
		no_workspace_options.maximum_workspace_bytes = 0;
		auto no_workspace_config =
				polynomial::SupNormConfig<Real>::create(no_workspace_options);
		REQUIRE(no_workspace_config.has_value());
		snapshot_is_not_workspace.config = *no_workspace_config;
		snapshot_is_not_workspace.memory = polynomial::SupNormMemoryEvidence{
				{.source_coefficient_payload_bytes = sizeof(std::complex<Real>),
				 .logical_workspace_peak_bytes = 0}};
		snapshot_is_not_workspace.gap_certificate =
				*polynomial::SupNormGapCertificate<Real>::create(1.0, 1.0,
				                                                 *no_workspace_config);
		CHECK(validate(std::move(snapshot_is_not_workspace)).has_value());

		auto inconsistent_snapshot_bytes = valid_candidate();
		inconsistent_snapshot_bytes.memory = polynomial::SupNormMemoryEvidence{
				{.source_coefficient_payload_bytes = 4096,
				 .logical_workspace_peak_bytes = 0}};
		require_invalid(std::move(inconsistent_snapshot_bytes));
	}
}

TEST_CASE("Report gate reconstructs nonzero dyadic witness geometry",
          "[unit][supnorm][disc][certified][adaptive][state][witness]") {
	auto valid = adaptive_candidate();
	REQUIRE(valid.witness);
	REQUIRE(valid.witness->angle());
	CHECK(valid.witness->angle()->numerator() == -1);
	CHECK(validate(valid).has_value());

	auto wrong_numerator = adaptive_candidate();
	auto const witness = *wrong_numerator.witness;
	wrong_numerator.witness = polynomial::SupNormWitness<Real>::dyadic_boundary(
			polynomial::DyadicAngleProvenance{2, 4, 7}, witness.point(),
			witness.display_point(), witness.magnitude_lower_bound());
	require_invalid(std::move(wrong_numerator));

	auto wrong_power = adaptive_candidate();
	auto const powered_witness = *wrong_power.witness;
	wrong_power.witness = polynomial::SupNormWitness<Real>::dyadic_boundary(
			polynomial::DyadicAngleProvenance{-1, 5, 7}, powered_witness.point(),
			powered_witness.display_point(), powered_witness.magnitude_lower_bound());
	require_invalid(std::move(wrong_power));

	auto narrow_point = adaptive_candidate();
	auto const narrow_witness = *narrow_point.witness;
	auto const display = narrow_witness.display_point();
	narrow_point.witness = polynomial::SupNormWitness<Real>::dyadic_boundary(
			polynomial::DyadicAngleProvenance{-1, 4, 7},
			polynomial::ComplexRectangle<Real>{Interval::point(display.real()),
			                                   Interval::point(display.imag())},
			display, narrow_witness.magnitude_lower_bound());
	require_invalid(std::move(narrow_point));

	auto changed_lineage = adaptive_candidate();
	auto const lineage_witness = *changed_lineage.witness;
	changed_lineage.witness = polynomial::SupNormWitness<Real>::dyadic_boundary(
			polynomial::DyadicAngleProvenance{-1, 4, 99}, lineage_witness.point(),
			lineage_witness.display_point(), lineage_witness.magnitude_lower_bound());
	require_invalid(std::move(changed_lineage));

	auto changed_work = adaptive_candidate();
	changed_work.work = polynomial::SupNormWork{
			{.total_work_units = changed_work.work.total_work_units() + 1,
			 .adaptive_work_units = changed_work.work.adaptive_work_units() + 1,
			 .coefficient_scans = changed_work.work.coefficient_scans() + 1,
			 .adaptive_coefficient_scans =
			     changed_work.work.adaptive_coefficient_scans() + 1,
			 .point_evaluations = changed_work.work.point_evaluations(),
			 .adaptive_point_evaluations =
			     changed_work.work.adaptive_point_evaluations(),
			 .fft_twiddles = changed_work.work.fft_twiddles(),
			 .fft_butterflies = changed_work.work.fft_butterflies(),
			 .arcs_constructed = changed_work.work.arcs_constructed(),
			 .arcs_evaluated = changed_work.work.arcs_evaluated(),
			 .initial_grid_size = changed_work.work.initial_grid_size(),
			 .final_grid_size = changed_work.work.final_grid_size(),
			 .largest_grid_size = changed_work.work.largest_grid_size(),
			 .current_live_arcs = changed_work.work.current_live_arcs(),
			 .peak_live_arcs = changed_work.work.peak_live_arcs()}};
	require_invalid(std::move(changed_work));

	auto changed_current_live = adaptive_candidate();
	REQUIRE(changed_current_live.work.current_live_arcs() > 0);
	changed_current_live.work =
			with_live_counts(changed_current_live.work,
			                 changed_current_live.work.current_live_arcs() - 1,
			                 changed_current_live.work.peak_live_arcs());
	require_invalid(std::move(changed_current_live));

	auto changed_peak_live = adaptive_candidate();
	changed_peak_live.work = with_live_counts(
			changed_peak_live.work, changed_peak_live.work.current_live_arcs(),
			changed_peak_live.work.peak_live_arcs() + 1);
	require_invalid(std::move(changed_peak_live));

	auto changed_memory = adaptive_candidate();
	changed_memory.memory = polynomial::SupNormMemoryEvidence{
			{.source_coefficient_payload_bytes =
			     changed_memory.memory.source_coefficient_payload_bytes(),
			 .logical_workspace_peak_bytes =
			     changed_memory.memory.logical_workspace_peak_bytes() + 1,
			 .prepared_coefficient_bytes =
			     changed_memory.memory.prepared_coefficient_bytes(),
			 .fft_buffer_bytes = changed_memory.memory.fft_buffer_bytes(),
			 .fft_scratch_bytes = changed_memory.memory.fft_scratch_bytes(),
			 .twiddle_table_bytes = changed_memory.memory.twiddle_table_bytes(),
			 .arc_pool_bytes = changed_memory.memory.arc_pool_bytes(),
			 .heap_id_bytes = changed_memory.memory.heap_id_bytes(),
			 .pending_child_bytes = changed_memory.memory.pending_child_bytes()}};
	require_invalid(std::move(changed_memory));

	auto inconsistent_capacity = adaptive_candidate();
	REQUIRE(inconsistent_capacity.adaptive_certificate);
	REQUIRE(inconsistent_capacity.adaptive_certificate->committed_snapshot());
	auto inconsistent_action =
			*inconsistent_capacity.adaptive_certificate->committed_snapshot();
	auto inconsistent_report =
			inconsistent_capacity.adaptive_certificate->snapshot();
	++inconsistent_action.arc_pool_capacity;
	++inconsistent_action.heap_capacity;
	++inconsistent_report.arc_pool_capacity;
	++inconsistent_report.heap_capacity;
	inconsistent_capacity.adaptive_certificate =
			adaptive::AdaptiveEvidenceCertificate::initial(inconsistent_action)
					.with_reported_snapshot(inconsistent_report);
	require_invalid(std::move(inconsistent_capacity));

	auto inconsistent_initial_topology = adaptive_candidate();
	auto inconsistent_topology_action =
			*inconsistent_initial_topology.adaptive_certificate->committed_snapshot();
	auto inconsistent_topology_report =
			inconsistent_initial_topology.adaptive_certificate->snapshot();
	inconsistent_topology_action.work.final_grid_size *= 2;
	inconsistent_topology_action.work.largest_grid_size *= 2;
	inconsistent_topology_report.work.final_grid_size *= 2;
	inconsistent_topology_report.work.largest_grid_size *= 2;
	inconsistent_initial_topology.work =
			polynomial::SupNormWork{inconsistent_topology_report.work};
	inconsistent_initial_topology.adaptive_certificate =
			adaptive::AdaptiveEvidenceCertificate::initial(
					inconsistent_topology_action)
					.with_reported_snapshot(inconsistent_topology_report);
	require_invalid(std::move(inconsistent_initial_topology));

	auto inconsistent_initial_memory = adaptive_candidate();
	auto inconsistent_memory_action =
			*inconsistent_initial_memory.adaptive_certificate->committed_snapshot();
	auto inconsistent_memory_report =
			inconsistent_initial_memory.adaptive_certificate->snapshot();
	inconsistent_memory_action.memory.prepared_coefficient_bytes = 0;
	inconsistent_memory_report.memory.prepared_coefficient_bytes = 0;
	inconsistent_initial_memory.memory =
			polynomial::SupNormMemoryEvidence{inconsistent_memory_report.memory};
	inconsistent_initial_memory.adaptive_certificate =
			adaptive::AdaptiveEvidenceCertificate::initial(inconsistent_memory_action)
					.with_reported_snapshot(inconsistent_memory_report);
	require_invalid(std::move(inconsistent_initial_memory));

	auto missing_certificate = adaptive_candidate();
	missing_certificate.adaptive_certificate.reset();
	require_invalid(std::move(missing_certificate));

	auto noncanonical_initial_grid = adaptive_candidate();
	auto oversized_initial = adaptive::make_initial_evidence<Real>(
			2, 32, 2 * sizeof(std::complex<Real>));
	REQUIRE(oversized_initial.has_value());
	auto oversized_snapshot = oversized_initial->certificate().snapshot();
	oversized_snapshot.work.total_work_units += 3;
	oversized_snapshot.work.interval_operations += 3;
	noncanonical_initial_grid.work =
			polynomial::SupNormWork{oversized_snapshot.work};
	noncanonical_initial_grid.memory = oversized_initial->memory();
	noncanonical_initial_grid.adaptive_certificate =
			oversized_initial->certificate().with_reported_snapshot(
					oversized_snapshot);
	require_invalid(std::move(noncanonical_initial_grid));

	auto rejected = adaptive_candidate();
	auto rejected_options = polynomial::SupNormOptions<Real>{};
	rejected_options.maximum_grid_size = 16;
	rejected_options.maximum_arc_count = 16;
	rejected_options.maximum_workspace_bytes =
			std::numeric_limits<std::size_t>::max();
	auto rejected_config =
			polynomial::SupNormConfig<Real>::create(rejected_options);
	REQUIRE(rejected_config.has_value());
	auto initial = adaptive::make_initial_evidence<Real>(
			2, 16, 2 * sizeof(std::complex<Real>));
	REQUIRE(initial.has_value());
	constexpr auto batch_size = std::size_t{3};
	auto sealed_rejection = adaptive::seal_rejected_direct_transition(
			*initial, batch_size, *rejected_config);
	REQUIRE(sealed_rejection.has_value());
	rejected.upper_bound = 2.0;
	rejected.config = *rejected_config;
	rejected.termination = polynomial::SupNormTermination::MemoryLimit;
	rejected.work = sealed_rejection->retained_work();
	rejected.memory = sealed_rejection->retained_memory();
	rejected.resource_evidence = sealed_rejection->resource_evidence();
	rejected.adaptive_certificate = sealed_rejection->certificate();
	rejected.gap_certificate = *polynomial::SupNormGapCertificate<Real>::create(
			rejected.lower_bound, rejected.upper_bound, rejected.config);
	REQUIRE(rejected.resource_evidence);
	CHECK(rejected.resource_evidence->kind() ==
	      polynomial::SupNormResourceKind::LiveArcs);
	CHECK(rejected.resource_evidence->required_next_lower_bound() == 22);
	REQUIRE(rejected.resource_evidence->required_next_upper_bound());
	CHECK(*rejected.resource_evidence->required_next_upper_bound() == 22);
	CHECK(sealed_rejection->prospective_committed_work().arc_refinements() == 3);
	CHECK(sealed_rejection->prospective_committed_work().current_live_arcs() ==
	      19);
	CHECK(sealed_rejection->prospective_committed_work().peak_live_arcs() == 22);
	CHECK(sealed_rejection->prospective_committed_work()
	          .native_recurrence_steps() == 12);
	CHECK(sealed_rejection->prospective_committed_work().point_evaluations() ==
	      22);
	CHECK(sealed_rejection->prospective_committed_work().arcs_constructed() ==
	      22);
	CHECK(sealed_rejection->prospective_committed_work().arcs_evaluated() == 22);
	CHECK(sealed_rejection->prospective_committed_work().adaptive_work_units() ==
	      initial->work().adaptive_work_units() + (3 * ((4 * 2) + 3)));
	CHECK(validate(rejected).has_value());

	auto uncharged_rejection = rejected;
	REQUIRE(sealed_rejection->certificate().prospective_snapshot());
	uncharged_rejection.adaptive_certificate =
			adaptive::AdaptiveEvidenceCertificate::rejected_transition(
					adaptive::AdaptiveTransitionAction::DirectBatch,
					initial->certificate().snapshot(), initial->certificate().snapshot(),
					*sealed_rejection->certificate().prospective_snapshot());
	require_invalid(std::move(uncharged_rejection));

	auto mismatched_requirements = rejected;
	auto const& valid_resource = *rejected.resource_evidence;
	REQUIRE(valid_resource.workspace_peak_bytes_requirement());
	REQUIRE(valid_resource.live_arcs_requirement());
	REQUIRE(valid_resource.refinement_count_requirement());
	REQUIRE(valid_resource.adaptive_work_requirement());
	auto altered_requirements = ResourceSelector::Requirements{
			.workspace_peak_bytes =
					*valid_resource.workspace_peak_bytes_requirement(),
			.live_arcs = *valid_resource.live_arcs_requirement(),
			.grid_size = std::nullopt,
			.refinement_count = *valid_resource.refinement_count_requirement(),
			.adaptive_work = polynomial::SupNormResourceRequirement::exact(
					valid_resource.adaptive_work_requirement()->lower_bound() + 1)};
	mismatched_requirements.resource_evidence =
			require_resource(ResourceSelector::select(
					altered_requirements, current_resources(mismatched_requirements),
					mismatched_requirements.config));
	require_invalid(std::move(mismatched_requirements));

	auto relabelled_committed = rejected;
	relabelled_committed.work = sealed_rejection->prospective_committed_work();
	relabelled_committed.memory =
			sealed_rejection->prospective_committed_memory();
	auto permissive_options = polynomial::SupNormOptions<Real>{};
	permissive_options.absolute_tolerance = 2.0;
	permissive_options.maximum_grid_size =
			relabelled_committed.work.final_grid_size();
	permissive_options.maximum_arc_count =
			relabelled_committed.work.peak_live_arcs();
	permissive_options.maximum_refinements =
			relabelled_committed.work.arc_refinements();
	permissive_options.maximum_adaptive_work =
			relabelled_committed.work.adaptive_work_units();
	permissive_options.maximum_workspace_bytes =
			relabelled_committed.memory.logical_workspace_peak_bytes();
	auto permissive_config =
			polynomial::SupNormConfig<Real>::create(permissive_options);
	REQUIRE(permissive_config.has_value());
	relabelled_committed.config = *permissive_config;
	relabelled_committed.termination =
			polynomial::SupNormTermination::CertifiedTolerance;
	relabelled_committed.resource_evidence.reset();
	relabelled_committed.gap_certificate =
			*polynomial::SupNormGapCertificate<Real>::create(
					relabelled_committed.lower_bound, relabelled_committed.upper_bound,
					relabelled_committed.config);
	require_invalid(std::move(relabelled_committed));
}

TEST_CASE(
		"Memory evidence rejects materialized coordinate tables and hidden "
		"pool capacity",
		"[unit][supnorm][disc][certified][adaptive][state][memory][red]") {
	using InitialCells = typename decltype(adaptive::initial_dyadic_cells(
			std::size_t{16}))::value_type;
	static_assert(std::ranges::view<InitialCells>);
	static_assert(std::ranges::random_access_range<InitialCells>);
	static_assert(std::ranges::sized_range<InitialCells>);
	CHECK_FALSE(MaterializedResizableRange<InitialCells>);

	auto evidence = adaptive::make_initial_evidence<Real>(
			2, 16, 2 * sizeof(std::complex<Real>));
	REQUIRE(evidence.has_value());

	auto cover_with_hidden_slots = std::vector<int>{};
	cover_with_hidden_slots.reserve(32);
	cover_with_hidden_slots.resize(16);
	auto exact_heap = std::vector<std::size_t>(16);
	std::iota(exact_heap.begin(), exact_heap.end(), std::size_t{});
	auto hidden_pool = adaptive::CommittedCover<int>::create(
			std::move(cover_with_hidden_slots), std::move(exact_heap), std::nullopt,
			evidence->ledger_snapshot());
	CHECK_FALSE(hidden_pool.has_value());
	if (!hidden_pool) {
		CHECK(hidden_pool.error() == adaptive::Failure::InvalidSupport);
	}

	auto exact_cover = std::vector<int>(16);
	auto heap_with_hidden_slots = std::vector<std::size_t>{};
	heap_with_hidden_slots.reserve(32);
	heap_with_hidden_slots.resize(16);
	std::iota(heap_with_hidden_slots.begin(), heap_with_hidden_slots.end(),
	          std::size_t{});
	auto hidden_heap = adaptive::CommittedCover<int>::create(
			std::move(exact_cover), std::move(heap_with_hidden_slots), std::nullopt,
			evidence->ledger_snapshot());
	CHECK_FALSE(hidden_heap.has_value());
	if (!hidden_heap) {
		CHECK(hidden_heap.error() == adaptive::Failure::InvalidSupport);
	}
}
#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_PROVENANCE_TESTS)
template <typename Cover>
concept ExposesMutableIndexedCoverStorage =
		requires(Cover& cover, adaptive::Arc<Real> arc, std::size_t id) {
			cover.arcs()[0] = std::move(arc);
			cover.heap_order()[0] = id;
		};

TEST_CASE("Production adaptive commits require sealed indexed-cover provenance",
          "[unit][supnorm][disc][certified][adaptive][state][heap-seal]") {
	using IndexedCover = adaptive_engine::IndexedCover<Real>;
	using ArcBuffer = typename IndexedCover::ArcBuffer;
	using IdBuffer = typename IndexedCover::IdBuffer;
	static_assert(!ExposesMutableIndexedCoverStorage<IndexedCover>);
	static_assert(!std::constructible_from<IndexedCover, ArcBuffer, IdBuffer>);

	auto make_buffers = [] {
		auto cells = adaptive::initial_dyadic_cells(4);
		REQUIRE(cells.has_value());
		auto arcs = ArcBuffer::create(4);
		auto heap = IdBuffer::create(4);
		REQUIRE(arcs.has_value());
		REQUIRE(heap.has_value());
		for (auto index = std::size_t{}; index < 4; ++index) {
			auto inserted = arcs->emplace_back(adaptive::Arc<Real>{
					.cell = (*cells)[index],
					.upper = Interval::point(static_cast<Real>(4 - index)),
					.sample_lower = static_cast<Real>(index),
					.sample_upper = static_cast<Real>(index)});
			REQUIRE(inserted.has_value());
			inserted = heap->emplace_back(index);
			REQUIRE(inserted.has_value());
		}
		return std::pair{std::move(*arcs), std::move(*heap)};
	};

	SECTION("construction rejects a non-permutation before sealing") {
		auto [arcs, heap] = make_buffers();
		heap[2] = 1;
		auto invalid = IndexedCover::create(std::move(arcs), std::move(heap));
		REQUIRE_FALSE(invalid.has_value());
		CHECK(invalid.error() == polynomial::SupNormFailure::InvalidEnclosure);
	}
	SECTION("construction range-checks every ID before dereferencing it") {
		auto [arcs, heap] = make_buffers();
		heap[2] = 4;
		auto invalid = IndexedCover::create(std::move(arcs), std::move(heap));
		REQUIRE_FALSE(invalid.has_value());
		CHECK(invalid.error() == polynomial::SupNormFailure::InvalidEnclosure);
	}

	SECTION("direct-batch provenance binds parents and staged child ordinals") {
		auto [arcs, heap] = make_buffers();
		auto indexed = IndexedCover::create(std::move(arcs), std::move(heap));
		REQUIRE(indexed.has_value());

		auto retained = adaptive::AdaptiveLedgerSnapshot{};
		retained.work.arcs_constructed = 4;
		retained.work.current_live_arcs = 4;
		retained.current_live_arcs = 4;
		retained.arc_pool_capacity = 4;
		retained.heap_capacity = 4;
		auto committed = retained;
		committed.work.current_live_arcs = 6;
		committed.current_live_arcs = 6;
		committed.arc_pool_capacity = 6;
		committed.heap_capacity = 6;

		auto parent_ids = std::array<std::size_t, 2>{0, 1};
		auto staged = std::array<adaptive::PendingChild<Real>, 4>{};
		for (auto ordinal = std::size_t{}; ordinal < parent_ids.size(); ++ordinal) {
			auto const parent_id = parent_ids[ordinal];
			auto children = adaptive::split_dyadic_cell(
					indexed->arcs()[parent_id].cell,
					std::array<std::uint64_t, 2>{4 + (2 * ordinal), 5 + (2 * ordinal)});
			REQUIRE(children.has_value());
			for (auto child = std::size_t{}; child < 2; ++child) {
				staged[(2 * ordinal) + child] = adaptive::PendingChild<Real>{
						.arc = adaptive::Arc<Real>{.cell = (*children)[child]},
						.parent_id = parent_id,
						.ordinal = child};
			}
		}
		CHECK(indexed->valid_direct_batch(parent_ids, staged, retained, committed));
		for (auto position = std::size_t{}; position < indexed->heap_order().size();
		     ++position) {
			auto const id = indexed->heap_order()[position];
			CHECK(indexed->arcs()[id].heap_position == position);
			if (position != 0) {
				CHECK_FALSE(indexed->higher_priority_id(
						id, indexed->heap_order()[(position - 1) / 2]));
			}
		}

		auto duplicate = std::array<std::size_t, 2>{0, 0};
		auto duplicate_staged = staged;
		duplicate_staged[2].parent_id = 0;
		duplicate_staged[3].parent_id = 0;
		CHECK_FALSE(indexed->valid_direct_batch(duplicate, duplicate_staged,
		                                        retained, committed));
		auto out_of_range = std::array<std::size_t, 2>{0, 4};
		auto out_of_range_staged = staged;
		out_of_range_staged[2].parent_id = 4;
		out_of_range_staged[3].parent_id = 4;
		CHECK_FALSE(indexed->valid_direct_batch(out_of_range, out_of_range_staged,
		                                        retained, committed));
		auto out_of_order = std::array<std::size_t, 2>{1, 0};
		auto out_of_order_staged =
				std::array{staged[2], staged[3], staged[0], staged[1]};
		CHECK_FALSE(indexed->valid_direct_batch(out_of_order, out_of_order_staged,
		                                        retained, committed));

		auto wrong_parent = staged;
		wrong_parent[2].parent_id = 0;
		CHECK_FALSE(indexed->valid_direct_batch(parent_ids, wrong_parent, retained,
		                                        committed));
		auto wrong_ordinal = staged;
		wrong_ordinal[3].ordinal = 0;
		CHECK_FALSE(indexed->valid_direct_batch(parent_ids, wrong_ordinal, retained,
		                                        committed));
	}
}

TEST_CASE("Sealed indexed-cover commits preserve heap provenance",
          "[unit][supnorm][disc][certified][adaptive][state][heap-seal]") {
	using Cover = adaptive_engine::Cover<Real>;
	using PendingGrowth = adaptive_engine::PendingIndexedGrowth<Real>;
	using Rectangle = polynomial::ComplexRectangle<Real>;
	using CoefficientBuffer = typename Cover::CoefficientBuffer;
	using ArcBuffer = typename Cover::ArcBuffer;
	using IdBuffer = typename Cover::IdBuffer;
	auto const zero = Rectangle{Interval::point(0.0), Interval::point(0.0)};

	auto make_cover = [&](std::size_t size) -> Cover {
		auto cells = adaptive::initial_dyadic_cells(size);
		REQUIRE(cells.has_value());
		auto coefficients = CoefficientBuffer::create(1);
		auto arcs = ArcBuffer::create(size);
		auto heap = IdBuffer::create(size);
		REQUIRE(coefficients.has_value());
		REQUIRE(arcs.has_value());
		REQUIRE(heap.has_value());
		REQUIRE(coefficients->emplace_back(zero).has_value());
		for (auto index = std::size_t{}; index < size; ++index) {
			auto const priority = static_cast<Real>(size - index);
			REQUIRE(arcs->emplace_back(
											adaptive::Arc<Real>{.cell = (*cells)[index],
											                    .value = zero,
											                    .derivative = zero,
											                    .upper = Interval::point(priority),
											                    .sample_lower = priority,
											                    .sample_upper = priority})
			            .has_value());
			REQUIRE(heap->emplace_back(index).has_value());
		}
		auto const historical = (*arcs)[0];
		auto result = Cover::create(
				std::move(*coefficients), std::move(*arcs), std::move(*heap),
				historical, historical.sample_lower, historical.upper.upper_unchecked(),
				std::nullopt, adaptive::UpperEvidenceSource::Taylor, 1);
		REQUIRE(result.has_value());
		return std::move(*result);
	};

	auto initial_snapshot = [](std::size_t size) {
		auto result = adaptive::AdaptiveLedgerSnapshot{};
		result.retained_coefficient_count = 1;
		result.current_live_arcs = size;
		result.arc_pool_capacity = size;
		result.heap_capacity = size;
		result.work.arcs_constructed = size;
		result.work.current_live_arcs = size;
		result.work.peak_live_arcs = size;
		result.work.initial_grid_size = size;
		result.work.final_grid_size = size;
		result.work.largest_grid_size = size;
		return result;
	};

	auto staged_children = [&](Cover const& cover,
	                           std::span<std::size_t const> parent_ids,
	                           adaptive::AdaptiveLedgerSnapshot const& retained) {
		auto result = std::vector<adaptive::PendingChild<Real>>{};
		result.reserve(2 * parent_ids.size());
		for (auto ordinal = std::size_t{}; ordinal < parent_ids.size(); ++ordinal) {
			auto const parent_id = parent_ids[ordinal];
			auto children = adaptive::split_dyadic_cell(
					cover.arcs()[parent_id].cell,
					std::array<std::uint64_t, 2>{
							static_cast<std::uint64_t>(retained.work.arcs_constructed +
							                           (2 * ordinal)),
							static_cast<std::uint64_t>(retained.work.arcs_constructed +
							                           (2 * ordinal) + 1)});
			REQUIRE(children.has_value());
			for (auto child = std::size_t{}; child < 2; ++child) {
				auto const priority = cover.arcs()[parent_id].upper.upper_unchecked() -
				                      (static_cast<Real>(child + 1) / 8.0);
				result.push_back(adaptive::PendingChild<Real>{
						.arc = adaptive::Arc<Real>{.cell = (*children)[child],
						                           .value = zero,
						                           .derivative = zero,
						                           .upper = Interval::point(priority),
						                           .sample_lower = priority,
						                           .sample_upper = priority},
						.parent_id = parent_id,
						.ordinal = child});
			}
		}
		return result;
	};

	auto check_heap = [](Cover const& cover) {
		REQUIRE(cover.arcs().size() == cover.heap_order().size());
		auto ids = std::vector<std::size_t>{cover.heap_order().begin(),
		                                    cover.heap_order().end()};
		std::ranges::sort(ids);
		for (auto index = std::size_t{}; index < ids.size(); ++index) {
			CHECK(ids[index] == index);
		}
		for (auto position = std::size_t{}; position < cover.heap_order().size();
		     ++position) {
			auto const id = cover.heap_order()[position];
			CHECK(cover.arcs()[id].heap_position == position);
			if (position != 0) {
				CHECK_FALSE(cover.higher_priority_id(
						id, cover.heap_order()[(position - 1) / 2]));
			}
		}
	};

	SECTION("multi-parent growth and subsequent no-growth commits stay sealed") {
		auto cover = make_cover(8);
		auto retained = initial_snapshot(8);
		auto const parent_ids = std::array<std::size_t, 2>{0, 1};
		auto staged = staged_children(cover, parent_ids, retained);
		auto timeline = adaptive::MemoryTimeline<Real>{1, 8, 0, 8, 8};
		auto projection = adaptive::project_direct_memory(timeline, 2);
		REQUIRE(projection.has_value());
		REQUIRE(projection->grows_storage());
		auto committed = adaptive_engine::direct_prospective(retained, *projection,
		                                                     parent_ids.size(), 0);
		REQUIRE(committed.has_value());
		auto growth = cover.prepare_growth(projection->pool_capacity(),
		                                   projection->heap_capacity());
		auto stale_growth = cover.prepare_growth(projection->pool_capacity(),
		                                         projection->heap_capacity());
		REQUIRE(growth.has_value());
		REQUIRE(stale_growth.has_value());
		auto pending = std::optional<PendingGrowth>{std::move(*growth)};
		auto stale_pending = std::optional<PendingGrowth>{std::move(*stale_growth)};
		auto certificate = adaptive_engine::CoverCommitter::direct_batch(
				cover, parent_ids, std::span{staged}, pending, retained, *committed);
		REQUIRE(certificate.has_value());
		CHECK(certificate->action() ==
		      adaptive::AdaptiveTransitionAction::DirectBatch);
		CHECK(certificate->snapshot() == *committed);
		CHECK(cover.arcs().size() == 10);
		CHECK(cover.arc_capacity() == 12);
		CHECK(cover.heap_capacity() == 12);
		check_heap(cover);

		retained = *committed;
		auto const next_parent_ids =
				std::array<std::size_t, 1>{cover.heap_order().front()};
		auto next_staged = staged_children(cover, next_parent_ids, retained);
		timeline = adaptive::MemoryTimeline<Real>{
				1, 10, retained.historical_peak_bytes, 12, 12};
		projection = adaptive::project_direct_memory(timeline, 1);
		REQUIRE(projection.has_value());
		REQUIRE_FALSE(projection->grows_storage());
		committed = adaptive_engine::direct_prospective(retained, *projection,
		                                                next_parent_ids.size(), 0);
		REQUIRE(committed.has_value());
		auto stale_rejection = adaptive_engine::CoverCommitter::direct_batch(
				cover, next_parent_ids, std::span{next_staged}, stale_pending, retained,
				*committed);
		REQUIRE_FALSE(stale_rejection.has_value());
		CHECK(stale_rejection.error() ==
		      polynomial::SupNormFailure::InvalidEnclosure);
		CHECK(cover.arcs().size() == 10);
		CHECK(cover.arc_capacity() == 12);
		check_heap(cover);
		auto no_growth = std::optional<PendingGrowth>{};
		certificate = adaptive_engine::CoverCommitter::direct_batch(
				cover, next_parent_ids, std::span{next_staged}, no_growth, retained,
				*committed);
		REQUIRE(certificate.has_value());
		CHECK(cover.arcs().size() == 11);
		CHECK(cover.arc_capacity() == 12);
		CHECK(cover.heap_capacity() == 12);
		check_heap(cover);
	}

	SECTION("foreign and stale growth transactions are rejected atomically") {
		auto cover = make_cover(8);
		auto foreign = make_cover(8);
		auto retained = initial_snapshot(8);
		auto const parent_ids = std::array<std::size_t, 2>{0, 1};
		auto staged = staged_children(cover, parent_ids, retained);
		auto timeline = adaptive::MemoryTimeline<Real>{1, 8, 0, 8, 8};
		auto projection = adaptive::project_direct_memory(timeline, 2);
		REQUIRE(projection.has_value());
		auto committed = adaptive_engine::direct_prospective(retained, *projection,
		                                                     parent_ids.size(), 0);
		REQUIRE(committed.has_value());
		auto foreign_growth = foreign.prepare_growth(projection->pool_capacity(),
		                                             projection->heap_capacity());
		REQUIRE(foreign_growth.has_value());
		auto pending = std::optional<PendingGrowth>{std::move(*foreign_growth)};
		auto const cells_before = [&] {
			auto cells = std::vector<adaptive::DyadicCell>{};
			for (auto const& arc : cover.arcs()) {
				cells.push_back(arc.cell);
			}
			return cells;
		}();
		auto const heap_before = std::vector<std::size_t>{
				cover.heap_order().begin(), cover.heap_order().end()};
		auto rejected = adaptive_engine::CoverCommitter::direct_batch(
				cover, parent_ids, std::span{staged}, pending, retained, *committed);
		REQUIRE_FALSE(rejected.has_value());
		CHECK(rejected.error() == polynomial::SupNormFailure::InvalidEnclosure);
		CHECK(std::ranges::equal(
				cover.arcs() | std::views::transform(&adaptive::Arc<Real>::cell),
				cells_before));
		CHECK(std::ranges::equal(cover.heap_order(), heap_before));

		auto source = make_cover(8);
		auto stale_growth = source.prepare_growth(projection->pool_capacity(),
		                                          projection->heap_capacity());
		REQUIRE(stale_growth.has_value());
		auto relocated = std::move(source);
		auto relocated_staged = staged_children(relocated, parent_ids, retained);
		pending = std::optional<PendingGrowth>{std::move(*stale_growth)};
		rejected = adaptive_engine::CoverCommitter::direct_batch(
				relocated, parent_ids, std::span{relocated_staged}, pending, retained,
				*committed);
		REQUIRE_FALSE(rejected.has_value());
		CHECK(rejected.error() == polynomial::SupNormFailure::InvalidEnclosure);
		CHECK(relocated.arcs().size() == 8);
		check_heap(relocated);
	}

	SECTION("uniform rebuild accepts only a separately sealed replacement") {
		auto cover = make_cover(8);
		auto replacement = make_cover(16);
		auto retained = initial_snapshot(8);
		auto timeline = adaptive::MemoryTimeline<Real>{1, 8, 0, 8, 8};
		auto projection = adaptive::project_uniform_rebuild_memory(timeline, 16);
		REQUIRE(projection.has_value());
		auto committed =
				adaptive_engine::rebuild_prospective(retained, 16, *projection);
		REQUIRE(committed.has_value());
		auto inconsistent_retained = retained;
		inconsistent_retained.work.current_live_arcs = 7;
		auto rejected = adaptive_engine::CoverCommitter::uniform_rebuild(
				cover, std::move(replacement), inconsistent_retained, *committed);
		REQUIRE_FALSE(rejected.has_value());
		CHECK(rejected.error() == polynomial::SupNormFailure::InvalidEnclosure);
		auto certificate = adaptive_engine::CoverCommitter::uniform_rebuild(
				cover, std::move(replacement), retained, *committed);
		REQUIRE(certificate.has_value());
		CHECK(certificate->action() ==
		      adaptive::AdaptiveTransitionAction::UniformRebuild);
		CHECK(certificate->snapshot() == *committed);
		CHECK(cover.arcs().size() == 16);
		CHECK(cover.arc_capacity() == 16);
		CHECK(cover.heap_capacity() == 16);
		check_heap(cover);
	}
}
#endif

#if defined(QSP_DISC_NORM_GENERAL_COVER_EVIDENCE_TESTS) ||   \
		defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS) || \
		defined(QSP_DISC_NORM_TRANSITION_FINALIZATION_INPUT_TESTS)
namespace {

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS)
constexpr auto general_source_count = std::size_t{3};
constexpr auto general_active_count = std::size_t{2};
#endif
constexpr auto general_initial_grid = std::size_t{8};

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS) || \
		defined(QSP_DISC_NORM_TRANSITION_FINALIZATION_INPUT_TESTS)
auto general_cover_config() -> polynomial::SupNormConfig<Real> {
	auto options = polynomial::SupNormOptions<Real>{};
	options.absolute_tolerance = Real{};
	options.relative_tolerance = Real{};
	options.minimum_grid_size = general_initial_grid;
	options.maximum_grid_size =
			std::bit_floor(std::numeric_limits<std::size_t>::max());
	options.maximum_arc_count = std::numeric_limits<std::size_t>::max();
	options.maximum_refinements = std::numeric_limits<std::size_t>::max();
	options.maximum_adaptive_work = std::numeric_limits<std::size_t>::max();
	options.maximum_workspace_bytes = std::numeric_limits<std::size_t>::max();
	auto config = polynomial::SupNormConfig<Real>::create(options);
	REQUIRE(config.has_value());
	return *config;
}
#endif

auto general_source_polynomial() -> polynomial::Chebyshev<std::complex<Real>> {
	using Complex = std::complex<Real>;
	return polynomial::Chebyshev<Complex>{
			{Complex{1.0, 0.0}, Complex{0.5, -0.25}, Complex{}}};
}

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS)
auto general_cover_fingerprint(
		general::TrimmedWorkingPolynomial<Real> const& working)
		-> general::GeneralFingerprint<Real> {
	using Rectangle = polynomial::ComplexRectangle<Real>;
	auto const source = polynomial::CoefficientSupport{0, 1, 2};
	return {{0.25, -0.5},
	        1.25,
	        general_cover_config(),
	        polynomial::SupNormSupportEvidence<Real>{
							polynomial::Basis::Chebyshev, working.working_basis(),
							polynomial::BasisParams<Real>{}, polynomial::ExponentRange{0, 2},
							source, working.converted_support(), working.retained_support()},
	        polynomial::SupNormTailEvidence<Real>{
							polynomial::CoefficientTailPolicy::ExactZero, Real{}, true,
							working.discarded_coefficient_count(),
							working.discarded_l1_upper_bound(),
							working.disc_weighted_upper_bound()},
	        general_source_count,
	        general_source_count,
	        working.coefficients().size(),
	        general::GeneralPreparationScope::ConversionAndTrim,
	        general_source_count * sizeof(std::complex<Real>),
	        general_source_count * sizeof(Rectangle),
	        12 * sizeof(Rectangle)};
}

auto general_prepared_snapshot() -> general::GeneralLedgerSnapshot {
	using Rectangle = polynomial::ComplexRectangle<Real>;
	auto const historical = 12 * sizeof(Rectangle);
	return {.memory = {.source_coefficient_payload_bytes =
	                       general_source_count * sizeof(std::complex<Real>),
	                   .logical_workspace_peak_bytes = historical,
	                   .prepared_coefficient_bytes = historical,
	                   .transition_index_bytes = general_source_count},
	        .stage = general::GeneralStage::PreparedOnly,
	        .working_storage_bytes = general_active_count * sizeof(Rectangle),
	        .historical_peak_bytes = historical};
}

template <polynomial::Basis B>
auto make_general_trimmed(
		polynomial::Polynomial<std::complex<Real>, B> const& source,
		polynomial::CoefficientTailPolicy policy =
				polynomial::CoefficientTailPolicy::ExactZero,
		Real threshold = Real{}) -> general::TrimmedWorkingPolynomial<Real> {
	auto converted = general::outward_convert_to_working(source);
	REQUIRE(converted.has_value());
	auto classified = general::classify_working_coefficients(
			std::move(*converted), policy, threshold);
	REQUIRE(classified.has_value());
	auto trimmed = general::execute_trim_working_coefficients(
			std::move(*classified), std::complex<Real>{0.25, -0.5}, Real{1.25});
	REQUIRE(trimmed.has_value());
	return std::move(*trimmed);
}

auto general_trimmed_working() -> general::TrimmedWorkingPolynomial<Real> {
	auto const source = general_source_polynomial();
	auto trimmed = make_general_trimmed(source);
	REQUIRE(trimmed.coefficients().size() == general_active_count);
	REQUIRE(trimmed.converted_support());
	REQUIRE(trimmed.retained_support());
	REQUIRE(trimmed.working_basis() == polynomial::Basis::Monomial);
	REQUIRE(trimmed.first_exponent() == 0);
	REQUIRE(trimmed.converted_support()->first_exponent() == 0);
	REQUIRE(trimmed.converted_support()->last_exponent() == 1);
	REQUIRE(trimmed.converted_support()->nonzero_count() == 2);
	REQUIRE(trimmed.retained_support()->first_exponent() == 0);
	REQUIRE(trimmed.retained_support()->last_exponent() == 1);
	REQUIRE(trimmed.retained_support()->nonzero_count() == 2);
	REQUIRE(trimmed.discarded_coefficient_count() == 1);
	REQUIRE(trimmed.discarded_l1_upper_bound() == Real{});
	REQUIRE(trimmed.disc_weighted_upper_bound() == Real{});
	return trimmed;
}

auto general_empty_trimmed_working()
		-> general::TrimmedWorkingPolynomial<Real> {
	using Complex = std::complex<Real>;
	return make_general_trimmed(
			polynomial::Chebyshev<Complex>{{Complex{}, Complex{}, Complex{}}});
}

auto general_basis_mismatch_working()
		-> general::TrimmedWorkingPolynomial<Real> {
	using Complex = std::complex<Real>;
	auto working = make_general_trimmed(polynomial::Laurent<Complex>{
			{Complex{1}, Complex{0.5, -0.25}, Complex{}}, 0});
	REQUIRE(working.working_basis() == polynomial::Basis::Laurent);
	REQUIRE(working.first_exponent() == 0);
	REQUIRE(working.coefficients().size() == general_active_count);
	return working;
}

auto general_first_exponent_mismatch_working()
		-> general::TrimmedWorkingPolynomial<Real> {
	using Complex = std::complex<Real>;
	auto working = make_general_trimmed(polynomial::Monomial<Complex>{
			{Complex{}, Complex{1}, Complex{0.5, -0.25}}});
	REQUIRE(working.working_basis() == polynomial::Basis::Monomial);
	REQUIRE(working.first_exponent() == 1);
	REQUIRE(working.coefficients().size() == general_active_count);
	return working;
}

auto general_k_support_mismatch_working()
		-> general::TrimmedWorkingPolynomial<Real> {
	using Complex = std::complex<Real>;
	auto working = make_general_trimmed(polynomial::Monomial<Complex>{
			{Complex{1}, Complex{}, Complex{0.5, -0.25}}});
	REQUIRE(working.first_exponent() == 0);
	REQUIRE(working.coefficients().size() == 3);
	REQUIRE(working.converted_support());
	REQUIRE(working.retained_support());
	REQUIRE(working.converted_support()->last_exponent() == 2);
	REQUIRE(working.converted_support()->nonzero_count() == 2);
	REQUIRE(working.retained_support()->last_exponent() == 2);
	REQUIRE(working.retained_support()->nonzero_count() == 2);
	REQUIRE(working.discarded_coefficient_count() == 1);
	return working;
}

auto general_tail_mismatch_working()
		-> general::TrimmedWorkingPolynomial<Real> {
	using Complex = std::complex<Real>;
	auto working = make_general_trimmed(polynomial::Chebyshev<Complex>{
			{Complex{1}, Complex{0.5, -0.25}, Complex{}, Complex{}}});
	REQUIRE(working.first_exponent() == 0);
	REQUIRE(working.coefficients().size() == general_active_count);
	REQUIRE(working.converted_support());
	REQUIRE(working.retained_support());
	REQUIRE(working.converted_support()->last_exponent() == 1);
	REQUIRE(working.retained_support()->last_exponent() == 1);
	REQUIRE(working.discarded_coefficient_count() == 2);
	REQUIRE(working.discarded_l1_upper_bound() == Real{});
	REQUIRE(working.disc_weighted_upper_bound() == Real{});
	return working;
}
#endif

#if defined(QSP_DISC_NORM_GENERAL_COVER_EVIDENCE_TESTS) || \
		defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS)
auto general_source_owner() -> std::shared_ptr<
		polynomial::detail::CertifiedDiscNormInputState<Real> const> {
	auto source = polynomial::detail::make_input_state<Real>(
			polynomial::detail::DiscNormPolynomialVariant<Real>{
					general_source_polynomial()},
			std::complex<Real>{0.25, -0.5}, Real{1.25});
	REQUIRE(source.has_value());
	return std::move(*source);
}

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS)
auto general_source_data(
		std::shared_ptr<
				polynomial::detail::CertifiedDiscNormInputState<Real> const> const&
				source) -> std::complex<Real> const* {
	return std::visit(
			[](auto const& value) { return value.coeffs_dense().data(); },
			source->polynomial);
}
#endif

auto general_source_metadata(
		std::shared_ptr<
				polynomial::detail::CertifiedDiscNormInputState<Real> const> const&
				source) -> polynomial::detail::DiscNormSourceMetadata<Real> {
	auto metadata =
			polynomial::detail::rescan_disc_norm_source(source->polynomial);
	REQUIRE(metadata.has_value());
	return *metadata;
}
#endif

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS) || \
		defined(QSP_DISC_NORM_TRANSITION_FINALIZATION_INPUT_TESTS)
auto general_inconsistent_prepared_problem_from(
		polynomial::detail::DiscNormPolynomialVariant<Real> source_polynomial,
		std::complex<Real> center,
		Real radius) -> general_engine::PreparedGeneralProblem<Real> {
	using Access = general_engine::GeneralCoverTestAccess<Real>;
	using Converted = general::ConvertedWorkingPolynomial<Real>;
	auto const config = general_cover_config();
	auto source_owner = polynomial::detail::make_input_state<Real>(
			std::move(source_polynomial), center, radius);
	REQUIRE(source_owner.has_value());
	auto source =
			polynomial::detail::rescan_disc_norm_source((*source_owner)->polynomial);
	REQUIRE(source.has_value());
	polynomial::detail::DiscNormWorkLedger baseline_ledger;
	auto baseline = general_engine::make_native_baseline(
			(*source_owner)->polynomial, *source, center, radius, config,
			&baseline_ledger);
	REQUIRE(baseline.has_value());
	REQUIRE(baseline->lower_bound >= Real{});
	REQUIRE(baseline->lower_bound <= baseline->upper_bound);

	auto conversion_fingerprint = general_engine::make_conversion_fingerprint(
			*source, center, radius, config);
	REQUIRE(conversion_fingerprint.has_value());
	auto conversion_plan =
			general::GeneralWorkingFactory<Real>::conversion_and_classification();
	auto conversion_ready = general::implementation::expected_general_transition(
			general::GeneralAction::PrepareWorking, *conversion_fingerprint,
			conversion_plan, baseline->snapshot);
	REQUIRE(conversion_ready.has_value());

	auto converted = std::visit(
			[](auto const& value) -> std::expected<Converted, general::Failure> {
				return general::outward_convert_to_working(value);
			},
			(*source_owner)->polynomial);
	REQUIRE(converted.has_value());
	auto classified = general::classify_working_coefficients(
			std::move(*converted), config.tail_policy(),
			config.coefficient_threshold());
	REQUIRE(classified.has_value());
	auto trim = general::trim_execution_plan(*classified, center, radius);
	REQUIRE(trim.has_value());
	auto planning_fingerprint = general_engine::make_trim_fingerprint(
			*source, center, radius, config, classified->working_basis(),
			classified->converted_support(), classified->retained_support(),
			classified->active_span(), general_engine::make_unapplied_tail(config));
	REQUIRE(planning_fingerprint.has_value());
	auto trim_plan = general::GeneralWorkingFactory<Real>::trim_execution(
			general::GeneralTrimExecutionPlan{
					.coefficient_scans = trim->coefficient_scans,
					.interval_operations = trim->interval_operations,
					.exact_geometry_proofs = trim->exact_geometry_proofs,
					.coefficient_peak_slots = trim->coefficient_peak_slots,
					.transition_index_bytes = trim->transition_index_bytes});
	auto prepared = general::implementation::expected_general_transition(
			general::GeneralAction::PrepareWorking, *planning_fingerprint, trim_plan,
			*conversion_ready);
	REQUIRE(prepared.has_value());
	auto working = general::execute_trim_working_coefficients(
			std::move(*classified), center, radius);
	REQUIRE(working.has_value());
	auto committed_fingerprint = general_engine::make_trim_fingerprint(
			*source, center, radius, config, working->working_basis(),
			working->converted_support(), working->retained_support(),
			working->coefficients().size(),
			polynomial::SupNormTailEvidence<Real>{
					config.tail_policy(), config.coefficient_threshold(), true,
					working->discarded_coefficient_count(),
					working->discarded_l1_upper_bound(),
					working->disc_weighted_upper_bound()});
	REQUIRE(committed_fingerprint.has_value());
	auto certificate = general::GeneralWorkingFactory<Real>::prepared_working(
			std::move(*committed_fingerprint), std::move(trim_plan),
			*conversion_ready, *prepared);
	REQUIRE(certificate.has_value());
	REQUIRE(certificate->committed_snapshot());
	REQUIRE_FALSE(certificate->finalized());
	auto geometry = general_engine::GeometryContext<Real>::create(center, radius);
	REQUIRE(geometry.has_value());
	return Access::prepared_problem(std::move(*source_owner), std::move(*working),
	                                std::move(*certificate), std::move(*baseline),
	                                std::move(*geometry));
}

auto general_inconsistent_prepared_problem()
		-> general_engine::PreparedGeneralProblem<Real> {
	using Access = general_engine::GeneralCoverTestAccess<Real>;
	auto problem = general_inconsistent_prepared_problem_from(
			polynomial::detail::DiscNormPolynomialVariant<Real>{
					general_source_polynomial()},
			{0.25, -0.5}, 1.25);
	REQUIRE(problem.native_lower_bound() > Real{});
	REQUIRE(problem.native_lower_bound() < problem.native_upper_bound());
	REQUIRE(Access::native_witness(problem).kind() ==
	        polynomial::SupNormWitnessKind::CenterPoint);
	return problem;
}
#endif

#if defined(QSP_DISC_NORM_GENERAL_COVER_EVIDENCE_TESTS)
template <typename Cover>
concept ExposesMutableGeneralCoverStorage =
		requires(Cover& cover, general_engine::Arc<Real> arc, std::size_t id) {
			cover.arcs()[0] = std::move(arc);
			cover.heap_order()[0] = id;
		};
#endif

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS)
template <typename Value>
concept ExposesStaticCreate = requires { &Value::create; };
#endif

#if defined(QSP_DISC_NORM_GENERAL_COVER_EVIDENCE_TESTS)
template <typename Baseline, typename Fingerprint, typename Gap>
concept HasDetachedNativeGapFinalizer =
		requires(Baseline baseline, Fingerprint fingerprint, Gap gap) {
			general_engine::finalize_native_completion(std::move(baseline),
			                                           std::move(fingerprint), gap);
		};

template <typename Baseline,
          typename Fingerprint,
          typename Gap,
          typename Plan,
          typename Snapshot,
          typename Resource>
concept HasDetachedPreparationGapFinalizer = requires(Baseline baseline,
                                                      Fingerprint fingerprint,
                                                      Gap gap,
                                                      Plan plan,
                                                      Snapshot retained,
                                                      Snapshot prospective,
                                                      Resource resource) {
	general_engine::finalize_rejected_preparation(
			std::move(baseline), gap, std::move(fingerprint), std::move(plan),
			retained, prospective, std::move(resource));
};
#endif

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS)
template <typename Prepared,
          typename SourceOwner,
          typename Working,
          typename Certificate,
          typename Baseline,
          typename Geometry>
concept ExposesRawPreparedCreate = requires(SourceOwner source,
                                            Working working,
                                            Certificate certificate,
                                            Baseline baseline,
                                            Geometry geometry) {
	Prepared::create(std::move(source), std::move(working),
	                 std::move(certificate), std::move(baseline),
	                 std::move(geometry));
};

template <typename Assembly, typename Prepared, typename Indexed>
concept ExposesRawAssemblyCreate =
		requires(Prepared problem,
		         Indexed indexed,
		         general::GeneralActionPlan plan,
		         general::GeneralLedgerSnapshot snapshot) {
			Assembly::create(std::move(problem), std::move(indexed), std::move(plan),
			                 snapshot);
		};

template <typename Cover, typename Assembly>
concept ExposesRawCoverCreate =
		requires(Assembly assembly) { Cover::create(std::move(assembly)); };

template <typename Prepared>
concept ExposesMutablePreparedGeneralProblem =
		requires(Prepared& problem,
		         polynomial::ComplexRectangle<Real> coefficient) {
			problem.working_coefficients()[0] = coefficient;
			problem.source_owner()->center = std::complex<Real>{};
		};

template <typename Assembly>
concept ExposesMutableInitialCoverAssembly =
		requires(Assembly& assembly,
		         general::GeneralLedgerSnapshot snapshot,
		         polynomial::ComplexRectangle<Real> coefficient) {
			assembly.problem().working_coefficients()[0] = coefficient;
			assembly.indexed().heap_order()[0] = std::size_t{};
			assembly.expected_snapshot() = snapshot;
		};

template <typename Cover>
concept ExposesMutableCommittedGeneralCover =
		requires(Cover& cover,
		         general::GeneralLedgerSnapshot snapshot,
		         polynomial::ComplexRectangle<Real> coefficient) {
			cover.working_coefficients()[0] = coefficient;
			cover.arcs()[0] = cover.arcs()[0];
			cover.geometry() = cover.geometry();
			cover.certificate().snapshot() = snapshot;
			cover.historical_witness() = cover.historical_witness();
		};
#endif

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS) || \
		defined(QSP_DISC_NORM_TRANSITION_FINALIZATION_INPUT_TESTS)
struct GeneralArcObservation {
	adaptive::DyadicCell cell;
	Real point_real_lower{};
	Real point_real_upper{};
	Real point_imaginary_lower{};
	Real point_imaginary_upper{};
	Real sample_lower{};
	Real range_upper{};
	bool unresolved{};
	std::size_t heap_position{};
};

struct GeneralCertificateObservation {
	general::GeneralAction action;
	general::GeneralFingerprint<Real> fingerprint;
	general::GeneralPlanKind plan_kind;
	general::GeneralWorkDelta plan_work;
	std::optional<general::GeneralCoverProjection> plan_cover;
	general::GeneralLedgerSnapshot snapshot;
	general::GeneralLedgerSnapshot retained;
	std::optional<general::GeneralLedgerSnapshot> prospective;
	std::optional<general::GeneralLedgerSnapshot> committed;
	general::GeneralLedgerSnapshot report_base;
	bool rejected_resource{};
	bool finalized{};
};

struct GeneralCoverObservation {
	polynomial::detail::CertifiedDiscNormInputState<Real> const* source{};
	polynomial::ComplexRectangle<Real> const* working{};
	general_engine::Arc<Real> const* arc_storage{};
	std::size_t const* heap_storage{};
	std::vector<GeneralArcObservation> arcs;
	std::vector<std::size_t> heap;
	std::size_t arc_capacity{};
	std::size_t heap_capacity{};
	std::complex<Real> center{};
	Real radius{};
	Real pi_lower{};
	Real pi_upper{};
	GeneralCertificateObservation certificate;
	polynomial::SupNormWitness<Real> witness;
	Real global_upper{};
	std::size_t next_lineage{};
};

[[nodiscard]] auto observe_general_cover(
		general_engine::Cover<Real> const& cover) -> GeneralCoverObservation {
	auto arcs = std::vector<GeneralArcObservation>{};
	arcs.reserve(cover.arcs().size());
	for (auto const& arc : cover.arcs()) {
		arcs.push_back({arc.cell(), arc.physical_point().real().lower_unchecked(),
		                arc.physical_point().real().upper_unchecked(),
		                arc.physical_point().imaginary().lower_unchecked(),
		                arc.physical_point().imaginary().upper_unchecked(),
		                arc.sample_lower(), arc.range_upper(), arc.unresolved(),
		                arc.heap_position()});
	}
	auto const& certificate = cover.certificate();
	return {
			.source = cover.source_owner().get(),
			.working = cover.working_coefficients().data(),
			.arc_storage = cover.arcs().data(),
			.heap_storage = cover.heap_order().data(),
			.arcs = std::move(arcs),
			.heap = {cover.heap_order().begin(), cover.heap_order().end()},
			.arc_capacity = cover.arc_capacity(),
			.heap_capacity = cover.heap_capacity(),
			.center = cover.geometry().center(),
			.radius = cover.geometry().radius(),
			.pi_lower = cover.geometry().pi().lower_unchecked(),
			.pi_upper = cover.geometry().pi().upper_unchecked(),
			.certificate = {certificate.action(), certificate.fingerprint(),
			                certificate.action_plan().kind(),
			                certificate.action_plan().work(),
			                certificate.action_plan().cover(), certificate.snapshot(),
			                certificate.retained_snapshot(),
			                certificate.prospective_snapshot(),
			                certificate.committed_snapshot(),
			                certificate.report_base_snapshot(),
			                certificate.rejected_resource().has_value(),
			                certificate.finalized()},
			.witness = cover.historical_witness(),
			.global_upper = cover.global_upper(),
			.next_lineage = cover.next_lineage()};
}

auto check_general_arc_contents(general_engine::Arc<Real> const& actual,
                                GeneralArcObservation const& expected) -> void {
	CHECK(actual.cell() == expected.cell);
	CHECK(actual.physical_point().real().lower_unchecked() ==
	      expected.point_real_lower);
	CHECK(actual.physical_point().real().upper_unchecked() ==
	      expected.point_real_upper);
	CHECK(actual.physical_point().imaginary().lower_unchecked() ==
	      expected.point_imaginary_lower);
	CHECK(actual.physical_point().imaginary().upper_unchecked() ==
	      expected.point_imaginary_upper);
	CHECK(actual.sample_lower() == expected.sample_lower);
	CHECK(actual.range_upper() == expected.range_upper);
	CHECK(actual.unresolved() == expected.unresolved);
}

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS)
auto check_general_arc_contents(general_engine::Arc<Real> const& actual,
                                general_engine::Arc<Real> const& expected)
		-> void {
	CHECK(actual.cell() == expected.cell());
	CHECK(actual.physical_point().real().lower_unchecked() ==
	      expected.physical_point().real().lower_unchecked());
	CHECK(actual.physical_point().real().upper_unchecked() ==
	      expected.physical_point().real().upper_unchecked());
	CHECK(actual.physical_point().imaginary().lower_unchecked() ==
	      expected.physical_point().imaginary().lower_unchecked());
	CHECK(actual.physical_point().imaginary().upper_unchecked() ==
	      expected.physical_point().imaginary().upper_unchecked());
	CHECK(actual.sample_lower() == expected.sample_lower());
	CHECK(actual.range_upper() == expected.range_upper());
	CHECK(actual.unresolved() == expected.unresolved());
}
#endif

[[nodiscard]] constexpr auto same_general_cover_projection(
		general::GeneralCoverProjection const& left,
		general::GeneralCoverProjection const& right) noexcept -> bool {
	return left.initial_grid_size == right.initial_grid_size &&
	       left.final_grid_size == right.final_grid_size &&
	       left.largest_grid_size == right.largest_grid_size &&
	       left.current_live_arcs == right.current_live_arcs &&
	       left.peak_live_arcs == right.peak_live_arcs &&
	       left.arc_pool_capacity == right.arc_pool_capacity &&
	       left.heap_capacity == right.heap_capacity &&
	       left.logical_workspace_peak_bytes ==
	           right.logical_workspace_peak_bytes &&
	       left.arc_pool_bytes == right.arc_pool_bytes &&
	       left.heap_id_bytes == right.heap_id_bytes &&
	       left.pending_child_bytes == right.pending_child_bytes &&
	       left.transition_index_bytes == right.transition_index_bytes;
}

auto check_same_optional_general_snapshot(
		std::optional<general::GeneralLedgerSnapshot> const& expected,
		std::optional<general::GeneralLedgerSnapshot> const& actual) -> void {
	REQUIRE(actual.has_value() == expected.has_value());
	if (expected) {
		CHECK(general::same_general_ledger(*actual, *expected));
	}
}

auto check_general_cover_unchanged(GeneralCoverObservation const& expected,
                                   general_engine::Cover<Real> const& actual)
		-> void {
	CHECK(actual.source_owner().get() == expected.source);
	CHECK(actual.working_coefficients().data() == expected.working);
	CHECK(actual.arcs().data() == expected.arc_storage);
	CHECK(actual.heap_order().data() == expected.heap_storage);
	CHECK(actual.arc_capacity() == expected.arc_capacity);
	CHECK(actual.heap_capacity() == expected.heap_capacity);
	CHECK(actual.geometry().center() == expected.center);
	CHECK(actual.geometry().radius() == expected.radius);
	CHECK(actual.geometry().pi().lower_unchecked() == expected.pi_lower);
	CHECK(actual.geometry().pi().upper_unchecked() == expected.pi_upper);
	CHECK(actual.global_upper() == expected.global_upper);
	CHECK(actual.next_lineage() == expected.next_lineage);
	CHECK(general::same_general_witness(actual.historical_witness(),
	                                    expected.witness));

	REQUIRE(actual.arcs().size() == expected.arcs.size());
	for (auto id = std::size_t{}; id < actual.arcs().size(); ++id) {
		auto const& arc = actual.arcs()[id];
		auto const& observed = expected.arcs[id];
		check_general_arc_contents(arc, observed);
		CHECK(arc.heap_position() == observed.heap_position);
	}
	CHECK(std::ranges::equal(actual.heap_order(), expected.heap));

	auto const& certificate = actual.certificate();
	auto const& observed = expected.certificate;
	CHECK(certificate.action() == observed.action);
	CHECK(certificate.action_plan().kind() == observed.plan_kind);
	CHECK(general::implementation::same_general_delta(
			certificate.action_plan().work(), observed.plan_work));
	REQUIRE(certificate.action_plan().cover().has_value() ==
	        observed.plan_cover.has_value());
	if (observed.plan_cover) {
		CHECK(same_general_cover_projection(*certificate.action_plan().cover(),
		                                    *observed.plan_cover));
	}
	auto const& fingerprint = certificate.fingerprint();
	auto const& expected_fingerprint = observed.fingerprint;
	CHECK(fingerprint.center() == expected_fingerprint.center());
	CHECK(fingerprint.radius() == expected_fingerprint.radius());
	CHECK(general::same_general_config(fingerprint.config(),
	                                   expected_fingerprint.config()));
	CHECK(general::same_general_support(fingerprint.support(),
	                                    expected_fingerprint.support()));
	CHECK(general::same_general_tail(fingerprint.tail(),
	                                 expected_fingerprint.tail()));
	CHECK(fingerprint.source_coefficient_capacity() ==
	      expected_fingerprint.source_coefficient_capacity());
	CHECK(fingerprint.working_coefficient_capacity() ==
	      expected_fingerprint.working_coefficient_capacity());
	CHECK(fingerprint.working_active_span() ==
	      expected_fingerprint.working_active_span());
	CHECK(fingerprint.preparation_scope() ==
	      expected_fingerprint.preparation_scope());
	CHECK(fingerprint.source_coefficient_payload_bytes() ==
	      expected_fingerprint.source_coefficient_payload_bytes());
	CHECK(fingerprint.working_coefficient_payload_bytes() ==
	      expected_fingerprint.working_coefficient_payload_bytes());
	CHECK(fingerprint.prepared_coefficient_peak_bytes() ==
	      expected_fingerprint.prepared_coefficient_peak_bytes());
	CHECK(
			general::same_general_ledger(certificate.snapshot(), observed.snapshot));
	CHECK(general::same_general_ledger(certificate.retained_snapshot(),
	                                   observed.retained));
	check_same_optional_general_snapshot(observed.prospective,
	                                     certificate.prospective_snapshot());
	check_same_optional_general_snapshot(observed.committed,
	                                     certificate.committed_snapshot());
	CHECK(general::same_general_ledger(certificate.report_base_snapshot(),
	                                   observed.report_base));
	CHECK(certificate.rejected_resource().has_value() ==
	      observed.rejected_resource);
	CHECK(certificate.finalized() == observed.finalized);
}

[[nodiscard]] auto make_general_live_cover(
		general_engine::PreparedGeneralProblem<Real> problem)
		-> general_engine::Cover<Real> {
	using Builder = general_engine::GeneralInitialCoverBuilder<Real>;
	using Committer = general::GeneralCoverCommitter<Real>;
	auto const& certificate = problem.preparation_certificate();
	REQUIRE(certificate.committed_snapshot());
	auto plan = Committer::plan_initial_build(certificate.fingerprint(),
	                                          *certificate.committed_snapshot(),
	                                          general_initial_grid);
	REQUIRE(plan.has_value());
	auto expected = general::implementation::expected_general_transition(
			general::GeneralAction::InitialBuild, certificate.fingerprint(), *plan,
			*certificate.committed_snapshot());
	REQUIRE(expected.has_value());
	auto assembly =
			Builder::build(std::move(problem), std::move(*plan), *expected);
	REQUIRE(assembly.has_value());
	auto cover = Committer::initial_build(std::move(*assembly));
	REQUIRE(cover.has_value());
	return std::move(*cover);
}

[[nodiscard]] auto make_general_live_cover() -> general_engine::Cover<Real> {
	return make_general_live_cover(general_inconsistent_prepared_problem());
}

#if defined(QSP_DISC_NORM_TRANSITION_FINALIZATION_INPUT_TESTS)
auto seal_general_certified_head(general_engine::Cover<Real>& cover) -> void {
	using Access = general_engine::GeneralCoverTestAccess<Real>;
	auto const top_id = cover.heap_order().front();
	auto const upper =
			std::min(cover.global_upper(), cover.arcs()[top_id].range_upper());
	auto const center = cover.certificate().fingerprint().center();
	Access::replace_cover_historical_witness(
			cover,
			polynomial::SupNormWitness<Real>::center_point(
					polynomial::ComplexRectangle<Real>{Interval::point(center.real()),
					                                   Interval::point(center.imag())},
					center, upper));
}
#endif

struct PlannedGeneralDirect {
	general::GeneralActionPlan plan;
	general::GeneralLedgerSnapshot expected;
};

[[nodiscard]] auto plan_general_direct(general_engine::Cover<Real> const& cover)
		-> PlannedGeneralDirect {
	using Committer = general::GeneralCoverCommitter<Real>;
	auto const& certificate = cover.certificate();
	REQUIRE(certificate.committed_snapshot());
	auto plan = Committer::plan_direct_batch(certificate.fingerprint(),
	                                         *certificate.committed_snapshot());
	REQUIRE(plan.has_value());
	auto expected = general::implementation::expected_general_transition(
			general::GeneralAction::DirectBatch, certificate.fingerprint(), *plan,
			*certificate.committed_snapshot());
	REQUIRE(expected.has_value());
	return {std::move(*plan), *expected};
}

#if defined(QSP_DISC_NORM_TRANSITION_FINALIZATION_INPUT_TESTS)
auto commit_general_direct_once(general_engine::Cover<Real>& cover) -> void {
	using Access = general_engine::GeneralCoverTestAccess<Real>;
	using Builder = general_engine::GeneralDirectCoverBuilder<Real>;
	using Committer = general::GeneralCoverCommitter<Real>;
	auto preflight = Builder::preflight(cover);
	REQUIRE(preflight.has_value());
	REQUIRE(preflight->disposition() ==
	        general_engine::GeneralLoopHeadDisposition::Refinable);
	auto planned = plan_general_direct(cover);
	auto assembly = Builder::build(cover, std::move(*preflight),
	                               std::move(planned.plan), planned.expected);
	REQUIRE(assembly.has_value());
	REQUIRE(Committer::direct_batch(cover, std::move(*assembly)).has_value());
	REQUIRE(Access::valid_indexed_cover(cover));
}
#endif

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS)
auto check_general_heap_integrity(general_engine::Cover<Real> const& cover)
		-> void {
	using Access = general_engine::GeneralCoverTestAccess<Real>;
	auto const higher_priority = [&](std::size_t left, std::size_t right) {
		auto const& left_arc = cover.arcs()[left];
		auto const& right_arc = cover.arcs()[right];
		if (left_arc.range_upper() != right_arc.range_upper()) {
			return left_arc.range_upper() > right_arc.range_upper();
		}
		if (left_arc.cell().lineage() != right_arc.cell().lineage()) {
			return left_arc.cell().lineage() < right_arc.cell().lineage();
		}
		return left < right;
	};
	auto seen = std::vector<bool>(cover.arcs().size(), false);
	REQUIRE(cover.heap_order().size() == cover.arcs().size());
	for (auto position = std::size_t{}; position < cover.heap_order().size();
	     ++position) {
		auto const id = cover.heap_order()[position];
		REQUIRE(id < cover.arcs().size());
		CHECK_FALSE(seen[id]);
		seen[id] = true;
		CHECK(cover.arcs()[id].heap_position() == position);
		if (position != 0) {
			CHECK_FALSE(higher_priority(id, cover.heap_order()[(position - 1) / 2]));
		}
	}
	CHECK(std::ranges::all_of(seen, [](bool value) { return value; }));
	CHECK(Access::valid_indexed_cover(cover));
}
#endif
#endif

}  // namespace
#endif

#if defined(QSP_DISC_NORM_GENERAL_COVER_EVIDENCE_TESTS)
TEST_CASE("General cover starts from one exact lazy dyadic partition",
          "[unit][supnorm][disc][general][cover][partition][red]") {
	using Geometry = general_engine::GeometryContext<Real>;
	using InitialCells = typename decltype(general_engine::initial_dyadic_cells(
			std::size_t{8}))::value_type;
	using AdaptiveInitialCells = typename decltype(adaptive::initial_dyadic_cells(
			std::size_t{8}))::value_type;
	static_assert(!std::default_initializable<Geometry>);
	static_assert(!std::is_aggregate_v<Geometry>);
	static_assert(std::same_as<InitialCells, AdaptiveInitialCells>);
	static_assert(std::ranges::view<InitialCells>);
	static_assert(std::ranges::random_access_range<InitialCells>);
	static_assert(std::ranges::sized_range<InitialCells>);
	static_assert(!MaterializedResizableRange<InitialCells>);

	auto cells = general_engine::initial_dyadic_cells(8);
	auto adaptive_cells = adaptive::initial_dyadic_cells(8);
	REQUIRE(cells.has_value());
	REQUIRE(adaptive_cells.has_value());
	REQUIRE(cells->size() == 8);
	for (auto index = std::size_t{}; index < cells->size(); ++index) {
		auto const& cell = (*cells)[index];
		auto const& adaptive_cell = (*adaptive_cells)[index];
		CHECK(cell.center_numerator() == static_cast<std::int64_t>(2 * index));
		CHECK(cell.denominator_power() == 4);
		CHECK(cell.lineage() == index);
		CHECK(cell.center_numerator() == adaptive_cell.center_numerator());
		CHECK(cell.denominator_power() == adaptive_cell.denominator_power());
		CHECK(cell.lineage() == adaptive_cell.lineage());
		if (index != 0) {
			CHECK((*cells)[index - 1].right() == cell.left());
		}
	}
	CHECK(cells->front().left() == adaptive::DyadicCoordinate{-1, 4});
	CHECK(cells->back().right() == adaptive::DyadicCoordinate{15, 4});
	CHECK_FALSE(general_engine::initial_dyadic_cells(0).has_value());
	CHECK_FALSE(general_engine::initial_dyadic_cells(6).has_value());
	constexpr auto highest_size_power =
			std::size_t{1} << (std::numeric_limits<std::size_t>::digits - 1);
	constexpr auto final_index = highest_size_power - 1;
	auto endpoint = general_engine::initial_dyadic_cells(highest_size_power);
	if constexpr (final_index >
	              static_cast<std::size_t>(
										std::numeric_limits<std::int64_t>::max() / 2)) {
		CHECK_FALSE(endpoint.has_value());
	} else {
		REQUIRE(endpoint.has_value());
		CHECK(
				static_cast<std::size_t>((*endpoint)[final_index].center_numerator()) ==
				final_index + final_index);
	}

	auto geometry = Geometry::create({0.25, -0.5}, Real{1.25});
	REQUIRE(geometry.has_value());
	CHECK(geometry->center() == std::complex<Real>{0.25, -0.5});
	CHECK(geometry->radius() == Real{1.25});
	auto const pi = spectral::rigorous_pi<Real>();
	REQUIRE(pi.has_value());
	CHECK(general::same_general_interval(geometry->pi(), *pi));
	CHECK_FALSE(Geometry::create({0.25, -0.5}, Real{-1}).has_value());
}

TEST_CASE("General indexed cover seals exact finite heap provenance",
          "[unit][supnorm][disc][general][cover][heap-seal][red]") {
	using Arc = general_engine::Arc<Real>;
	using Access = general_engine::GeneralCoverTestAccess<Real>;
	using IndexedCover = general_engine::IndexedCover<Real>;
	using PendingGrowth = general_engine::PendingIndexedGrowth<Real>;
	using ArcBuffer = typename IndexedCover::ArcBuffer;
	using IdBuffer = typename IndexedCover::IdBuffer;
	using Rectangle = polynomial::ComplexRectangle<Real>;
	static_assert(!std::default_initializable<Arc>);
	static_assert(!std::is_aggregate_v<Arc>);
	static_assert(!std::constructible_from<Arc, adaptive::DyadicCell, Rectangle,
	                                       Real, Real, bool>);
	static_assert(!ExposesMutableGeneralCoverStorage<IndexedCover>);
	static_assert(!std::copy_constructible<IndexedCover>);
	static_assert(std::movable<IndexedCover>);
	static_assert(!std::copy_constructible<PendingGrowth>);
	static_assert(std::movable<PendingGrowth>);
	static_assert(!std::constructible_from<IndexedCover, ArcBuffer, IdBuffer>);

	auto const point = Rectangle{Interval::point(0.25), Interval::point(-0.5)};
	auto make_buffers = [&] {
		// A deliberately invalid heap permutation. Creation must canonicalize from
		// ascending IDs with the project-owned bottom-up sift rule.
		constexpr auto heap_order = std::array<std::size_t, 4>{3, 0, 2, 1};
		auto cells = general_engine::initial_dyadic_cells(4);
		REQUIRE(cells.has_value());
		auto arcs = ArcBuffer::create(4);
		auto heap = IdBuffer::create(4);
		REQUIRE(arcs.has_value());
		REQUIRE(heap.has_value());
		for (auto index = std::size_t{}; index < 4; ++index) {
			auto const upper = index == 1 || index == 2
			                       ? Real{4}
			                       : Real{3} - (static_cast<Real>(index) / Real{4});
			REQUIRE(arcs->emplace_back(Access::arc((*cells)[index], point, Real{1},
			                                       upper, false))
			            .has_value());
			REQUIRE(heap->emplace_back(heap_order[index]).has_value());
		}
		return std::pair{std::move(*arcs), std::move(*heap)};
	};

	SECTION("IDs are range-checked as a permutation before dereference") {
		auto [arcs, heap] = make_buffers();
		heap[2] = 1;
		CHECK_FALSE(IndexedCover::create(std::move(arcs), std::move(heap)));
		auto [range_arcs, range_heap] = make_buffers();
		range_heap[2] = 4;
		CHECK_FALSE(
				IndexedCover::create(std::move(range_arcs), std::move(range_heap)));
	}

	SECTION("all arc evidence is finite before the heap is sealed") {
		auto [arcs, heap] = make_buffers();
		Access::replace_range_upper(arcs[0], std::numeric_limits<Real>::infinity());
		CHECK_FALSE(IndexedCover::create(std::move(arcs), std::move(heap)));
		auto [lower_arcs, lower_heap] = make_buffers();
		Access::replace_sample_lower(lower_arcs[0],
		                             lower_arcs[0].range_upper() + Real{1});
		CHECK_FALSE(
				IndexedCover::create(std::move(lower_arcs), std::move(lower_heap)));
		auto [negative_arcs, negative_heap] = make_buffers();
		Access::replace_sample_lower(negative_arcs[0], Real{-1});
		CHECK_FALSE(IndexedCover::create(std::move(negative_arcs),
		                                 std::move(negative_heap)));
		auto [nan_arcs, nan_heap] = make_buffers();
		Access::replace_sample_lower(nan_arcs[0],
		                             std::numeric_limits<Real>::quiet_NaN());
		CHECK_FALSE(IndexedCover::create(std::move(nan_arcs), std::move(nan_heap)));
		auto [point_arcs, point_heap] = make_buffers();
		Access::replace_physical_point(
				point_arcs[0], Rectangle{Interval{}, Interval::point(Real{})});
		CHECK_FALSE(
				IndexedCover::create(std::move(point_arcs), std::move(point_heap)));
		auto [nonfinite_arcs, nonfinite_heap] = make_buffers();
		Access::replace_physical_point(
				nonfinite_arcs[0],
				Rectangle{Interval::point(std::numeric_limits<Real>::infinity()),
				          Interval::point(Real{})});
		CHECK_FALSE(IndexedCover::create(std::move(nonfinite_arcs),
		                                 std::move(nonfinite_heap)));
	}

	SECTION("priority, backlinks, and storage are deterministic and const-only") {
		auto [arcs, heap] = make_buffers();
		auto indexed = IndexedCover::create(std::move(arcs), std::move(heap));
		REQUIRE(indexed.has_value());
		CHECK(indexed->size() == 4);
		CHECK(indexed->arc_capacity() == 4);
		CHECK(indexed->heap_capacity() == 4);
		CHECK(indexed->top_id() == 1);
		CHECK(indexed->best_id() == 0);
		CHECK(indexed->higher_priority_id(1, 2));
		constexpr auto canonical = std::array<std::size_t, 4>{1, 0, 2, 3};
		CHECK(std::ranges::equal(indexed->heap_order(), canonical));
		for (auto position = std::size_t{}; position < indexed->heap_order().size();
		     ++position) {
			auto const id = indexed->heap_order()[position];
			CHECK(indexed->arcs()[id].heap_position() == position);
			if (position != 0) {
				CHECK_FALSE(indexed->higher_priority_id(
						id, indexed->heap_order()[(position - 1) / 2]));
			}
		}

		auto [best_arcs, best_heap] = make_buffers();
		Access::replace_sample_lower(best_arcs[1], Real{2});
		Access::replace_sample_lower(best_arcs[2], Real{2});
		auto tied_best =
				IndexedCover::create(std::move(best_arcs), std::move(best_heap));
		REQUIRE(tied_best.has_value());
		CHECK(tied_best->best_id() == 1);
	}

	SECTION("pending exact growth is source-bound and relocation-stale") {
		auto [arcs, heap] = make_buffers();
		auto indexed = IndexedCover::create(std::move(arcs), std::move(heap));
		REQUIRE(indexed.has_value());
		auto growth = indexed->prepare_growth(6, 6);
		REQUIRE(growth.has_value());
		CHECK(indexed->valid_growth(*growth));

		auto [foreign_arcs, foreign_heap] = make_buffers();
		auto foreign =
				IndexedCover::create(std::move(foreign_arcs), std::move(foreign_heap));
		REQUIRE(foreign.has_value());
		CHECK_FALSE(foreign->valid_growth(*growth));

		auto relocated = std::move(*indexed);
		CHECK_FALSE(relocated.valid_growth(*growth));
	}
}

TEST_CASE("Pending native gap validates its enclosure and configuration",
          "[unit][supnorm][disc][general][baseline][gap][validation]") {
	using PendingGap = general_engine::PendingNativeGap<Real>;
	using Baseline = general_engine::NativeBaseline<Real>;
	using Failure = polynomial::SupNormFailure;
	using Fingerprint = general::GeneralFingerprint<Real>;
	using Gap = polynomial::SupNormGapCertificate<Real>;
	using Plan = general::GeneralActionPlan;
	using Resource = polynomial::SupNormResourceEvidence;
	using Snapshot = general::GeneralLedgerSnapshot;
	using State = polynomial::detail::SupNormEnclosureState<Real>;
	using StateResult = std::expected<std::shared_ptr<State const>, Failure>;

	static_assert(!std::default_initializable<Baseline>);
	static_assert(!std::copy_constructible<Baseline>);
	static_assert(std::movable<Baseline>);
	static_assert(
			std::same_as<decltype(PendingGap::create(
											 std::declval<Real>(), std::declval<Real>(),
											 std::declval<polynomial::SupNormConfig<Real> const&>())),
			             std::expected<PendingGap, Failure>>);
	static_assert(
			std::same_as<decltype(std::declval<PendingGap const&>().bound_to(
											 std::declval<Real>(), std::declval<Real>(),
											 std::declval<polynomial::SupNormConfig<Real> const&>())),
			             bool>);
	static_assert(
			std::same_as<decltype(std::declval<PendingGap&&>().consume(
											 std::declval<Real>(), std::declval<Real>(),
											 std::declval<polynomial::SupNormConfig<Real> const&>())),
			             std::expected<Gap, Failure>>);
	static_assert(
			std::same_as<decltype(general_engine::finalize_native_completion(
											 std::declval<Baseline>(), std::declval<Fingerprint>())),
			             StateResult>);
	static_assert(
			std::same_as<decltype(general_engine::finalize_rejected_preparation(
											 std::declval<Baseline>(), std::declval<Fingerprint>(),
											 std::declval<Plan>(), std::declval<Snapshot>(),
											 std::declval<Snapshot>(), std::declval<Resource>())),
			             StateResult>);
	static_assert(!HasDetachedNativeGapFinalizer<Baseline, Fingerprint, Gap>);
	static_assert(!HasDetachedPreparationGapFinalizer<Baseline, Fingerprint, Gap,
	                                                  Plan, Snapshot, Resource>);

	auto make_config = [](Real absolute_tolerance,
	                      std::size_t maximum_refinements) {
		auto options = polynomial::SupNormOptions<Real>{};
		options.absolute_tolerance = absolute_tolerance;
		options.relative_tolerance = Real{};
		options.minimum_grid_size = general_initial_grid;
		options.maximum_grid_size =
				std::bit_floor(std::numeric_limits<std::size_t>::max());
		options.maximum_arc_count = std::numeric_limits<std::size_t>::max();
		options.maximum_refinements = maximum_refinements;
		options.maximum_adaptive_work = std::numeric_limits<std::size_t>::max();
		options.maximum_workspace_bytes = std::numeric_limits<std::size_t>::max();
		auto config = polynomial::SupNormConfig<Real>::create(options);
		REQUIRE(config.has_value());
		return *config;
	};

	auto const maximum = std::numeric_limits<std::size_t>::max();
	auto const config = make_config(Real{}, maximum);
	auto const tolerance_changed = make_config(Real{0.25}, maximum);
	auto const cap_changed = make_config(Real{}, maximum - 1);
	constexpr auto lower = Real{1};
	constexpr auto upper = Real{2};
	auto pending = PendingGap::create(lower, upper, config);
	REQUIRE(pending.has_value());
	CHECK_FALSE(pending->certified());
	CHECK(pending->bound_to(lower, upper, config));
	CHECK_FALSE(pending->bound_to(
			std::nextafter(lower, std::numeric_limits<Real>::infinity()), upper,
			config));
	CHECK_FALSE(pending->bound_to(
			lower, std::nextafter(upper, std::numeric_limits<Real>::infinity()),
			config));
	CHECK_FALSE(pending->bound_to(lower, upper, tolerance_changed));
	CHECK_FALSE(pending->bound_to(lower, upper, cap_changed));

	auto expected = Gap::create(lower, upper, config);
	REQUIRE(expected.has_value());
	auto consumed = std::move(*pending).consume(lower, upper, config);
	REQUIRE(consumed.has_value());
	CHECK(general::same_general_gap(*consumed, *expected));
}

TEST_CASE(
		"Pending native gap crosses preparation and preserves terminal bounds",
		"[unit][supnorm][disc][general][baseline][gap][terminal][red]") {
	using Access = general_engine::GeneralCoverTestAccess<Real>;
	using Builder = general_engine::GeneralInitialCoverBuilder<Real>;
	using Committer = general::GeneralCoverCommitter<Real>;
	using Gap = polynomial::SupNormGapCertificate<Real>;
	using Ledger = polynomial::detail::DiscNormWorkLedger;
	using Outcome = general_engine::GeneralPreparationOutcome<Real>;
	using Prepared = general_engine::PreparedGeneralProblem<Real>;
	using ReportState =
			std::shared_ptr<polynomial::detail::SupNormEnclosureState<Real> const>;
	using Snapshot = general::GeneralLedgerSnapshot;

	auto make_config =
			[](Real absolute_tolerance, std::size_t maximum_workspace_bytes,
			   std::size_t maximum_adaptive_work, std::size_t maximum_arc_count) {
				auto options = polynomial::SupNormOptions<Real>{};
				options.absolute_tolerance = absolute_tolerance;
				options.relative_tolerance = Real{};
				options.minimum_grid_size = general_initial_grid;
				options.maximum_grid_size =
						std::bit_floor(std::numeric_limits<std::size_t>::max());
				options.maximum_arc_count = maximum_arc_count;
				options.maximum_refinements = std::numeric_limits<std::size_t>::max();
				options.maximum_adaptive_work = maximum_adaptive_work;
				options.maximum_workspace_bytes = maximum_workspace_bytes;
				auto config = polynomial::SupNormConfig<Real>::create(options);
				REQUIRE(config.has_value());
				return *config;
			};

	struct BaselineExpectation {
		Snapshot snapshot;
		Real lower;
		Real upper;
		Gap gap;
	};
	auto baseline_expectation =
			[&](polynomial::SupNormConfig<Real> const& config) {
				auto source = general_source_owner();
				auto const metadata = general_source_metadata(source);
				auto ledger = Ledger{};
				auto baseline = general_engine::make_native_baseline(
						source->polynomial, metadata, source->center, source->radius,
						config, &ledger);
				REQUIRE(baseline.has_value());
				auto gap =
						Gap::create(baseline->lower_bound, baseline->upper_bound, config);
				REQUIRE(gap.has_value());
				return BaselineExpectation{baseline->snapshot, baseline->lower_bound,
				                           baseline->upper_bound, std::move(*gap)};
			};

	auto stage = [&](polynomial::SupNormConfig<Real> const& config) {
		auto source = general_source_owner();
		auto const metadata = general_source_metadata(source);
		auto ledger = Ledger{};
		return general_engine::stage_general_preparation(std::move(source),
		                                                 metadata, &ledger, config);
	};

	auto report_from =
			[](std::expected<Outcome, polynomial::SupNormFailure> result)
			-> ReportState {
		REQUIRE(result.has_value());
		REQUIRE(std::holds_alternative<ReportState>(*result));
		return std::get<ReportState>(std::move(*result));
	};

	auto check_report =
			[](polynomial::detail::SupNormEnclosureState<Real> const& state,
			   BaselineExpectation const& baseline, Snapshot retained,
			   polynomial::SupNormTermination termination,
			   std::optional<polynomial::SupNormResourceKind> resource) {
				REQUIRE(retained.work.total_work_units <=
				        std::numeric_limits<std::size_t>::max() - 3);
				REQUIRE(retained.work.interval_operations <=
				        std::numeric_limits<std::size_t>::max() - 3);
				auto reported = retained;
				reported.work.total_work_units += 3;
				reported.work.interval_operations += 3;
				CHECK(state.lower_bound == baseline.lower);
				CHECK(state.upper_bound == baseline.upper);
				CHECK(state.termination == termination);
				CHECK(general::same_general_work(state.work, reported.work));
				CHECK(general::same_general_memory(state.memory, reported.memory));
				CHECK(state.work.adaptive_work_units() ==
				      retained.work.adaptive_work_units);
				CHECK(state.work.adaptive_interval_operations() ==
				      retained.work.adaptive_interval_operations);
				REQUIRE(state.gap_certificate.has_value());
				CHECK(general::same_general_gap(*state.gap_certificate, baseline.gap));
				CHECK(state.resource_evidence.has_value() == resource.has_value());
				if (resource) {
					REQUIRE(state.resource_evidence.has_value());
					CHECK(state.resource_evidence->kind() == *resource);
				}
			};

	auto const unlimited = std::numeric_limits<std::size_t>::max();

	SECTION("native completion consumes the baseline gap and adds report work") {
		auto const config = make_config(Real{100}, unlimited, unlimited, unlimited);
		auto const baseline = baseline_expectation(config);
		REQUIRE(baseline.gap.certified());
		auto report = report_from(stage(config));
		check_report(*report, baseline, baseline.snapshot,
		             polynomial::SupNormTermination::CertifiedTolerance,
		             std::nullopt);
	}

	SECTION("stage A rejection consumes the baseline gap and adds report work") {
		auto const config = make_config(Real{}, 0, unlimited, unlimited);
		auto const baseline = baseline_expectation(config);
		REQUIRE_FALSE(baseline.gap.certified());
		auto report = report_from(stage(config));
		check_report(*report, baseline, baseline.snapshot,
		             polynomial::SupNormTermination::MemoryLimit,
		             polynomial::SupNormResourceKind::WorkspacePeakBytes);
	}

	SECTION("stage B rejection retains conversion-ready work before reporting") {
		auto const probe_config = make_config(Real{}, unlimited, 0, unlimited);
		auto probe = report_from(stage(probe_config));
		REQUIRE(probe->resource_evidence.has_value());
		REQUIRE(probe->resource_evidence->adaptive_work_requirement().has_value());
		REQUIRE(probe->resource_evidence->adaptive_work_requirement()
		            ->upper_bound()
		            .has_value());
		auto const stage_a_work =
				*probe->resource_evidence->adaptive_work_requirement()->upper_bound();
		auto const config = make_config(Real{}, unlimited, stage_a_work, unlimited);
		auto const baseline = baseline_expectation(config);

		auto source = general_source_owner();
		auto const metadata = general_source_metadata(source);
		auto conversion = general_engine::make_conversion_fingerprint(
				metadata, source->center, source->radius, config);
		REQUIRE(conversion.has_value());
		auto plan =
				general::GeneralWorkingFactory<Real>::conversion_and_classification();
		auto conversion_ready =
				general::implementation::expected_general_transition(
						general::GeneralAction::PrepareWorking, *conversion, plan,
						baseline.snapshot);
		REQUIRE(conversion_ready.has_value());
		REQUIRE(conversion_ready->stage == general::GeneralStage::ConversionReady);

		auto report = report_from(stage(config));
		check_report(*report, baseline, *conversion_ready,
		             polynomial::SupNormTermination::WorkLimit,
		             polynomial::SupNormResourceKind::AdaptiveWork);
		REQUIRE(report->resource_evidence.has_value());
		CHECK(report->resource_evidence->current() == stage_a_work);
	}

	SECTION("successful stages carry one bound gap into initial commit") {
		auto const config = make_config(Real{}, unlimited, unlimited, unlimited);
		auto prepared = stage(config);
		REQUIRE(prepared.has_value());
		REQUIRE(std::holds_alternative<Prepared>(*prepared));
		auto problem = std::get<Prepared>(std::move(*prepared));
		REQUIRE(Access::has_bound_pending_gap(problem, config));
		REQUIRE(problem.preparation_certificate().committed_snapshot());
		auto const retained =
				*problem.preparation_certificate().committed_snapshot();
		auto plan = Committer::plan_initial_build(
				problem.preparation_certificate().fingerprint(), retained,
				general_initial_grid);
		REQUIRE(plan.has_value());
		CHECK(plan->work().gap_interval_operations == 3);
		auto prospective = general::implementation::expected_general_transition(
				general::GeneralAction::InitialBuild,
				problem.preparation_certificate().fingerprint(), *plan, retained);
		REQUIRE(prospective.has_value());
		auto assembly =
				Builder::build(std::move(problem), std::move(*plan), *prospective);
		REQUIRE(assembly.has_value());
		CHECK_FALSE(Access::has_bound_pending_gap(problem, config));
		REQUIRE(Access::has_bound_pending_gap(*assembly, config));
		auto cover = Committer::initial_build(std::move(*assembly));
		REQUIRE(cover.has_value());
		CHECK_FALSE(Access::has_bound_pending_gap(*assembly, config));
		REQUIRE(cover->certificate().committed_snapshot());
		CHECK(general::same_general_ledger(
				*cover->certificate().committed_snapshot(), *prospective));
	}

	SECTION(
			"initial rejection consumes the carried gap and reports retained work") {
		auto const config =
				make_config(Real{}, unlimited, unlimited, general_initial_grid - 1);
		auto const baseline = baseline_expectation(config);
		auto prepared = stage(config);
		REQUIRE(prepared.has_value());
		REQUIRE(std::holds_alternative<Prepared>(*prepared));
		auto problem = std::get<Prepared>(std::move(*prepared));
		REQUIRE(Access::has_bound_pending_gap(problem, config));
		REQUIRE(problem.preparation_certificate().committed_snapshot());
		auto const retained =
				*problem.preparation_certificate().committed_snapshot();
		auto plan = Committer::plan_initial_build(
				problem.preparation_certificate().fingerprint(), retained,
				general_initial_grid);
		REQUIRE(plan.has_value());
		CHECK(plan->work().gap_interval_operations == 3);
		auto prospective = general::implementation::expected_general_transition(
				general::GeneralAction::InitialBuild,
				problem.preparation_certificate().fingerprint(), *plan, retained);
		REQUIRE(prospective.has_value());
		auto selected = ResourceSelector::select_general_cover_action(
				general::GeneralAction::InitialBuild, retained, *prospective, config);
		auto resource = require_resource(std::move(selected));
		REQUIRE(resource.kind() == polynomial::SupNormResourceKind::LiveArcs);
		auto report =
				Committer::rejected_initial_build(std::move(problem), std::move(*plan),
				                                  *prospective, std::move(resource));
		REQUIRE(report.has_value());
		CHECK_FALSE(Access::has_bound_pending_gap(problem, config));
		check_report(**report, baseline, retained,
		             polynomial::SupNormTermination::MemoryLimit,
		             polynomial::SupNormResourceKind::LiveArcs);
	}
}
#endif

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS)
TEST_CASE("General cover owns compact working storage and historical witness",
          "[unit][supnorm][disc][general][cover][seal][red]") {
	using Arc = general_engine::Arc<Real>;
	using Access = general_engine::GeneralCoverTestAccess<Real>;
	using Builder = general_engine::GeneralInitialCoverBuilder<Real>;
	using Geometry = general_engine::GeometryContext<Real>;
	using Prepared = general_engine::PreparedGeneralProblem<Real>;
	using IndexedCover = general_engine::IndexedCover<Real>;
	using Assembly = general_engine::InitialCoverAssembly<Real>;
	using Cover = general_engine::Cover<Real>;
	using Outcome = general_engine::GeneralPreparationOutcome<Real>;
	using Committer = general::GeneralCoverCommitter<Real>;
	using Working = general::TrimmedWorkingPolynomial<Real>;
	using Certificate = general::GeneralEvidenceCertificate<Real>;
	using PlanAccess = general::GeneralEvidenceTestAccess<Real>;
	using Baseline = general_engine::NativeBaseline<Real>;
	using Ledger = polynomial::detail::DiscNormWorkLedger;
	using SourceMetadata = polynomial::detail::DiscNormSourceMetadata<Real>;
	using ReportState =
			std::shared_ptr<polynomial::detail::SupNormEnclosureState<Real> const>;
	using SourceOwner = std::shared_ptr<
			polynomial::detail::CertifiedDiscNormInputState<Real> const>;
	using ArcBuffer = typename IndexedCover::ArcBuffer;
	using IdBuffer = typename IndexedCover::IdBuffer;
	static_assert(std::same_as<Outcome, std::variant<Prepared, ReportState>>);
	static_assert(!std::default_initializable<Prepared>);
	static_assert(!std::is_aggregate_v<Prepared>);
	static_assert(!std::copy_constructible<Prepared>);
	static_assert(std::movable<Prepared>);
	static_assert(!ExposesStaticCreate<Prepared>);
	static_assert(!ExposesRawPreparedCreate<Prepared, SourceOwner, Working,
	                                        Certificate, Baseline, Geometry>);
	static_assert(!ExposesMutablePreparedGeneralProblem<Prepared>);
	static_assert(!std::constructible_from<Prepared, SourceOwner, Working,
	                                       Certificate, Baseline, Geometry>);
	static_assert(
			std::same_as<decltype(std::declval<Prepared const&>().source_owner()),
			             SourceOwner const&>);
	static_assert(
			std::same_as<
					decltype(std::declval<Prepared const&>().working_coefficients()),
					std::span<polynomial::ComplexRectangle<Real> const>>);
	static_assert(std::same_as<decltype(std::declval<Prepared const&>()
	                                        .preparation_certificate()),
	                           Certificate const&>);
	static_assert(
			std::same_as<decltype(std::declval<Prepared const&>().geometry()),
			             Geometry const&>);
	static_assert(!std::default_initializable<Assembly>);
	static_assert(!std::is_aggregate_v<Assembly>);
	static_assert(!std::copy_constructible<Assembly>);
	static_assert(std::movable<Assembly>);
	static_assert(!ExposesStaticCreate<Assembly>);
	static_assert(!ExposesRawAssemblyCreate<Assembly, Prepared, IndexedCover>);
	static_assert(!ExposesMutableInitialCoverAssembly<Assembly>);
	static_assert(!std::constructible_from<Assembly, Prepared, IndexedCover,
	                                       general::GeneralActionPlan,
	                                       general::GeneralLedgerSnapshot>);
	static_assert(
			std::same_as<decltype(std::declval<Assembly const&>().problem()),
			             Prepared const&>);
	static_assert(
			std::same_as<decltype(std::declval<Assembly const&>().indexed()),
			             IndexedCover const&>);
	static_assert(std::same_as<decltype(std::declval<Assembly const&>().plan()),
	                           general::GeneralActionPlan const&>);
	static_assert(std::same_as<
								decltype(std::declval<Assembly const&>().expected_snapshot()),
								general::GeneralLedgerSnapshot const&>);
	static_assert(!std::default_initializable<Cover>);
	static_assert(!std::is_aggregate_v<Cover>);
	static_assert(!std::copy_constructible<Cover>);
	static_assert(std::movable<Cover>);
	static_assert(!ExposesStaticCreate<Cover>);
	static_assert(!ExposesRawCoverCreate<Cover, Assembly>);
	static_assert(!ExposesMutableCommittedGeneralCover<Cover>);
	static_assert(!std::constructible_from<Cover, Assembly>);
	static_assert(!std::constructible_from<Cover, Prepared, IndexedCover,
	                                       general::GeneralActionPlan,
	                                       general::GeneralLedgerSnapshot>);
	static_assert(std::same_as<decltype(std::declval<Cover const&>().arcs()),
	                           std::span<Arc const>>);
	static_assert(
			std::same_as<decltype(std::declval<Cover const&>().heap_order()),
			             std::span<std::size_t const>>);
	static_assert(std::same_as<
								decltype(std::declval<Cover const&>().working_coefficients()),
								std::span<polynomial::ComplexRectangle<Real> const>>);
	static_assert(std::same_as<decltype(std::declval<Cover const&>().geometry()),
	                           Geometry const&>);
	static_assert(
			std::same_as<decltype(std::declval<Cover const&>().certificate()),
			             Certificate const&>);
	static_assert(
			std::same_as<decltype(std::declval<Cover const&>().historical_witness()),
			             polynomial::SupNormWitness<Real> const&>);
	static_assert(
			std::same_as<decltype(general_engine::stage_general_preparation(
											 std::declval<SourceOwner>(),
											 std::declval<SourceMetadata const&>(),
											 std::declval<Ledger*>(),
											 std::declval<polynomial::SupNormConfig<Real> const&>())),
			             std::expected<Outcome, polynomial::SupNormFailure>>);

	auto make_indexed = [&](Prepared const& problem, Real best_sample) {
		auto cells = general_engine::initial_dyadic_cells(general_initial_grid);
		REQUIRE(cells.has_value());
		auto arcs = ArcBuffer::create(general_initial_grid);
		auto heap = IdBuffer::create(general_initial_grid);
		REQUIRE(arcs.has_value());
		REQUIRE(heap.has_value());
		for (auto index = std::size_t{}; index < general_initial_grid; ++index) {
			auto const& cell = (*cells)[index];
			auto boundary = general::enclose_dyadic_boundary_arc<Real>(
					problem.geometry().center(), problem.geometry().radius(),
					cell.center_numerator(), cell.denominator_power(),
					problem.geometry().pi());
			REQUIRE(boundary.has_value());
			auto const sample =
					index == general_initial_grid - 1 ? best_sample : Real{};
			REQUIRE(arcs->emplace_back(
											Access::arc(cell, boundary->boundary_point(), sample,
											            problem.native_upper_bound(), false))
			            .has_value());
			REQUIRE(heap->emplace_back(index).has_value());
		}
		auto indexed = IndexedCover::create(std::move(*arcs), std::move(*heap));
		REQUIRE(indexed.has_value());
		return std::move(*indexed);
	};

	auto planned_transition = [&](Prepared const& problem, std::size_t grid) {
		auto const& certificate = problem.preparation_certificate();
		REQUIRE(certificate.committed_snapshot());
		auto plan = Committer::plan_initial_build(certificate.fingerprint(),
		                                          *certificate.committed_snapshot(),
		                                          general_initial_grid);
		REQUIRE(plan.has_value());
		if (grid != general_initial_grid) {
			REQUIRE(plan->cover());
			auto projection = *plan->cover();
			projection.initial_grid_size = grid;
			projection.final_grid_size = grid;
			projection.largest_grid_size = grid;
			projection.current_live_arcs = grid;
			projection.peak_live_arcs = grid;
			projection.arc_pool_capacity = grid;
			projection.heap_capacity = grid;
			projection.arc_pool_bytes = grid * sizeof(Arc);
			projection.heap_id_bytes = grid * sizeof(std::size_t);
			projection.logical_workspace_peak_bytes =
					std::max(certificate.committed_snapshot()->historical_peak_bytes,
					         certificate.committed_snapshot()->working_storage_bytes +
					             projection.arc_pool_bytes + projection.heap_id_bytes);
			auto delta = general::implementation::canonical_cover_delta(
					general::GeneralAction::InitialBuild, certificate.fingerprint(),
					projection);
			REQUIRE(delta.has_value());
			plan = PlanAccess::initial_build(*delta, projection);
		}
		auto expected = general::implementation::expected_general_transition(
				general::GeneralAction::InitialBuild, certificate.fingerprint(), *plan,
				*certificate.committed_snapshot());
		REQUIRE(expected.has_value());
		return std::pair{std::move(*plan), *expected};
	};

	auto commit_inconsistent = [&](Prepared problem, IndexedCover indexed) {
		auto [plan, expected] = planned_transition(problem, general_initial_grid);
		auto assembly = Access::assembly(std::move(problem), std::move(indexed),
		                                 std::move(plan), expected);
		return Committer::initial_build(std::move(assembly));
	};

	SECTION(
			"preparation and cover transitions preserve unique source ownership") {
		std::weak_ptr<polynomial::detail::CertifiedDiscNormInputState<Real> const>
				weak_source;
		{
			auto const config = general_cover_config();
			auto const control_snapshot = [&] {
				auto control_source = general_source_owner();
				auto const control_metadata = general_source_metadata(control_source);
				auto control_ledger = Ledger{};
				auto control = general_engine::stage_general_preparation(
						std::move(control_source), control_metadata, &control_ledger,
						config);
				REQUIRE(control.has_value());
				REQUIRE(std::holds_alternative<Prepared>(control.value()));
				auto control_problem = std::get<Prepared>(std::move(control.value()));
				REQUIRE(control_problem.preparation_certificate().committed_snapshot());
				return *control_problem.preparation_certificate().committed_snapshot();
			}();

			auto source = general_source_owner();
			auto const source_metadata = general_source_metadata(source);
			auto ledger = Ledger{};
			constexpr auto prefix_interval_operations = std::size_t{11};
			constexpr auto prefix_exact_geometry_proofs = std::size_t{7};
			REQUIRE(ledger.add_interval_operations(prefix_interval_operations));
			REQUIRE(ledger.add_exact_geometry_proofs(prefix_exact_geometry_proofs));
			REQUIRE(source.use_count() == 1);
			auto const* source_state = source.get();
			auto const* source_coefficients = general_source_data(source);
			weak_source = source;
			auto outcome = general_engine::stage_general_preparation(
					std::move(source), source_metadata, &ledger, config);
			CHECK_FALSE(source);
			REQUIRE(outcome.has_value());
			REQUIRE(std::holds_alternative<Prepared>(outcome.value()));
			auto problem = std::get<Prepared>(std::move(outcome.value()));
			CHECK(problem.source_owner().use_count() == 1);
			CHECK(problem.source_owner().get() == source_state);
			CHECK(general_source_data(problem.source_owner()) == source_coefficients);
			auto const* working_data = problem.working_coefficients().data();
			auto const cached_pi = problem.geometry().pi();
			auto const preparation_fingerprint =
					problem.preparation_certificate().fingerprint();
			CHECK(general::same_general_config(preparation_fingerprint.config(),
			                                   config));
			REQUIRE(problem.preparation_certificate().committed_snapshot());
			auto const prepared_snapshot =
					*problem.preparation_certificate().committed_snapshot();
			auto expected_prepared = control_snapshot;
			expected_prepared.work.total_work_units +=
					prefix_interval_operations + prefix_exact_geometry_proofs;
			expected_prepared.work.interval_operations += prefix_interval_operations;
			expected_prepared.work.exact_geometry_proofs +=
					prefix_exact_geometry_proofs;
			CHECK(general::same_general_ledger(prepared_snapshot, expected_prepared));
			CHECK(prepared_snapshot.work.interval_operations ==
			      ledger.interval_operations);
			CHECK(prepared_snapshot.work.exact_geometry_proofs ==
			      ledger.exact_geometry_proofs);
			auto [plan, expected] = planned_transition(problem, general_initial_grid);
			auto assembly =
					Builder::build(std::move(problem), std::move(plan), expected);
			REQUIRE(assembly.has_value());
			CHECK(assembly->problem().source_owner().use_count() == 1);
			CHECK(assembly->problem().source_owner().get() == source_state);
			CHECK(general_source_data(assembly->problem().source_owner()) ==
			      source_coefficients);
			CHECK(assembly->problem().working_coefficients().data() == working_data);
			CHECK(assembly->indexed().size() == general_initial_grid);
			CHECK(assembly->plan().kind() == general::GeneralPlanKind::InitialBuild);
			CHECK(general::same_general_ledger(assembly->expected_snapshot(),
			                                   expected));

			auto cover = Committer::initial_build(std::move(*assembly));
			REQUIRE(cover.has_value());
			CHECK(cover->source_owner().use_count() == 1);
			CHECK(cover->source_owner().get() == source_state);
			CHECK(general_source_data(cover->source_owner()) == source_coefficients);
			CHECK(cover->working_coefficients().data() == working_data);
			CHECK(cover->working_coefficients().size() == general_active_count);
			CHECK(cover->working_basis() == polynomial::Basis::Monomial);
			CHECK(cover->first_exponent() == 0);
			CHECK(cover->geometry().center() == preparation_fingerprint.center());
			CHECK(cover->geometry().radius() == preparation_fingerprint.radius());
			CHECK(general::same_general_interval(cover->geometry().pi(), cached_pi));
			CHECK(cover->global_upper() >=
			      cover->historical_witness().magnitude_lower_bound());

			auto const& certificate = cover->certificate();
			CHECK(general::valid_general_certificate_transition(certificate));
			CHECK(certificate.action() == general::GeneralAction::InitialBuild);
			CHECK(certificate.action_plan().kind() ==
			      general::GeneralPlanKind::InitialBuild);
			CHECK_FALSE(certificate.finalized());
			CHECK(general::same_general_ledger(certificate.retained_snapshot(),
			                                   prepared_snapshot));
			REQUIRE(certificate.committed_snapshot());
			CHECK(general::same_general_ledger(*certificate.committed_snapshot(),
			                                   expected));
			CHECK(general::same_general_ledger(certificate.snapshot(), expected));
			CHECK(general::same_general_ledger(certificate.report_base_snapshot(),
			                                   expected));
			CHECK_FALSE(certificate.prospective_snapshot());
			CHECK_FALSE(certificate.rejected_resource());
			CHECK_FALSE(certificate.report_seal());
			CHECK(certificate.committed_snapshot()->stage ==
			      general::GeneralStage::LiveCover);
			CHECK(certificate.committed_snapshot()->current_live_arcs ==
			      general_initial_grid);
			CHECK(certificate.committed_snapshot()->arc_pool_capacity ==
			      general_initial_grid);
			CHECK(certificate.committed_snapshot()->heap_capacity ==
			      general_initial_grid);
			CHECK(certificate.committed_snapshot()->work.arcs_constructed ==
			      general_initial_grid);
			CHECK(certificate.committed_snapshot()->work.arcs_evaluated ==
			      general_initial_grid);

			auto const& sealed = certificate.fingerprint();
			CHECK(sealed.center() == preparation_fingerprint.center());
			CHECK(sealed.radius() == preparation_fingerprint.radius());
			CHECK(general::same_general_config(sealed.config(),
			                                   preparation_fingerprint.config()));
			CHECK(general::same_general_support(sealed.support(),
			                                    preparation_fingerprint.support()));
			CHECK(general::same_general_tail(sealed.tail(),
			                                 preparation_fingerprint.tail()));
			CHECK(sealed.source_coefficient_capacity() ==
			      preparation_fingerprint.source_coefficient_capacity());
			CHECK(sealed.working_coefficient_capacity() ==
			      preparation_fingerprint.working_coefficient_capacity());
			CHECK(sealed.working_active_span() ==
			      preparation_fingerprint.working_active_span());
			CHECK(sealed.preparation_scope() ==
			      preparation_fingerprint.preparation_scope());
			CHECK(sealed.source_coefficient_payload_bytes() ==
			      preparation_fingerprint.source_coefficient_payload_bytes());
			CHECK(sealed.working_coefficient_payload_bytes() ==
			      preparation_fingerprint.working_coefficient_payload_bytes());
			CHECK(sealed.prepared_coefficient_peak_bytes() ==
			      preparation_fingerprint.prepared_coefficient_peak_bytes());
			CHECK(sealed.tail().discarded_coefficient_count() == 1);
			CHECK(sealed.tail().discarded_l1_upper_bound() == Real{});
			CHECK(sealed.tail().disc_weighted_upper_bound() == Real{});

			CHECK(cover->source_owner()->center == sealed.center());
			CHECK(cover->source_owner()->radius == sealed.radius());
			CHECK(general::same_general_range(
					cover->source_owner()->source_allocated_range,
					sealed.support().source_allocated_range()));
			CHECK(general::same_general_support_range(
					cover->source_owner()->source_nonzero_support,
					sealed.support().source_nonzero_support()));
			CHECK(cover->source_owner()->source_coefficient_payload_bytes ==
			      sealed.source_coefficient_payload_bytes());
			CHECK(std::visit([](auto const& value) { return value.basis_v; },
			                 cover->source_owner()->polynomial) ==
			      sealed.support().source_basis());

			auto cells = general_engine::initial_dyadic_cells(general_initial_grid);
			REQUIRE(cells.has_value());
			REQUIRE(cover->arcs().size() == cells->size());
			auto found_nontrivial_lower = false;
			auto found_nontrivial_range = false;
			for (auto id = std::size_t{}; id < cover->arcs().size(); ++id) {
				auto const& arc = cover->arcs()[id];
				CHECK(arc.cell().center_numerator() == (*cells)[id].center_numerator());
				CHECK(arc.cell().denominator_power() ==
				      (*cells)[id].denominator_power());
				CHECK(arc.cell().lineage() == (*cells)[id].lineage());
				CHECK(std::isfinite(arc.sample_lower()));
				CHECK(std::isfinite(arc.range_upper()));
				CHECK(arc.sample_lower() >= Real{});
				CHECK(arc.sample_lower() <= arc.range_upper());
				CHECK(arc.range_upper() <= cover->global_upper());
				CHECK_FALSE(arc.physical_point().real().is_empty());
				CHECK_FALSE(arc.physical_point().imaginary().is_empty());
				CHECK(std::isfinite(arc.physical_point().real().lower_unchecked()));
				CHECK(std::isfinite(arc.physical_point().real().upper_unchecked()));
				CHECK(
						std::isfinite(arc.physical_point().imaginary().lower_unchecked()));
				CHECK(
						std::isfinite(arc.physical_point().imaginary().upper_unchecked()));
				if (arc.unresolved()) {
					CHECK(arc.range_upper() == cover->global_upper());
				}

				auto boundary = general::enclose_dyadic_boundary_arc<Real>(
						cover->geometry().center(), cover->geometry().radius(),
						arc.cell().center_numerator(), arc.cell().denominator_power(),
						cover->geometry().pi());
				REQUIRE(boundary.has_value());
				CHECK(general::same_general_interval(
						arc.physical_point().real(), boundary->boundary_point().real()));
				CHECK(general::same_general_interval(
						arc.physical_point().imaginary(),
						boundary->boundary_point().imaginary()));
				auto point_value = std::visit(
						[&](auto const& source_polynomial) {
							return polynomial::detail::evaluate_native_at_rectangle(
									source_polynomial, boundary->boundary_point(),
									cover->source_owner()->source_nonzero_support);
						},
						cover->source_owner()->polynomial);
				REQUIRE(point_value.has_value());
				auto point_magnitude =
						polynomial::detail::rectangular::magnitude(*point_value);
				REQUIRE(point_magnitude.has_value());
				auto const expected_lower = point_magnitude->lower_unchecked();
				CHECK(arc.sample_lower() == expected_lower);
				found_nontrivial_lower =
						found_nontrivial_lower || expected_lower > Real{};

				auto const& working = Access::working(*cover);
				auto taylor_point = general::evaluate_taylor_point(
						working.coefficients(), working.first_exponent(),
						boundary->boundary_point(), boundary->center_root(),
						cover->geometry().radius(), working.taylor_context());
				REQUIRE(taylor_point.has_value());
				auto taylor_upper = adaptive::taylor_arc_upper(
						taylor_point->first, taylor_point->second,
						working.taylor_context().second_derivative_bound(),
						boundary->half_width());
				REQUIRE(taylor_upper.has_value());
				auto combined = general::with_upward_rounding(
						spectral::implementation::standard_rounding_control{},
						[&]() -> std::expected<Real, general::Failure> {
							using GeneralInterval = quest_qsvt::intervals::interval<Real>;
							auto const sum =
									*taylor_upper +
									GeneralInterval::point(working.disc_weighted_upper_bound());
							if (sum.is_empty() || !std::isfinite(sum.upper_unchecked())) {
								return std::unexpected(
										general::Failure::OutwardArithmeticFailure);
							}
							return sum.upper_unchecked();
						});
				REQUIRE(combined.has_value());
				auto const expected_upper = std::min(*combined, cover->global_upper());
				CHECK_FALSE(arc.unresolved());
				CHECK(arc.range_upper() == expected_upper);
				found_nontrivial_range =
						found_nontrivial_range || expected_upper < cover->global_upper();
			}
			CHECK(found_nontrivial_lower);
			CHECK(found_nontrivial_range);
			CHECK_FALSE(weak_source.expired());
		}
		CHECK(weak_source.expired());
	}

	SECTION("a strictly stronger canonical arc replaces the center witness") {
		auto problem = general_inconsistent_prepared_problem();
		auto const baseline = problem.native_lower_bound();
		auto const cap = problem.native_upper_bound();
		auto const arc_lower = std::midpoint(baseline, cap);
		REQUIRE(arc_lower > baseline);
		auto const* working_data = problem.working_coefficients().data();
		auto const* source_data = problem.source_owner().get();
		auto const cached_pi = problem.geometry().pi();
		auto indexed = make_indexed(problem, arc_lower);
		auto cover = commit_inconsistent(std::move(problem), std::move(indexed));
		REQUIRE(cover.has_value());
		CHECK(cover->arcs().size() == general_initial_grid);
		CHECK(cover->arc_capacity() == general_initial_grid);
		CHECK(cover->heap_capacity() == general_initial_grid);
		CHECK(cover->next_lineage() == general_initial_grid);
		CHECK(cover->global_upper() == cap);
		CHECK(cover->source_owner().get() == source_data);
		CHECK(general::same_general_interval(cover->geometry().pi(), cached_pi));
		CHECK(cover->working_coefficients().size() == general_active_count);
		CHECK(cover->working_coefficients().data() == working_data);
		CHECK(cover->working_basis() == polynomial::Basis::Monomial);
		CHECK(cover->first_exponent() == 0);
		REQUIRE(cover->converted_support());
		CHECK(cover->converted_support()->first_exponent() == 0);
		CHECK(cover->converted_support()->last_exponent() == 1);
		CHECK(cover->converted_support()->nonzero_count() == 2);
		REQUIRE(cover->retained_support());
		CHECK(cover->retained_support()->first_exponent() == 0);
		CHECK(cover->retained_support()->last_exponent() == 1);
		CHECK(cover->retained_support()->nonzero_count() == 2);
		auto const& witness = cover->historical_witness();
		CHECK(witness.kind() ==
		      polynomial::SupNormWitnessKind::DyadicBoundaryPoint);
		REQUIRE(witness.angle());
		CHECK(witness.angle()->numerator() == 14);
		CHECK(witness.angle()->denominator_power() == 4);
		CHECK(witness.angle()->lineage() == 7);
		CHECK(witness.magnitude_lower_bound() == arc_lower);
		CHECK(general::same_general_interval(
				witness.point().real(), cover->arcs()[7].physical_point().real()));
		CHECK(general::same_general_interval(
				witness.point().imaginary(),
				cover->arcs()[7].physical_point().imaginary()));
		CHECK(witness.point().real().contains(witness.display_point().real()));
		CHECK(witness.point().imaginary().contains(witness.display_point().imag()));
	}

	SECTION("a stronger baseline retains its center witness") {
		auto problem = general_inconsistent_prepared_problem();
		auto const baseline = problem.native_lower_bound();
		auto const baseline_witness = Access::native_witness(problem);
		auto indexed = make_indexed(problem, baseline / Real{2});
		auto cover = commit_inconsistent(std::move(problem), std::move(indexed));
		REQUIRE(cover.has_value());
		CHECK(cover->historical_witness().kind() ==
		      polynomial::SupNormWitnessKind::CenterPoint);
		CHECK(cover->historical_witness().magnitude_lower_bound() == baseline);
		CHECK(general::same_general_witness(cover->historical_witness(),
		                                    baseline_witness));
		CHECK_FALSE(cover->historical_witness().angle());
		CHECK(general::same_general_interval(
				cover->historical_witness().point().real(),
				baseline_witness.point().real()));
		CHECK(general::same_general_interval(
				cover->historical_witness().point().imaginary(),
				baseline_witness.point().imaginary()));
		CHECK(cover->historical_witness().display_point() ==
		      baseline_witness.display_point());
	}

	SECTION("an equal arc does not displace the older center witness") {
		auto problem = general_inconsistent_prepared_problem();
		auto const baseline = problem.native_lower_bound();
		auto const baseline_witness = Access::native_witness(problem);
		auto indexed = make_indexed(problem, baseline);
		auto cover = commit_inconsistent(std::move(problem), std::move(indexed));
		REQUIRE(cover.has_value());
		CHECK(cover->historical_witness().kind() ==
		      polynomial::SupNormWitnessKind::CenterPoint);
		CHECK(cover->historical_witness().magnitude_lower_bound() == baseline);
		CHECK(general::same_general_witness(cover->historical_witness(),
		                                    baseline_witness));
		CHECK_FALSE(cover->historical_witness().angle());
		CHECK(general::same_general_interval(
				cover->historical_witness().point().real(),
				baseline_witness.point().real()));
		CHECK(general::same_general_interval(
				cover->historical_witness().point().imaginary(),
				baseline_witness.point().imaginary()));
		CHECK(cover->historical_witness().display_point() ==
		      baseline_witness.display_point());
	}

	SECTION("initial assembly rejects inconsistent cover metadata") {
		auto reject = [&](Prepared problem, IndexedCover indexed,
		                  std::size_t plan_grid = general_initial_grid,
		                  std::size_t expected_grid = general_initial_grid) {
			auto planned = planned_transition(problem, plan_grid);
			auto expected_planned = planned_transition(problem, expected_grid);
			auto assembly =
					Access::assembly(std::move(problem), std::move(indexed),
					                 std::move(planned.first), expected_planned.second);
			auto rejected = Committer::initial_build(std::move(assembly));
			REQUIRE_FALSE(rejected.has_value());
			CHECK(rejected.error() == polynomial::SupNormFailure::InvalidEnclosure);
		};

		DYNAMIC_SECTION("noncanonical initial partition") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, problem.native_lower_bound());
			Access::replace_indexed_cell(indexed, 0, indexed.arcs()[1].cell());
			reject(std::move(problem), std::move(indexed));
		}
		DYNAMIC_SECTION("unresolved arc below the native cap") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, Real{});
			Access::replace_indexed_range_upper(
					indexed, general_initial_grid - 1,
					problem.native_upper_bound() / Real{2});
			Access::replace_indexed_unresolved(indexed, general_initial_grid - 1,
			                                   true);
			reject(std::move(problem), std::move(indexed));
		}
		DYNAMIC_SECTION("resolved arc above the native cap") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, problem.native_lower_bound());
			Access::replace_indexed_range_upper(
					indexed, 0, problem.native_upper_bound() + Real{1});
			reject(std::move(problem), std::move(indexed));
		}
		DYNAMIC_SECTION("finite native cap no longer matches its pending gap") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, problem.native_lower_bound());
			auto const changed = std::nextafter(
					problem.native_upper_bound(), std::numeric_limits<Real>::infinity());
			REQUIRE(std::isfinite(changed));
			Access::replace_native_upper(problem, changed);
			reject(std::move(problem), std::move(indexed));
		}
		for (auto const cap : {Real{-1}, std::numeric_limits<Real>::infinity()}) {
			DYNAMIC_SECTION("invalid native cap " << cap) {
				auto problem = general_inconsistent_prepared_problem();
				auto indexed = make_indexed(problem, problem.native_lower_bound());
				Access::replace_native_upper(problem, cap);
				reject(std::move(problem), std::move(indexed));
			}
		}
		DYNAMIC_SECTION("empty compact working polynomial") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, problem.native_lower_bound());
			auto empty = general_empty_trimmed_working();
			REQUIRE(empty.coefficients().empty());
			Access::replace_working(problem, std::move(empty));
			reject(std::move(problem), std::move(indexed));
		}
		DYNAMIC_SECTION("source-state support disagrees with the fingerprint") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, problem.native_lower_bound());
			using Complex = std::complex<Real>;
			auto foreign = polynomial::detail::make_input_state<Real>(
					polynomial::detail::DiscNormPolynomialVariant<Real>{
							polynomial::Chebyshev<Complex>{
									{Complex{1}, Complex{0.5, -0.25}, Complex{0.25}}}},
					std::complex<Real>{0.25, -0.5}, Real{1.25});
			REQUIRE(foreign.has_value());
			Access::replace_source_owner(problem, std::move(*foreign));
			reject(std::move(problem), std::move(indexed));
		}
		DYNAMIC_SECTION("working basis disagrees with the certificate") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, problem.native_lower_bound());
			Access::replace_working(problem, general_basis_mismatch_working());
			reject(std::move(problem), std::move(indexed));
		}
		DYNAMIC_SECTION("working first exponent and support disagree") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, problem.native_lower_bound());
			Access::replace_working(problem,
			                        general_first_exponent_mismatch_working());
			reject(std::move(problem), std::move(indexed));
		}
		DYNAMIC_SECTION("working K and retained support disagree") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, problem.native_lower_bound());
			Access::replace_working(problem, general_k_support_mismatch_working());
			reject(std::move(problem), std::move(indexed));
		}
		DYNAMIC_SECTION("working tail statistics disagree") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, problem.native_lower_bound());
			Access::replace_working(problem, general_tail_mismatch_working());
			reject(std::move(problem), std::move(indexed));
		}
		DYNAMIC_SECTION("fingerprint and geometry disagree") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, problem.native_lower_bound());
			auto foreign = Geometry::create({0.5, -0.5}, Real{1.25});
			REQUIRE(foreign.has_value());
			Access::replace_geometry(problem, std::move(*foreign));
			reject(std::move(problem), std::move(indexed));
		}
		DYNAMIC_SECTION("initial plan targets a different grid") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, problem.native_lower_bound());
			reject(std::move(problem), std::move(indexed), 16, 16);
		}
		DYNAMIC_SECTION("plan and expected snapshot disagree") {
			auto problem = general_inconsistent_prepared_problem();
			auto indexed = make_indexed(problem, problem.native_lower_bound());
			reject(std::move(problem), std::move(indexed), general_initial_grid, 16);
		}
	}
}

TEST_CASE(
		"General initial planning enforces the retained-span grid requirement",
		"[unit][supnorm][disc][general][cover][initial-grid][red]") {
	using Committer = general::GeneralCoverCommitter<Real>;
	using Prepared = general_engine::PreparedGeneralProblem<Real>;
	using Complex = std::complex<Real>;

	Eigen::VectorX<Complex> coefficients(10);
	for (auto index = Eigen::Index{}; index < coefficients.size(); ++index) {
		coefficients[index] = Complex{index % 2 == 0 ? 1.0 : -1.0, 0.0};
	}
	auto source = polynomial::detail::make_input_state<Real>(
			polynomial::detail::DiscNormPolynomialVariant<Real>{
					polynomial::Chebyshev<Complex>{std::move(coefficients)}},
			Complex{0.25, -0.5}, Real{1.25});
	REQUIRE(source.has_value());
	auto owner = std::move(*source);
	auto const metadata = general_source_metadata(owner);

	auto options = polynomial::SupNormOptions<Real>{};
	options.absolute_tolerance = Real{};
	options.relative_tolerance = Real{};
	options.minimum_grid_size = 16;
	options.maximum_grid_size =
			std::bit_floor(std::numeric_limits<std::size_t>::max());
	options.maximum_arc_count = std::numeric_limits<std::size_t>::max();
	options.maximum_refinements = std::numeric_limits<std::size_t>::max();
	options.maximum_adaptive_work = std::numeric_limits<std::size_t>::max();
	options.maximum_workspace_bytes = std::numeric_limits<std::size_t>::max();
	auto config = polynomial::SupNormConfig<Real>::create(options);
	REQUIRE(config.has_value());

	polynomial::detail::DiscNormWorkLedger ledger;
	auto outcome = general_engine::stage_general_preparation(
			std::move(owner), metadata, &ledger, *config);
	REQUIRE(outcome.has_value());
	REQUIRE(std::holds_alternative<Prepared>(*outcome));
	auto problem = std::get<Prepared>(std::move(*outcome));
	auto const& certificate = problem.preparation_certificate();
	REQUIRE(certificate.committed_snapshot());
	auto const& retained_support =
			certificate.fingerprint().support().retained_nonzero_support();
	auto required =
			polynomial::detail::report_validation::initial_grid_requirement(
					retained_support, config->minimum_grid_size());
	REQUIRE(required.has_value());
	CHECK(*required == 64);

	auto undersized = Committer::plan_initial_build(
			certificate.fingerprint(), *certificate.committed_snapshot(),
			config->minimum_grid_size());
	CHECK_FALSE(undersized.has_value());
	if (!undersized) {
		CHECK(undersized.error() == polynomial::SupNormFailure::InvalidEnclosure);
	}
	auto oversized = Committer::plan_initial_build(
			certificate.fingerprint(), *certificate.committed_snapshot(),
			*required * 2);
	CHECK_FALSE(oversized.has_value());
	if (!oversized) {
		CHECK(oversized.error() == polynomial::SupNormFailure::InvalidEnclosure);
	}
	auto canonical = Committer::plan_initial_build(
			certificate.fingerprint(), *certificate.committed_snapshot(), *required);
	REQUIRE(canonical.has_value());
	REQUIRE(canonical->cover());
	CHECK(canonical->cover()->initial_grid_size == *required);
}

TEST_CASE("General cover plans exact initial and one-parent accounting",
          "[unit][supnorm][disc][general][cover][accounting][red]") {
	using Arc = general_engine::Arc<Real>;
	using PendingChild = general_engine::PendingChild<Real>;
	using Committer = general::GeneralCoverCommitter<Real>;
	using Requirement = general::GeneralResourceRequirement;
	using Rectangle = polynomial::ComplexRectangle<Real>;
	auto fingerprint_working = general_trimmed_working();
	auto const fingerprint = general_cover_fingerprint(fingerprint_working);
	auto const retained = general_prepared_snapshot();
	auto const working_bytes = general_active_count * sizeof(Rectangle);
	REQUIRE(general::valid_general_fingerprint(fingerprint));
	REQUIRE(general::valid_general_snapshot(retained, fingerprint));
	auto below_minimum = Committer::plan_initial_build(fingerprint, retained,
	                                                   general_initial_grid / 2);
	CHECK_FALSE(below_minimum.has_value());

	{
		auto from_empty = general_engine::grown_capacity(0, 1);
		REQUIRE(from_empty.has_value());
		CHECK(*from_empty == 1);
		auto odd = general_engine::grown_capacity(5, 6);
		REQUIRE(odd.has_value());
		CHECK(*odd == 7);
		auto required_dominates = general_engine::grown_capacity(8, 20);
		REQUIRE(required_dominates.has_value());
		CHECK(*required_dominates == 20);
		auto unchanged = general_engine::grown_capacity(12, 11);
		REQUIRE(unchanged.has_value());
		CHECK(*unchanged == 12);
		auto exact = general_engine::grown_capacity(12, 12);
		REQUIRE(exact.has_value());
		CHECK(*exact == 12);
		auto grown = general_engine::grown_capacity(8, 9);
		REQUIRE(grown.has_value());
		CHECK(*grown == 12);
		auto endpoint = general_engine::grown_capacity(
				std::numeric_limits<std::size_t>::max() - 1,
				std::numeric_limits<std::size_t>::max());
		REQUIRE(endpoint.has_value());
		CHECK(*endpoint == std::numeric_limits<std::size_t>::max());
	}

	{
		auto const maximum = std::numeric_limits<std::size_t>::max();
		auto const bytes_per_slot = sizeof(Arc) + sizeof(std::size_t);
		auto const capacity = (maximum - working_bytes) / bytes_per_slot;
		REQUIRE(capacity != 0);
		REQUIRE(capacity <= maximum - 16);
		auto const arc_bytes = capacity * sizeof(Arc);
		auto const heap_bytes = capacity * sizeof(std::size_t);
		auto const exact_live_bytes = working_bytes + arc_bytes + heap_bytes;
		auto const overflow_retained = general::GeneralLedgerSnapshot{
				.work = {.total_work_units = capacity,
				         .adaptive_work_units = capacity,
				         .arcs_constructed = capacity,
				         .initial_grid_size = general_initial_grid,
				         .final_grid_size = general_initial_grid,
				         .largest_grid_size = general_initial_grid,
				         .current_live_arcs = capacity,
				         .peak_live_arcs = capacity},
				.memory = {.source_coefficient_payload_bytes =
				               fingerprint.source_coefficient_payload_bytes(),
				           .logical_workspace_peak_bytes = exact_live_bytes,
				           .prepared_coefficient_bytes =
				               fingerprint.prepared_coefficient_peak_bytes(),
				           .arc_pool_bytes = arc_bytes,
				           .heap_id_bytes = heap_bytes,
				           .transition_index_bytes = general_source_count},
				.stage = general::GeneralStage::LiveCover,
				.current_live_arcs = capacity,
				.arc_pool_capacity = capacity,
				.heap_capacity = capacity,
				.working_storage_bytes = working_bytes,
				.historical_peak_bytes = exact_live_bytes};
		REQUIRE(general::valid_general_snapshot(overflow_retained, fingerprint));
		REQUIRE(general::general_snapshot_within_caps(overflow_retained,
		                                              fingerprint.config()));
		auto overflow =
				Committer::plan_direct_batch(fingerprint, overflow_retained);
		REQUIRE_FALSE(overflow.has_value());
		CHECK(overflow.error() == polynomial::SupNormFailure::AccountingOverflow);
	}

	auto initial_plan = Committer::plan_initial_build(fingerprint, retained,
	                                                  general_initial_grid);
	REQUIRE(initial_plan.has_value());
	CHECK(initial_plan->kind() == general::GeneralPlanKind::InitialBuild);
	CHECK(initial_plan->work().coefficient_scans == 0);
	CHECK(initial_plan->work().native_recurrence_steps == 24);
	CHECK(initial_plan->work().point_evaluations == 8);
	CHECK(initial_plan->work().interval_operations == 8);
	CHECK(initial_plan->work().gap_interval_operations == 3);
	CHECK(initial_plan->work().exact_geometry_proofs == 0);
	CHECK(initial_plan->work().arcs_constructed == 8);
	CHECK(initial_plan->work().arcs_evaluated == 8);
	CHECK(initial_plan->work().arc_refinements == 0);
	REQUIRE(initial_plan->cover());
	auto const& initial_projection = *initial_plan->cover();
	auto const initial_arc_bytes = general_initial_grid * sizeof(Arc);
	auto const initial_heap_bytes = general_initial_grid * sizeof(std::size_t);
	auto const initial_phase =
			working_bytes + initial_arc_bytes + initial_heap_bytes;
	auto const initial_peak =
			std::max(retained.historical_peak_bytes, initial_phase);
	CHECK(initial_projection.initial_grid_size == general_initial_grid);
	CHECK(initial_projection.final_grid_size == general_initial_grid);
	CHECK(initial_projection.largest_grid_size == general_initial_grid);
	CHECK(initial_projection.current_live_arcs == general_initial_grid);
	CHECK(initial_projection.peak_live_arcs == general_initial_grid);
	CHECK(initial_projection.arc_pool_capacity == general_initial_grid);
	CHECK(initial_projection.heap_capacity == general_initial_grid);
	CHECK(initial_projection.logical_workspace_peak_bytes == initial_peak);
	CHECK(initial_projection.arc_pool_bytes == initial_arc_bytes);
	CHECK(initial_projection.heap_id_bytes == initial_heap_bytes);
	CHECK(initial_projection.pending_child_bytes == 0);
	CHECK(initial_projection.transition_index_bytes == general_source_count);

	auto initial = general::implementation::expected_general_transition(
			general::GeneralAction::InitialBuild, fingerprint, *initial_plan,
			retained);
	REQUIRE(initial.has_value());
	CHECK(initial->work.total_work_units == 59);
	CHECK(initial->work.adaptive_work_units == 56);
	CHECK(initial->work.interval_operations == 11);
	CHECK(initial->work.adaptive_interval_operations == 8);
	CHECK(initial->work.fft_twiddles == 0);
	CHECK(initial->work.fft_butterflies == 0);
	CHECK(initial->work.uniform_rebuilds == 0);
	CHECK(initial->memory.fft_buffer_bytes == 0);
	CHECK(initial->memory.fft_scratch_bytes == 0);
	CHECK(initial->memory.twiddle_table_bytes == 0);
	auto initial_requirements =
			general::implementation::canonical_resource_requirements(
					general::GeneralAction::InitialBuild, retained, *initial);
	REQUIRE(initial_requirements.has_value());
	CHECK((*initial_requirements)[0] ==
	      std::optional{Requirement{initial_peak, initial_peak}});
	CHECK((*initial_requirements)[1] ==
	      std::optional{Requirement{general_initial_grid, general_initial_grid}});
	CHECK((*initial_requirements)[2] ==
	      std::optional{Requirement{general_initial_grid, general_initial_grid}});
	CHECK_FALSE((*initial_requirements)[3]);
	CHECK((*initial_requirements)[4] == std::optional{Requirement{56, 56}});

	auto direct_plan = Committer::plan_direct_batch(fingerprint, *initial);
	REQUIRE(direct_plan.has_value());
	CHECK(direct_plan->kind() == general::GeneralPlanKind::DirectBatch);
	CHECK(direct_plan->work().coefficient_scans == 0);
	CHECK(direct_plan->work().native_recurrence_steps == 6);
	CHECK(direct_plan->work().point_evaluations == 2);
	CHECK(direct_plan->work().interval_operations == 2);
	CHECK(direct_plan->work().gap_interval_operations == 3);
	CHECK(direct_plan->work().exact_geometry_proofs == 0);
	CHECK(direct_plan->work().arcs_constructed == 2);
	CHECK(direct_plan->work().arcs_evaluated == 2);
	CHECK(direct_plan->work().arc_refinements == 1);
	REQUIRE(direct_plan->cover());
	auto const& direct_projection = *direct_plan->cover();
	auto const staged_live = general_initial_grid + 2;
	auto const committed_live = general_initial_grid + 1;
	auto const grown_capacity = general_initial_grid + (general_initial_grid / 2);
	auto const new_arc_bytes = grown_capacity * sizeof(Arc);
	auto const new_heap_bytes = grown_capacity * sizeof(std::size_t);
	auto const old_cover_bytes = initial_arc_bytes + initial_heap_bytes;
	auto const direct_phase = working_bytes + new_arc_bytes + new_heap_bytes +
	                          (2 * sizeof(PendingChild)) + sizeof(std::size_t) +
	                          old_cover_bytes;
	auto const direct_peak =
			std::max(initial->historical_peak_bytes, direct_phase);
	CHECK(direct_projection.initial_grid_size == general_initial_grid);
	CHECK(direct_projection.final_grid_size == general_initial_grid);
	CHECK(direct_projection.largest_grid_size == general_initial_grid);
	CHECK(direct_projection.current_live_arcs == committed_live);
	CHECK(direct_projection.peak_live_arcs == staged_live);
	CHECK(direct_projection.arc_pool_capacity == grown_capacity);
	CHECK(direct_projection.heap_capacity == grown_capacity);
	CHECK(direct_projection.logical_workspace_peak_bytes == direct_peak);
	CHECK(direct_projection.arc_pool_bytes == new_arc_bytes);
	CHECK(direct_projection.heap_id_bytes == new_heap_bytes);
	CHECK(direct_projection.pending_child_bytes == 2 * sizeof(PendingChild));
	CHECK(direct_projection.transition_index_bytes ==
	      std::max(general_source_count, sizeof(std::size_t)));

	auto direct = general::implementation::expected_general_transition(
			general::GeneralAction::DirectBatch, fingerprint, *direct_plan, *initial);
	REQUIRE(direct.has_value());
	CHECK(direct->work.total_work_units == 77);
	CHECK(direct->work.adaptive_work_units == 71);
	CHECK(direct->work.interval_operations == 16);
	CHECK(direct->work.adaptive_interval_operations == 10);
	CHECK(direct->work.current_live_arcs == committed_live);
	CHECK(direct->work.peak_live_arcs == staged_live);
	CHECK(direct->work.fft_twiddles == 0);
	CHECK(direct->work.fft_butterflies == 0);
	CHECK(direct->work.uniform_rebuilds == 0);
	CHECK(direct->memory.fft_buffer_bytes == 0);
	CHECK(direct->memory.fft_scratch_bytes == 0);
	CHECK(direct->memory.twiddle_table_bytes == 0);
	auto direct_requirements =
			general::implementation::canonical_resource_requirements(
					general::GeneralAction::DirectBatch, *initial, *direct);
	REQUIRE(direct_requirements.has_value());
	CHECK((*direct_requirements)[0] ==
	      std::optional{Requirement{direct_peak, direct_peak}});
	CHECK((*direct_requirements)[1] ==
	      std::optional{Requirement{staged_live, staged_live}});
	CHECK_FALSE((*direct_requirements)[2]);
	CHECK((*direct_requirements)[3] == std::optional{Requirement{1, 1}});
	CHECK((*direct_requirements)[4] == std::optional{Requirement{71, 71}});

	// The public ledger has no relocation or heap-operation counter. One
	// arc_refinements event therefore subsumes the deterministic indexed-topology
	// work; arc construction/evaluation remain charged independently.
	auto no_growth_plan = Committer::plan_direct_batch(fingerprint, *direct);
	REQUIRE(no_growth_plan.has_value());
	REQUIRE(no_growth_plan->cover());
	auto const& no_growth_projection = *no_growth_plan->cover();
	auto const no_growth_staged = committed_live + 2;
	auto const no_growth_committed = committed_live + 1;
	auto const no_growth_phase = working_bytes + new_arc_bytes + new_heap_bytes +
	                             (2 * sizeof(PendingChild)) + sizeof(std::size_t);
	auto const no_growth_peak =
			std::max(direct->historical_peak_bytes, no_growth_phase);
	CHECK(no_growth_phase < direct_phase);
	CHECK(no_growth_projection.current_live_arcs == no_growth_committed);
	CHECK(no_growth_projection.peak_live_arcs == no_growth_staged);
	CHECK(no_growth_projection.arc_pool_capacity == grown_capacity);
	CHECK(no_growth_projection.heap_capacity == grown_capacity);
	CHECK(no_growth_projection.logical_workspace_peak_bytes == no_growth_peak);
	CHECK(no_growth_projection.arc_pool_bytes == new_arc_bytes);
	CHECK(no_growth_projection.heap_id_bytes == new_heap_bytes);
	CHECK(no_growth_projection.pending_child_bytes == 2 * sizeof(PendingChild));
	CHECK(no_growth_projection.transition_index_bytes ==
	      std::max(general_source_count, sizeof(std::size_t)));

	auto no_growth = general::implementation::expected_general_transition(
			general::GeneralAction::DirectBatch, fingerprint, *no_growth_plan,
			*direct);
	REQUIRE(no_growth.has_value());
	CHECK(no_growth->work.total_work_units == 95);
	CHECK(no_growth->work.adaptive_work_units == 86);
	CHECK(no_growth->work.interval_operations == 21);
	CHECK(no_growth->work.adaptive_interval_operations == 12);
	CHECK(no_growth->work.arc_refinements == 2);
	CHECK(no_growth->work.current_live_arcs == no_growth_committed);
	CHECK(no_growth->work.peak_live_arcs == no_growth_staged);
	auto no_growth_requirements =
			general::implementation::canonical_resource_requirements(
					general::GeneralAction::DirectBatch, *direct, *no_growth);
	REQUIRE(no_growth_requirements.has_value());
	CHECK((*no_growth_requirements)[0] ==
	      std::optional{Requirement{no_growth_peak, no_growth_peak}});
	CHECK((*no_growth_requirements)[1] ==
	      std::optional{Requirement{no_growth_staged, no_growth_staged}});
	CHECK_FALSE((*no_growth_requirements)[2]);
	CHECK((*no_growth_requirements)[3] == std::optional{Requirement{2, 2}});
	CHECK((*no_growth_requirements)[4] == std::optional{Requirement{86, 86}});

	auto approach_boundary_plan =
			Committer::plan_direct_batch(fingerprint, *no_growth);
	REQUIRE(approach_boundary_plan.has_value());
	auto approach_boundary = general::implementation::expected_general_transition(
			general::GeneralAction::DirectBatch, fingerprint, *approach_boundary_plan,
			*no_growth);
	REQUIRE(approach_boundary.has_value());
	REQUIRE(approach_boundary->current_live_arcs == 11);
	REQUIRE(approach_boundary->arc_pool_capacity == 12);
	REQUIRE(approach_boundary->heap_capacity == 12);

	auto capacity_boundary_plan =
			Committer::plan_direct_batch(fingerprint, *approach_boundary);
	REQUIRE(capacity_boundary_plan.has_value());
	REQUIRE(capacity_boundary_plan->cover());
	auto const& capacity_boundary = *capacity_boundary_plan->cover();
	CHECK(capacity_boundary.current_live_arcs == 12);
	CHECK(capacity_boundary.peak_live_arcs == 13);
	CHECK(capacity_boundary.arc_pool_capacity == 12);
	CHECK(capacity_boundary.heap_capacity == 12);
	CHECK(capacity_boundary.pending_child_bytes == 2 * sizeof(PendingChild));
	auto boundary_committed =
			general::implementation::expected_general_transition(
					general::GeneralAction::DirectBatch, fingerprint,
					*capacity_boundary_plan, *approach_boundary);
	REQUIRE(boundary_committed.has_value());
	CHECK(general::valid_general_transition(
			general::GeneralAction::DirectBatch, fingerprint, *capacity_boundary_plan,
			*approach_boundary, std::nullopt, *boundary_committed, std::nullopt));
}
#endif

#if defined(QSP_DISC_NORM_TRANSITION_FINALIZATION_INPUT_TESTS)
TEST_CASE("General loop-head preflight selects one routing disposition",
          "[unit][supnorm][disc][general][direct][preflight][disposition]") {
	using Access = general_engine::GeneralCoverTestAccess<Real>;
	using Assembly = general_engine::DirectCoverAssembly<Real>;
	using Builder = general_engine::GeneralDirectCoverBuilder<Real>;
	using Committer = general::GeneralCoverCommitter<Real>;
	using Cover = general_engine::Cover<Real>;
	using Token = general_engine::GeneralLoopHeadPreflight<Real>;
	using Failure = polynomial::SupNormFailure;
	using Plan = general::GeneralActionPlan;
	using Resource = polynomial::SupNormResourceEvidence;
	using Snapshot = general::GeneralLedgerSnapshot;
	using State = polynomial::detail::SupNormEnclosureState<Real>;
	using StateResult = std::expected<std::shared_ptr<State const>, Failure>;

	static_assert(!std::default_initializable<Assembly>);
	static_assert(!std::is_aggregate_v<Assembly>);
	static_assert(!std::copy_constructible<Assembly>);
	static_assert(std::movable<Assembly>);
	static_assert(!std::default_initializable<Builder>);
	static_assert(
			std::same_as<decltype(Builder::preflight(std::declval<Cover const&>())),
			             std::expected<Token, Failure>>);
	static_assert(
			std::same_as<decltype(Builder::build(
											 std::declval<Cover const&>(), std::declval<Token>(),
											 std::declval<Plan>(), std::declval<Snapshot>())),
			             std::expected<Assembly, Failure>>);
	static_assert(
			std::same_as<decltype(Committer::direct_batch(std::declval<Cover&>(),
			                                              std::declval<Assembly>())),
			             std::expected<void, Failure>>);
	static_assert(
			std::same_as<decltype(Committer::finalize_cover(std::declval<Cover&&>(),
			                                                std::declval<Token>())),
			             StateResult>);
	static_assert(std::same_as<decltype(Committer::rejected_direct_batch(
																 std::declval<Cover&&>(), std::declval<Token>(),
																 std::declval<Plan>(), std::declval<Snapshot>(),
																 std::declval<Resource>())),
	                           StateResult>);

	auto check_disposition =
			[&](Cover& cover, general_engine::GeneralLoopHeadDisposition expected) {
				auto const before = observe_general_cover(cover);
				auto preflight = Builder::preflight(cover);
				REQUIRE(preflight.has_value());
				CHECK(preflight->disposition() == expected);
				check_general_cover_unchanged(before, cover);
			};

	SECTION("a nonterminal gap is refinable") {
		auto cover = make_general_live_cover();
		check_disposition(cover,
		                  general_engine::GeneralLoopHeadDisposition::Refinable);
	}

	SECTION("a closed gap is certified") {
		auto cover = make_general_live_cover();
		seal_general_certified_head(cover);
		check_disposition(cover,
		                  general_engine::GeneralLoopHeadDisposition::Certified);
	}

	SECTION("an unsplittable top is a precision stall") {
		auto cover = make_general_live_cover();
		auto const top_id = cover.heap_order().front();
		auto const parent = cover.arcs()[top_id].cell();
		Access::replace_cover_top_cell(
				cover,
				adaptive::DyadicCell{parent.center_numerator(), 62, parent.lineage()});
		check_disposition(
				cover, general_engine::GeneralLoopHeadDisposition::PrecisionStall);
	}
}

TEST_CASE("General precision stall finalization seals only report work",
          "[unit][supnorm][disc][general][runner][precision][report][red]") {
	using Access = general_engine::GeneralCoverTestAccess<Real>;
	using Builder = general_engine::GeneralDirectCoverBuilder<Real>;
	using Committer = general::GeneralCoverCommitter<Real>;
	using Cover = general_engine::Cover<Real>;
	using Failure = polynomial::SupNormFailure;
	using Token = general_engine::GeneralLoopHeadPreflight<Real>;
	using State = polynomial::detail::SupNormEnclosureState<Real>;
	using Result = std::expected<std::shared_ptr<State const>, Failure>;

	static_assert(
			std::same_as<decltype(Committer::finalize_cover(std::declval<Cover&&>(),
			                                                std::declval<Token>())),
			             Result>);
	static_assert(std::same_as<decltype(general_engine::run_general_cover(
																 std::declval<Cover&&>())),
	                           Result>);

	auto make_stalled_cover = []() -> Cover {
		auto cover = make_general_live_cover();
		auto const top_id = cover.heap_order().front();
		auto const parent = cover.arcs()[top_id].cell();
		Access::replace_cover_top_cell(
				cover,
				adaptive::DyadicCell{parent.center_numerator(), 62, parent.lineage()});
		return cover;
	};

	auto cover = make_stalled_cover();
	auto const before = observe_general_cover(cover);
	auto preflight = Builder::preflight(cover);
	REQUIRE(preflight.has_value());
	REQUIRE(preflight->disposition() ==
	        general_engine::GeneralLoopHeadDisposition::PrecisionStall);
	check_general_cover_unchanged(before, cover);
	REQUIRE(before.certificate.committed.has_value());
	CHECK(general::same_general_ledger(before.certificate.snapshot,
	                                   *before.certificate.committed));
	CHECK(general::same_general_ledger(before.certificate.report_base,
	                                   *before.certificate.committed));
	auto const witness = cover.historical_witness();
	auto const lower = witness.magnitude_lower_bound();
	auto const upper =
			std::min(cover.global_upper(),
			         cover.arcs()[cover.heap_order().front()].range_upper());
	REQUIRE(std::isfinite(lower));
	REQUIRE(std::isfinite(upper));
	REQUIRE(Real{} <= lower);
	REQUIRE(lower <= upper);
	auto gap = polynomial::SupNormGapCertificate<Real>::create(
			lower, upper, cover.certificate().fingerprint().config());
	REQUIRE(gap.has_value());
	REQUIRE_FALSE(gap->certified());

	auto const report_base = before.certificate.report_base;
	REQUIRE(report_base.work.total_work_units <=
	        std::numeric_limits<std::size_t>::max() - 3);
	REQUIRE(report_base.work.interval_operations <=
	        std::numeric_limits<std::size_t>::max() - 3);
	auto reported = report_base;
	reported.work.total_work_units += 3;
	reported.work.interval_operations += 3;
	auto const fingerprint = before.certificate.fingerprint;
	auto check_state = [&](State const& state) {
		CHECK(state.lower_bound == lower);
		CHECK(state.upper_bound == upper);
		CHECK(state.center == fingerprint.center());
		CHECK(state.radius == fingerprint.radius());
		CHECK(state.rigor == polynomial::SupNormRigor::OutwardRounded);
		CHECK(state.termination == polynomial::SupNormTermination::PrecisionStall);
		CHECK_FALSE(state.analytic_method.has_value());
		CHECK(general::same_general_support(state.support, fingerprint.support()));
		CHECK(general::same_general_tail(state.tail, fingerprint.tail()));
		REQUIRE(state.witness.has_value());
		CHECK(general::same_general_witness(*state.witness, witness));
		CHECK(general::same_general_work(state.work, reported.work));
		CHECK(general::same_general_memory(state.memory, reported.memory));
		CHECK_FALSE(state.resource_evidence.has_value());
		REQUIRE(state.gap_certificate.has_value());
		CHECK(general::same_general_gap(*state.gap_certificate, *gap));
		CHECK(general::same_general_config(state.config, fingerprint.config()));
		CHECK(state.work.total_work_units() ==
		      report_base.work.total_work_units + 3);
		CHECK(state.work.interval_operations() ==
		      report_base.work.interval_operations + 3);
		CHECK(state.work.adaptive_work_units() ==
		      report_base.work.adaptive_work_units);
		CHECK(state.work.adaptive_interval_operations() ==
		      report_base.work.adaptive_interval_operations);
	};

	auto finalized =
			Committer::finalize_cover(std::move(cover), std::move(*preflight));
	REQUIRE(finalized.has_value());
	check_state(**finalized);

	auto runner_cover = make_stalled_cover();
	auto const runner_before = observe_general_cover(runner_cover);
	CHECK(general::same_general_ledger(runner_before.certificate.retained,
	                                   before.certificate.retained));
	CHECK(general::same_general_ledger(runner_before.certificate.report_base,
	                                   report_base));
	auto ran = general_engine::run_general_cover(std::move(runner_cover));
	REQUIRE(ran.has_value());
	check_state(**ran);
}
#endif

#if defined(QSP_DISC_NORM_COVER_STORAGE_ACCOUNTING_TESTS)
TEST_CASE("General one-parent commits grow once then preserve indexed storage",
          "[unit][supnorm][disc][general][direct][commit][heap][red]") {
	using Builder = general_engine::GeneralDirectCoverBuilder<Real>;
	using Committer = general::GeneralCoverCommitter<Real>;
	using Evaluator = general_engine::GeneralArcEvaluator<Real>;
	using Access = general_engine::GeneralCoverTestAccess<Real>;

	auto cover = make_general_live_cover();
	auto check_children = [&](adaptive::DyadicCell const& parent,
	                          std::size_t lineage_begin) {
		auto children =
				adaptive::split_dyadic_cell(parent, {lineage_begin, lineage_begin + 1});
		REQUIRE(children.has_value());
		CHECK(children->front().left() == parent.left());
		CHECK(children->front().right() == children->back().left());
		CHECK(children->back().right() == parent.right());
		CHECK(std::ranges::count(cover.arcs(), parent,
		                         &general_engine::Arc<Real>::cell) == 0);
		for (auto const& child : *children) {
			CHECK(std::ranges::count(cover.arcs(), child,
			                         &general_engine::Arc<Real>::cell) == 1);
		}
		auto lineages = std::vector<std::uint64_t>{};
		lineages.reserve(cover.arcs().size());
		std::ranges::transform(
				cover.arcs(), std::back_inserter(lineages),
				[](auto const& arc) { return arc.cell().lineage(); });
		std::ranges::sort(lineages);
		CHECK(std::ranges::adjacent_find(lineages) == lineages.end());
	};

	auto commit_once = [&](bool must_grow) {
		auto const before = observe_general_cover(cover);
		auto const parent_id = cover.heap_order().front();
		auto const parent = cover.arcs()[parent_id].cell();
		auto const old_size = cover.arcs().size();
		auto const lineage_begin = cover.next_lineage();
		auto const previous_witness = cover.historical_witness();
		auto child_cells =
				adaptive::split_dyadic_cell(parent, {lineage_begin, lineage_begin + 1});
		REQUIRE(child_cells.has_value());
		auto expected_left = Evaluator::evaluate(
				*cover.source_owner(), Access::working(cover), cover.geometry(),
				cover.global_upper(), child_cells->front());
		auto expected_right = Evaluator::evaluate(
				*cover.source_owner(), Access::working(cover), cover.geometry(),
				cover.global_upper(), child_cells->back());
		REQUIRE(expected_left.has_value());
		REQUIRE(expected_right.has_value());
		REQUIRE(cover.certificate().committed_snapshot());
		auto const retained = *cover.certificate().committed_snapshot();
		auto planned = plan_general_direct(cover);
		CHECK(planned.expected.work.total_work_units ==
		      retained.work.total_work_units + 18);
		CHECK(planned.expected.work.adaptive_work_units ==
		      retained.work.adaptive_work_units + 15);
		CHECK(planned.expected.work.interval_operations ==
		      retained.work.interval_operations + 5);
		CHECK(planned.expected.work.adaptive_interval_operations ==
		      retained.work.adaptive_interval_operations + 2);

		auto preflight = Builder::preflight(cover);
		REQUIRE(preflight.has_value());
		REQUIRE(preflight->disposition() ==
		        general_engine::GeneralLoopHeadDisposition::Refinable);
		check_general_cover_unchanged(before, cover);
		auto assembly = Builder::build(cover, std::move(*preflight),
		                               std::move(planned.plan), planned.expected);
		REQUIRE(assembly.has_value());
		check_general_cover_unchanged(before, cover);

		auto committed = Committer::direct_batch(cover, std::move(*assembly));
		REQUIRE(committed.has_value());
		CHECK(cover.arcs().size() == before.arcs.size() + 1);
		CHECK(cover.next_lineage() == lineage_begin + 2);
		CHECK(cover.source_owner().get() == before.source);
		CHECK(cover.working_coefficients().data() == before.working);
		if (must_grow) {
			CHECK(cover.arc_capacity() == 12);
			CHECK(cover.heap_capacity() == 12);
			CHECK(cover.arcs().data() != before.arc_storage);
			CHECK(cover.heap_order().data() != before.heap_storage);
		} else {
			CHECK(cover.arc_capacity() == before.arc_capacity);
			CHECK(cover.heap_capacity() == before.heap_capacity);
			CHECK(cover.arcs().data() == before.arc_storage);
			CHECK(cover.heap_order().data() == before.heap_storage);
		}
		check_children(parent, lineage_begin);
		REQUIRE(parent_id < old_size);
		REQUIRE(old_size < cover.arcs().size());
		check_general_arc_contents(cover.arcs()[parent_id], *expected_left);
		check_general_arc_contents(cover.arcs()[old_size], *expected_right);
		for (auto id = std::size_t{}; id < old_size; ++id) {
			if (id != parent_id) {
				check_general_arc_contents(cover.arcs()[id], before.arcs[id]);
			}
		}
		check_general_heap_integrity(cover);
		CHECK(cover.historical_witness().magnitude_lower_bound() >=
		      previous_witness.magnitude_lower_bound());

		auto const& certificate = cover.certificate();
		CHECK(certificate.action() == general::GeneralAction::DirectBatch);
		CHECK(certificate.action_plan().kind() ==
		      general::GeneralPlanKind::DirectBatch);
		CHECK_FALSE(certificate.finalized());
		CHECK_FALSE(certificate.prospective_snapshot());
		CHECK_FALSE(certificate.rejected_resource());
		CHECK(general::same_general_ledger(certificate.retained_snapshot(),
		                                   retained));
		REQUIRE(certificate.committed_snapshot());
		CHECK(general::same_general_ledger(*certificate.committed_snapshot(),
		                                   planned.expected));
		CHECK(
				general::same_general_ledger(certificate.snapshot(), planned.expected));
		CHECK(general::same_general_ledger(certificate.report_base_snapshot(),
		                                   planned.expected));
	};

	auto const initial_witness = cover.historical_witness();
	commit_once(true);
	CHECK(cover.historical_witness().magnitude_lower_bound() >
	      initial_witness.magnitude_lower_bound());
	commit_once(false);
}
#endif

#if defined(QSP_DISC_NORM_TRANSITION_FINALIZATION_INPUT_TESTS)
TEST_CASE("General refinable witness ties retain the older provenance",
          "[unit][supnorm][disc][general][direct][witness][tie][red]") {
	using Access = general_engine::GeneralCoverTestAccess<Real>;
	using Builder = general_engine::GeneralDirectCoverBuilder<Real>;
	using Evaluator = general_engine::GeneralArcEvaluator<Real>;

	auto cover = make_general_live_cover();
	auto const parent_id = cover.heap_order().front();
	auto const parent = cover.arcs()[parent_id].cell();
	auto const appended_id = cover.arcs().size();
	auto children = adaptive::split_dyadic_cell(
			parent, {cover.next_lineage(), cover.next_lineage() + 1});
	REQUIRE(children.has_value());
	auto left = Evaluator::evaluate(*cover.source_owner(), Access::working(cover),
	                                cover.geometry(), cover.global_upper(),
	                                children->front());
	auto right = Evaluator::evaluate(*cover.source_owner(),
	                                 Access::working(cover), cover.geometry(),
	                                 cover.global_upper(), children->back());
	REQUIRE(left.has_value());
	REQUIRE(right.has_value());
	auto const tied_lower = std::max(left->sample_lower(), right->sample_lower());
	auto const center = cover.certificate().fingerprint().center();
	auto const older = polynomial::SupNormWitness<Real>::center_point(
			polynomial::ComplexRectangle<Real>{Interval::point(center.real()),
			                                   Interval::point(center.imag())},
			center, tied_lower);
	Access::replace_cover_historical_witness(cover, older);
	auto preflight = Builder::preflight(cover);
	REQUIRE(preflight.has_value());
	REQUIRE(preflight->disposition() ==
	        general_engine::GeneralLoopHeadDisposition::Refinable);

	commit_general_direct_once(cover);

	REQUIRE(parent_id < cover.arcs().size());
	REQUIRE(appended_id < cover.arcs().size());
	CHECK(std::max(cover.arcs()[parent_id].sample_lower(),
	               cover.arcs()[appended_id].sample_lower()) ==
	      older.magnitude_lower_bound());
	CHECK(general::same_general_witness(cover.historical_witness(), older));
	CHECK(cover.historical_witness().kind() ==
	      polynomial::SupNormWitnessKind::CenterPoint);
}

TEST_CASE("General loop-head dispositions reject the wrong consumer atomically",
          "[unit][supnorm][disc][general][direct][preflight][routing]") {
	using Access = general_engine::GeneralCoverTestAccess<Real>;
	using Builder = general_engine::GeneralDirectCoverBuilder<Real>;
	using Committer = general::GeneralCoverCommitter<Real>;
	using Disposition = general_engine::GeneralLoopHeadDisposition;
	using Failure = polynomial::SupNormFailure;

	auto reject_build = [&](general_engine::Cover<Real>& cover,
	                        Disposition expected_disposition) {
		auto const before = observe_general_cover(cover);
		auto preflight = Builder::preflight(cover);
		REQUIRE(preflight.has_value());
		REQUIRE(preflight->disposition() == expected_disposition);
		auto planned = plan_general_direct(cover);
		auto rejected = Builder::build(cover, std::move(*preflight),
		                               std::move(planned.plan), planned.expected);
		REQUIRE_FALSE(rejected.has_value());
		CHECK(rejected.error() == Failure::InvalidEnclosure);
		check_general_cover_unchanged(before, cover);
	};

	SECTION("certified preflight cannot stage children") {
		auto cover = make_general_live_cover();
		seal_general_certified_head(cover);
		reject_build(cover, Disposition::Certified);
	}

	SECTION("precision-stalled preflight cannot stage children") {
		auto cover = make_general_live_cover();
		auto const top_id = cover.heap_order().front();
		auto const parent = cover.arcs()[top_id].cell();
		Access::replace_cover_top_cell(
				cover,
				adaptive::DyadicCell{parent.center_numerator(), 62, parent.lineage()});
		reject_build(cover, Disposition::PrecisionStall);
	}

	SECTION("refinable preflight cannot finalize a terminal report") {
		auto cover = make_general_live_cover();
		auto const before = observe_general_cover(cover);
		auto preflight = Builder::preflight(cover);
		REQUIRE(preflight.has_value());
		REQUIRE(preflight->disposition() == Disposition::Refinable);
		auto rejected =
				Committer::finalize_cover(std::move(cover), std::move(*preflight));
		REQUIRE_FALSE(rejected.has_value());
		CHECK(rejected.error() == Failure::InvalidEnclosure);
		check_general_cover_unchanged(before, cover);
	}
}

TEST_CASE("General direct build and commit reject stale transitions atomically",
          "[unit][supnorm][disc][general][direct][transition][rollback]") {
	using Builder = general_engine::GeneralDirectCoverBuilder<Real>;
	using Committer = general::GeneralCoverCommitter<Real>;
	using Failure = polynomial::SupNormFailure;

	SECTION("an initial-build plan cannot authorize direct children") {
		auto cover = make_general_live_cover();
		auto const before = observe_general_cover(cover);
		auto preflight = Builder::preflight(cover);
		REQUIRE(preflight.has_value());
		REQUIRE(preflight->disposition() ==
		        general_engine::GeneralLoopHeadDisposition::Refinable);
		auto const& certificate = cover.certificate();
		auto initial_plan = Committer::plan_initial_build(
				certificate.fingerprint(), certificate.retained_snapshot(),
				general_initial_grid);
		REQUIRE(initial_plan.has_value());
		auto initial_expected =
				general::implementation::expected_general_transition(
						general::GeneralAction::InitialBuild, certificate.fingerprint(),
						*initial_plan, certificate.retained_snapshot());
		REQUIRE(initial_expected.has_value());
		auto rejected = Builder::build(cover, std::move(*preflight),
		                               std::move(*initial_plan), *initial_expected);
		REQUIRE_FALSE(rejected.has_value());
		CHECK(rejected.error() == Failure::InvalidEnclosure);
		check_general_cover_unchanged(before, cover);
	}

	SECTION("an inconsistent prospective snapshot is rejected before staging") {
		auto cover = make_general_live_cover();
		auto const before = observe_general_cover(cover);
		auto preflight = Builder::preflight(cover);
		REQUIRE(preflight.has_value());
		REQUIRE(preflight->disposition() ==
		        general_engine::GeneralLoopHeadDisposition::Refinable);
		auto planned = plan_general_direct(cover);
		++planned.expected.work.total_work_units;
		auto rejected = Builder::build(cover, std::move(*preflight),
		                               std::move(planned.plan), planned.expected);
		REQUIRE_FALSE(rejected.has_value());
		CHECK(rejected.error() == Failure::InvalidEnclosure);
		check_general_cover_unchanged(before, cover);
	}

	SECTION("a preflight becomes stale across a no-growth transition") {
		auto cover = make_general_live_cover();
		commit_general_direct_once(cover);
		REQUIRE(cover.arcs().size() == general_initial_grid + 1);
		REQUIRE(cover.arc_capacity() == 12);
		REQUIRE(cover.heap_capacity() == 12);
		auto stale_preflight = Builder::preflight(cover);
		REQUIRE(stale_preflight.has_value());
		REQUIRE(stale_preflight->disposition() ==
		        general_engine::GeneralLoopHeadDisposition::Refinable);

		auto const arc_storage = cover.arcs().data();
		auto const heap_storage = cover.heap_order().data();
		auto current_preflight = Builder::preflight(cover);
		REQUIRE(current_preflight.has_value());
		REQUIRE(current_preflight->disposition() ==
		        general_engine::GeneralLoopHeadDisposition::Refinable);
		auto current_planned = plan_general_direct(cover);
		auto current_assembly = Builder::build(cover, std::move(*current_preflight),
		                                       std::move(current_planned.plan),
		                                       current_planned.expected);
		REQUIRE(current_assembly.has_value());
		REQUIRE(Committer::direct_batch(cover, std::move(*current_assembly))
		            .has_value());
		REQUIRE(general_engine::GeneralCoverTestAccess<Real>::valid_indexed_cover(
				cover));
		REQUIRE(cover.arcs().data() == arc_storage);
		REQUIRE(cover.heap_order().data() == heap_storage);
		auto const committed = observe_general_cover(cover);
		auto fresh_planned = plan_general_direct(cover);

		auto rejected =
				Builder::build(cover, std::move(*stale_preflight),
				               std::move(fresh_planned.plan), fresh_planned.expected);
		REQUIRE_FALSE(rejected.has_value());
		CHECK(rejected.error() == Failure::InvalidEnclosure);
		check_general_cover_unchanged(committed, cover);
	}

	SECTION("an assembly becomes stale across a no-growth transition") {
		auto cover = make_general_live_cover();
		commit_general_direct_once(cover);
		REQUIRE(cover.arcs().size() == general_initial_grid + 1);
		REQUIRE(cover.arc_capacity() == 12);
		REQUIRE(cover.heap_capacity() == 12);
		auto stale_preflight = Builder::preflight(cover);
		REQUIRE(stale_preflight.has_value());
		REQUIRE(stale_preflight->disposition() ==
		        general_engine::GeneralLoopHeadDisposition::Refinable);
		auto stale_planned = plan_general_direct(cover);
		auto stale_assembly =
				Builder::build(cover, std::move(*stale_preflight),
				               std::move(stale_planned.plan), stale_planned.expected);
		REQUIRE(stale_assembly.has_value());

		auto const arc_storage = cover.arcs().data();
		auto const heap_storage = cover.heap_order().data();
		auto current_preflight = Builder::preflight(cover);
		REQUIRE(current_preflight.has_value());
		REQUIRE(current_preflight->disposition() ==
		        general_engine::GeneralLoopHeadDisposition::Refinable);
		auto current_planned = plan_general_direct(cover);
		auto current_assembly = Builder::build(cover, std::move(*current_preflight),
		                                       std::move(current_planned.plan),
		                                       current_planned.expected);
		REQUIRE(current_assembly.has_value());
		REQUIRE(Committer::direct_batch(cover, std::move(*current_assembly))
		            .has_value());
		REQUIRE(general_engine::GeneralCoverTestAccess<Real>::valid_indexed_cover(
				cover));
		REQUIRE(cover.arcs().data() == arc_storage);
		REQUIRE(cover.heap_order().data() == heap_storage);
		auto const committed = observe_general_cover(cover);

		auto rejected = Committer::direct_batch(cover, std::move(*stale_assembly));
		REQUIRE_FALSE(rejected.has_value());
		CHECK(rejected.error() == Failure::InvalidEnclosure);
		check_general_cover_unchanged(committed, cover);
	}
}

TEST_CASE("Certified disc-norm input moves rvalue polynomial storage",
          "[unit][supnorm][disc][certified][foundation][input-move]") {
	using Complex = std::complex<double>;
	using Polynomial =
			polynomial::Polynomial<Complex, polynomial::Basis::Monomial>;
	Eigen::VectorX<Complex> coefficients(32);
	coefficients.setConstant(Complex{1.0, -0.5});
	Polynomial temporary{std::move(coefficients)};
	auto const expected = temporary.coeffs_dense().eval();
	auto moved = polynomial::make_certified_disc_norm_input(std::move(temporary),
	                                                        Complex{}, 1.0);
	REQUIRE(moved.has_value());
	CHECK(std::ranges::equal(moved->coefficients(), expected));

	Polynomial const lvalue{{Complex{2.0, 0.0}, Complex{-1.0, 0.25}}};
	auto copied =
			polynomial::make_certified_disc_norm_input(lvalue, Complex{}, 1.0);
	REQUIRE(copied.has_value());
	CHECK(std::ranges::equal(copied->coefficients(), lvalue.coeffs_dense()));
}
#endif
