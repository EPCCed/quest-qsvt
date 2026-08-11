#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <complex>
#include <limits>
#include <optional>
#include <ranges>
#include <utility>
#include <variant>

#include "disc_norm_impl.hpp"

namespace polynomial = qsp_tools::polynomial;

namespace {
using Real = double;
using Interval = quest_qsvt::intervals::interval<Real>;
using Candidate = polynomial::detail::SupNormEnclosureCandidate<Real>;
using ResourceSelector = polynomial::detail::DiscNormResourceSelector;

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

auto require_resource(std::expected<ResourceSelector::Decision,
                                    polynomial::SupNormFailure> result)
		-> polynomial::SupNormResourceEvidence {
	REQUIRE(result.has_value());
	REQUIRE(std::holds_alternative<polynomial::SupNormResourceEvidence>(*result));
	return std::get<polynomial::SupNormResourceEvidence>(std::move(*result));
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
			polynomial::SupNormSupportEvidence<Real>{polynomial::Basis::Monomial,
	                                             polynomial::Basis::Monomial,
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

}  // namespace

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

		auto forged_zero_completion = valid_candidate();
		forged_zero_completion.analytic_method =
				polynomial::SupNormAnalyticMethod::Zero;
		forged_zero_completion.support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Monomial,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 0},
				std::nullopt,
				std::nullopt,
				std::nullopt};
		forged_zero_completion.tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero, 0.0, true, 1, 0.0, 0.0};
		require_invalid(std::move(forged_zero_completion));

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
		auto grid = nonanalytic_candidate();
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
		CHECK(validate(refinement).has_value());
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
		CHECK(validate(live).has_value());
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

		auto forged_radial = valid_candidate();
		forged_radial.center = {2.0, 0.0};
		forged_radial.radius = 0.5;
		forged_radial.witness =
				polynomial::SupNormWitness<Real>::analytic_radial_outward(
						polynomial::ComplexRectangle<Real>{Interval::point(1.5),
		                                           Interval::point(0.0)},
						{1.5, 0.0}, 1.0);
		require_invalid(std::move(forged_radial));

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

		auto forged_snapshot_bytes = valid_candidate();
		forged_snapshot_bytes.memory = polynomial::SupNormMemoryEvidence{
				{.source_coefficient_payload_bytes = 4096,
		     .logical_workspace_peak_bytes = 0}};
		require_invalid(std::move(forged_snapshot_bytes));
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
