#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <complex>
#include <concepts>
#include <limits>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <variant>
#include <vector>

#include "disc_norm_adaptive.hpp"
#include "disc_norm_impl.hpp"
#include "disc_norm_spectral.hpp"

namespace polynomial = qsp_tools::polynomial;
namespace adaptive = qsp_tools::polynomial::detail::adaptive;
namespace adaptive_engine = qsp_tools::polynomial::detail::adaptive_engine;
namespace spectral = qsp_tools::polynomial::detail::spectral;

namespace {
using Real = double;
using Interval = quest_qsvt::intervals::interval<Real>;
using Candidate = polynomial::detail::SupNormEnclosureCandidate<Real>;
using ResourceSelector = polynomial::detail::DiscNormResourceSelector;

template <typename Range>
concept MaterializedResizableRange = requires(Range& range, std::size_t size) {
	range.capacity();
	range.reserve(size);
};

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
			.adaptive_certificate = std::nullopt,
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

		auto forged_exact_baseline_work = grid;
		auto exact_baseline_requirements = initial_requirements();
		exact_baseline_requirements.adaptive_work =
				polynomial::SupNormResourceRequirement::exact(16);
		forged_exact_baseline_work.resource_evidence = require_resource(
				ResourceSelector::select(exact_baseline_requirements,
		                             current_resources(forged_exact_baseline_work),
		                             forged_exact_baseline_work.config));
		require_invalid(std::move(forged_exact_baseline_work));

		auto forged_stronger_baseline_work = grid;
		auto stronger_baseline_requirements = initial_requirements();
		stronger_baseline_requirements.adaptive_work =
				polynomial::SupNormResourceRequirement::at_least(17);
		forged_stronger_baseline_work.resource_evidence =
				require_resource(ResourceSelector::select(
						stronger_baseline_requirements,
						current_resources(forged_stronger_baseline_work),
						forged_stronger_baseline_work.config));
		require_invalid(std::move(forged_stronger_baseline_work));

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

		auto forged_snapshot_bytes = valid_candidate();
		forged_snapshot_bytes.memory = polynomial::SupNormMemoryEvidence{
				{.source_coefficient_payload_bytes = 4096,
		     .logical_workspace_peak_bytes = 0}};
		require_invalid(std::move(forged_snapshot_bytes));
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

	auto forged_capacity = adaptive_candidate();
	REQUIRE(forged_capacity.adaptive_certificate);
	REQUIRE(forged_capacity.adaptive_certificate->committed_snapshot());
	auto forged_action =
			*forged_capacity.adaptive_certificate->committed_snapshot();
	auto forged_report = forged_capacity.adaptive_certificate->snapshot();
	++forged_action.arc_pool_capacity;
	++forged_action.heap_capacity;
	++forged_report.arc_pool_capacity;
	++forged_report.heap_capacity;
	forged_capacity.adaptive_certificate =
			adaptive::AdaptiveEvidenceCertificate::initial(forged_action)
					.with_reported_snapshot(forged_report);
	require_invalid(std::move(forged_capacity));

	auto forged_initial_topology = adaptive_candidate();
	auto forged_topology_action =
			*forged_initial_topology.adaptive_certificate->committed_snapshot();
	auto forged_topology_report =
			forged_initial_topology.adaptive_certificate->snapshot();
	forged_topology_action.work.final_grid_size *= 2;
	forged_topology_action.work.largest_grid_size *= 2;
	forged_topology_report.work.final_grid_size *= 2;
	forged_topology_report.work.largest_grid_size *= 2;
	forged_initial_topology.work =
			polynomial::SupNormWork{forged_topology_report.work};
	forged_initial_topology.adaptive_certificate =
			adaptive::AdaptiveEvidenceCertificate::initial(forged_topology_action)
					.with_reported_snapshot(forged_topology_report);
	require_invalid(std::move(forged_initial_topology));

	auto forged_initial_memory = adaptive_candidate();
	auto forged_memory_action =
			*forged_initial_memory.adaptive_certificate->committed_snapshot();
	auto forged_memory_report =
			forged_initial_memory.adaptive_certificate->snapshot();
	forged_memory_action.memory.prepared_coefficient_bytes = 0;
	forged_memory_report.memory.prepared_coefficient_bytes = 0;
	forged_initial_memory.memory =
			polynomial::SupNormMemoryEvidence{forged_memory_report.memory};
	forged_initial_memory.adaptive_certificate =
			adaptive::AdaptiveEvidenceCertificate::initial(forged_memory_action)
					.with_reported_snapshot(forged_memory_report);
	require_invalid(std::move(forged_initial_memory));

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
