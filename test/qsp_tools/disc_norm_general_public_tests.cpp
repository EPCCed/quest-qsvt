#include <catch2/catch_test_macros.hpp>

#include <cfenv>
#include <cmath>
#include <complex>
#include <cstddef>
#include <expected>
#include <limits>
#include <optional>
#include <utility>

#include <boost/multiprecision/cpp_dec_float.hpp>

#include "disc_norm_report_test_utils.hpp"
#include "polynomial.hpp"
#include "polynomial/disc_norm.hpp"

namespace polynomial = qsp_tools::polynomial;
namespace report_test = qsp_tools::test::disc_norm_report;

namespace {
using Real = double;
using Complex = std::complex<Real>;
using High = boost::multiprecision::cpp_dec_float_100;
using Config = polynomial::SupNormConfig<Real>;
using Options = polynomial::SupNormOptions<Real>;
using Report = polynomial::SupNormEnclosure<Real>;

template <typename Value, typename Error>
auto require_value(std::expected<Value, Error> result) -> Value {
	if (!result) {
		FAIL("unexpected error code: " << static_cast<int>(result.error()));
	}
	REQUIRE(result.has_value());
	return std::move(*result);
}

auto make_config(Options options) -> Config {
	return require_value(Config::create(std::move(options)));
}

auto general_options() -> Options {
	return {.absolute_tolerance = 1.0e-8,
	        .relative_tolerance = 0.0,
	        .minimum_grid_size = 16,
	        .maximum_grid_size = std::size_t{1} << 12,
	        .maximum_arc_count = std::size_t{1} << 13,
	        .maximum_refinements = std::size_t{1} << 12,
	        .maximum_adaptive_work = std::numeric_limits<std::size_t>::max(),
	        .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()};
}

template <polynomial::Basis B>
auto certify(polynomial::Polynomial<Complex, B> const& value,
             Complex center,
             Real radius,
             Config const& config)
		-> std::expected<Report, polynomial::SupNormFailure> {
	return polynomial::make_certified_disc_norm_input(value, center, radius)
	    .and_then([&](auto input) {
				return polynomial::certify_sup_norm_on_disc(std::move(input), config);
			});
}

template <polynomial::Basis B>
auto certify_linear(polynomial::Polynomial<Complex, B> const& value,
                    Config const& config) -> Report {
	auto const center = Complex{0.25, 0.5};
	auto const radius = Real{0.25};
	return require_value(certify(value, center, radius, config));
}

template <polynomial::Basis B>
auto check_linear_representation(
		polynomial::Polynomial<Complex, B> const& value,
		polynomial::Basis working_basis,
		Config const& config) -> Report {
	auto const report = certify_linear(value, config);
	auto const exact = (sqrt(High{29}) + High{1}) / High{4};

	CHECK(High{report.lower_bound()} <= exact);
	CHECK(exact <= High{report.upper_bound()});
	CHECK(report.termination() ==
	      polynomial::SupNormTermination::CertifiedTolerance);
	CHECK(report.support().source_basis() == B);
	CHECK(report.support().working_basis() == working_basis);
	REQUIRE(report.support().converted_nonzero_support().has_value());
	CHECK(report.support().converted_nonzero_support()->first_exponent() == 0);
	CHECK(report.support().converted_nonzero_support()->last_exponent() == 1);
	CHECK(report.support().converted_nonzero_support()->nonzero_count() == 2);
	REQUIRE(report.support().retained_nonzero_support().has_value());
	CHECK(report.support().retained_nonzero_support()->first_exponent() == 0);
	CHECK(report.support().retained_nonzero_support()->last_exponent() == 1);
	CHECK(report.support().retained_nonzero_support()->nonzero_count() == 2);
	CHECK(report.tail().policy() == polynomial::CoefficientTailPolicy::ExactZero);
	CHECK(report.tail().applied());
	CHECK(report.tail().disc_weighted_upper_bound() == Real{});
	REQUIRE(report.gap_certificate().has_value());
	CHECK(report.gap_certificate()->certified());
	return report;
}

auto require_resource(Report const& report)
		-> polynomial::SupNormResourceEvidence const& {
	REQUIRE(report.resource_evidence().has_value());
	return *report.resource_evidence();
}

void check_exact_requirement(
		std::optional<polynomial::SupNormResourceRequirement> const& requirement) {
	REQUIRE(requirement.has_value());
	REQUIRE(requirement->upper_bound().has_value());
	CHECK(requirement->lower_bound() == *requirement->upper_bound());
}

auto exact_requirement_value(
		std::optional<polynomial::SupNormResourceRequirement> const& requirement)
		-> std::size_t {
	REQUIRE(requirement.has_value());
	REQUIRE(requirement->upper_bound().has_value());
	REQUIRE(requirement->lower_bound() == *requirement->upper_bound());
	return requirement->lower_bound();
}

void check_selected_requirement(
		polynomial::SupNormResourceEvidence const& resource,
		std::optional<polynomial::SupNormResourceRequirement> const& requirement) {
	check_exact_requirement(requirement);
	CHECK(resource.required_next_lower_bound() == requirement->lower_bound());
	CHECK(resource.required_next_upper_bound() == requirement->upper_bound());
}

void check_preparation_prefix(
		polynomial::SupNormResourceEvidence const& resource) {
	check_exact_requirement(resource.workspace_peak_bytes_requirement());
	CHECK_FALSE(resource.live_arcs_requirement().has_value());
	CHECK_FALSE(resource.grid_size_requirement().has_value());
	CHECK_FALSE(resource.refinement_count_requirement().has_value());
	check_exact_requirement(resource.adaptive_work_requirement());
}

void check_initial_prefix(polynomial::SupNormResourceEvidence const& resource) {
	check_exact_requirement(resource.workspace_peak_bytes_requirement());
	check_exact_requirement(resource.live_arcs_requirement());
	check_exact_requirement(resource.grid_size_requirement());
	CHECK_FALSE(resource.refinement_count_requirement().has_value());
	check_exact_requirement(resource.adaptive_work_requirement());
}

void check_direct_prefix(polynomial::SupNormResourceEvidence const& resource) {
	check_exact_requirement(resource.workspace_peak_bytes_requirement());
	check_exact_requirement(resource.live_arcs_requirement());
	CHECK_FALSE(resource.grid_size_requirement().has_value());
	check_exact_requirement(resource.refinement_count_requirement());
	check_exact_requirement(resource.adaptive_work_requirement());
}

void check_same_retained_cover_report(Report const& expected,
                                      Report const& actual) {
	CHECK(actual.lower_bound() == expected.lower_bound());
	CHECK(actual.upper_bound() == expected.upper_bound());
	CHECK(actual.center() == expected.center());
	CHECK(actual.radius() == expected.radius());
	CHECK(actual.rigor() == expected.rigor());
	CHECK(actual.analytic_method() == expected.analytic_method());
	CHECK(
			report_test::same_support_evidence(actual.support(), expected.support()));
	CHECK(report_test::same_tail(actual.tail(), expected.tail()));
	CHECK(report_test::same_witness(actual.witness(), expected.witness()));
	CHECK(report_test::same_work(actual.work(), expected.work()));
	CHECK(report_test::same_memory(actual.memory(), expected.memory()));
	CHECK(report_test::same_gap(actual.gap_certificate(),
	                            expected.gap_certificate()));
}

auto linear_monomial() -> polynomial::Monomial<Complex> {
	return polynomial::Monomial<Complex>{{Complex{1.0, 0.0}, Complex{1.0, 0.0}}};
}
}  // namespace

TEST_CASE(
		"Every ordinary convention and positive Laurent certify the same linear "
		"norm",
		"[unit][supnorm][disc][general][public][basis]") {
	auto const config = make_config(general_options());

	SECTION("Monomial") {
		check_linear_representation(linear_monomial(), polynomial::Basis::Monomial,
		                            config);
	}
	SECTION("Chebyshev") {
		polynomial::Chebyshev<Complex> const value{
				{Complex{1.0, 0.0}, Complex{1.0, 0.0}}};
		check_linear_representation(value, polynomial::Basis::Monomial, config);
	}
	SECTION("physicists Hermite") {
		auto const params = polynomial::BasisParams<Real>::hermite(
				polynomial::HermiteConvention::Physicists);
		polynomial::Hermite<Complex> const value{
				{Complex{1.0, 0.0}, Complex{0.5, 0.0}}, 0, params};
		auto const report =
				check_linear_representation(value, polynomial::Basis::Monomial, config);
		CHECK(report.support().source_parameters().hermite_convention() ==
		      polynomial::HermiteConvention::Physicists);
	}
	SECTION("probabilists Hermite") {
		auto const params = polynomial::BasisParams<Real>::hermite(
				polynomial::HermiteConvention::Probabilists);
		polynomial::Hermite<Complex> const value{
				{Complex{1.0, 0.0}, Complex{1.0, 0.0}}, 0, params};
		auto const report =
				check_linear_representation(value, polynomial::Basis::Monomial, config);
		CHECK(report.support().source_parameters().hermite_convention() ==
		      polynomial::HermiteConvention::Probabilists);
	}
	SECTION("generalized Laguerre") {
		auto const params =
				require_value(polynomial::BasisParams<Real>::laguerre(Real{0.5}));
		polynomial::Laguerre<Complex> const value{
				{Complex{2.5, 0.0}, Complex{-1.0, 0.0}}, 0, params};
		auto const report =
				check_linear_representation(value, polynomial::Basis::Monomial, config);
		CHECK(report.support().source_parameters().laguerre_alpha() == Real{0.5});
	}
	SECTION("asymmetric Jacobi") {
		auto const params = require_value(
				polynomial::BasisParams<Real>::jacobi(Real{0.5}, Real{-0.5}));
		polynomial::Jacobi<Complex> const value{
				{Complex{0.5, 0.0}, Complex{1.0, 0.0}}, 0, params};
		auto const report =
				check_linear_representation(value, polynomial::Basis::Monomial, config);
		CHECK(report.support().source_parameters().jacobi_alpha() == Real{0.5});
		CHECK(report.support().source_parameters().jacobi_beta() == Real{-0.5});
	}
	SECTION("positive Laurent") {
		polynomial::Laurent<Complex> const value{
				{Complex{1.0, 0.0}, Complex{1.0, 0.0}}, 0};
		check_linear_representation(value, polynomial::Basis::Laurent, config);
	}
}

TEST_CASE(
		"Chebyshev cancellation records weighted tail and a full-source witness",
		"[unit][supnorm][disc][general][public][tail]") {
	auto options = general_options();
	options.tail_policy = polynomial::CoefficientTailPolicy::Threshold;
	options.coefficient_threshold = Real{1} / Real{64};
	auto const config = make_config(options);
	polynomial::Chebyshev<Complex> const value{
			{Complex{Real{65} / Real{64}, 0.0}, Complex{}, Complex{1.0, 0.0}}};
	auto const report =
			require_value(certify(value, Complex{0.5, 0.0}, Real{0.25}, config));
	auto const exact = High{73} / High{64};
	auto const retained_at_witness = High{72} / High{64};

	CHECK(High{report.lower_bound()} <= exact);
	CHECK(exact <= High{report.upper_bound()});
	CHECK(report.support().source_basis() == polynomial::Basis::Chebyshev);
	CHECK(report.support().working_basis() == polynomial::Basis::Monomial);
	REQUIRE(report.support().converted_nonzero_support().has_value());
	CHECK(report.support().converted_nonzero_support()->first_exponent() == 0);
	CHECK(report.support().converted_nonzero_support()->last_exponent() == 2);
	CHECK(report.support().converted_nonzero_support()->nonzero_count() == 2);
	REQUIRE(report.support().retained_nonzero_support().has_value());
	CHECK(report.support().retained_nonzero_support()->first_exponent() == 2);
	CHECK(report.support().retained_nonzero_support()->last_exponent() == 2);
	CHECK(report.support().retained_nonzero_support()->nonzero_count() == 1);
	CHECK(report.tail().policy() == polynomial::CoefficientTailPolicy::Threshold);
	CHECK(report.tail().requested_threshold() == Real{1} / Real{64});
	CHECK(report.tail().applied());
	CHECK(report.tail().discarded_coefficient_count() == 2);
	CHECK(report.tail().discarded_l1_upper_bound() == Real{1} / Real{64});
	CHECK(report.tail().disc_weighted_upper_bound() == Real{1} / Real{64});
	REQUIRE(report.witness().has_value());
	CHECK(report.witness()->magnitude_lower_bound() == report.lower_bound());
	CHECK(High{report.witness()->magnitude_lower_bound()} > retained_at_witness);
	CHECK(report.witness()->display_point() == Complex{0.75, 0.0});
}

TEST_CASE("Threshold may discard the complete converted polynomial",
          "[unit][supnorm][disc][general][public][tail][empty-retained]") {
	auto options = general_options();
	options.absolute_tolerance = 0.0;
	options.relative_tolerance = 0.0;
	options.tail_policy = polynomial::CoefficientTailPolicy::Threshold;
	options.coefficient_threshold = Real{1} / Real{64};
	auto const config = make_config(options);
	polynomial::Chebyshev<Complex> const value{
			{Complex{Real{1} / Real{1024}, 0.0}, Complex{Real{1} / Real{2048}, 0.0}}};
	auto const center = Complex{0.25, 0.5};
	auto const radius = Real{0.25};
	auto const report = require_value(certify(value, center, radius, config));
	auto native_options = options;
	native_options.absolute_tolerance = 1.0;
	auto const native = require_value(
			certify(value, center, radius, make_config(native_options)));
	auto const exact = sqrt((High{9} * High{9} + High{2} * High{2}) /
	                        (High{8192} * High{8192})) +
	                   High{1} / High{8192};

	CHECK(High{report.lower_bound()} <= exact);
	CHECK(exact <= High{report.upper_bound()});
	CHECK(report.lower_bound() < report.upper_bound());
	CHECK(report.termination() == polynomial::SupNormTermination::PrecisionStall);
	CHECK(report.rigor() == polynomial::SupNormRigor::OutwardRounded);
	CHECK_FALSE(report.analytic_method().has_value());
	CHECK(report.support().source_basis() == polynomial::Basis::Chebyshev);
	CHECK(report.support().working_basis() == polynomial::Basis::Monomial);
	REQUIRE(report.support().converted_nonzero_support().has_value());
	CHECK(report.support().converted_nonzero_support()->first_exponent() == 0);
	CHECK(report.support().converted_nonzero_support()->last_exponent() == 1);
	CHECK(report.support().converted_nonzero_support()->nonzero_count() == 2);
	CHECK_FALSE(report.support().retained_nonzero_support().has_value());
	CHECK(report.tail().policy() == polynomial::CoefficientTailPolicy::Threshold);
	CHECK(report.tail().requested_threshold() == Real{1} / Real{64});
	CHECK(report.tail().applied());
	CHECK(report.tail().discarded_coefficient_count() == 2);
	CHECK(report.tail().discarded_l1_upper_bound() >= Real{3} / Real{2048});
	CHECK(native.termination() ==
	      polynomial::SupNormTermination::CertifiedTolerance);
	CHECK_FALSE(native.tail().applied());
	CHECK(report.lower_bound() == native.lower_bound());
	CHECK(report.upper_bound() == native.upper_bound());
	REQUIRE(report.witness().has_value());
	CHECK(report.witness()->kind() ==
	      polynomial::SupNormWitnessKind::CenterPoint);
	CHECK(report.witness()->display_point() == center);
	CHECK(report.witness()->magnitude_lower_bound() == report.lower_bound());
	REQUIRE(report.gap_certificate().has_value());
	CHECK_FALSE(report.gap_certificate()->certified());
	CHECK_FALSE(report.resource_evidence().has_value());
	CHECK(report.work().total_work_units() == 49);
	CHECK(report.work().adaptive_work_units() == 28);
	CHECK(report.work().coefficient_scans() == 14);
	CHECK(report.work().adaptive_coefficient_scans() == 10);
	CHECK(report.work().native_recurrence_steps() == 2);
	CHECK(report.work().adaptive_native_recurrence_steps() == 0);
	CHECK(report.work().point_evaluations() == 1);
	CHECK(report.work().adaptive_point_evaluations() == 0);
	CHECK(report.work().interval_operations() == 31);
	CHECK(report.work().adaptive_interval_operations() == 18);
	CHECK(report.work().arcs_constructed() == 0);
	CHECK(report.work().arcs_evaluated() == 0);
	CHECK(report.work().arc_refinements() == 0);
	CHECK(report.work().initial_grid_size() == 0);
	CHECK(report.work().final_grid_size() == 0);
	CHECK(report.work().largest_grid_size() == 0);
	CHECK(report.work().current_live_arcs() == 0);
	CHECK(report.work().peak_live_arcs() == 0);
	CHECK(report.memory().source_coefficient_payload_bytes() == 32);
	CHECK(report.memory().logical_workspace_peak_bytes() == 384);
	CHECK(report.memory().prepared_coefficient_bytes() == 384);
	CHECK(report.memory().transition_index_bytes() == 2);
	CHECK(report.memory().arc_pool_bytes() == 0);
	CHECK(report.memory().heap_id_bytes() == 0);
	CHECK(report.memory().pending_child_bytes() == 0);
}

TEST_CASE("A certified native baseline precedes binding preparation limits",
          "[unit][supnorm][disc][general][public][prepare][baseline]") {
	auto options = general_options();
	options.absolute_tolerance = 100.0;
	options.tail_policy = polynomial::CoefficientTailPolicy::Threshold;
	options.coefficient_threshold = Real{1} / Real{64};
	options.maximum_workspace_bytes = 0;
	auto const config = make_config(options);
	polynomial::Chebyshev<Complex> const value{
			{Complex{Real{65} / Real{64}, 0.0}, Complex{}, Complex{1.0, 0.0}}};
	auto const original_rounding = std::fegetround();
	auto result = certify(value, Complex{0.5, 0.0}, Real{0.25}, config);
	CHECK(std::fegetround() == original_rounding);
	auto const report = require_value(std::move(result));

	CHECK(report.termination() ==
	      polynomial::SupNormTermination::CertifiedTolerance);
	CHECK_FALSE(report.resource_evidence().has_value());
	CHECK_FALSE(report.tail().applied());
	CHECK(report.support().source_basis() == polynomial::Basis::Chebyshev);
	CHECK(report.support().working_basis() == polynomial::Basis::Chebyshev);
	CHECK_FALSE(report.support().converted_nonzero_support().has_value());
	REQUIRE(report.support().source_nonzero_support().has_value());
	REQUIRE(report.support().retained_nonzero_support().has_value());
	CHECK(report.support().source_nonzero_support()->first_exponent() == 0);
	CHECK(report.support().source_nonzero_support()->last_exponent() == 2);
	CHECK(report.support().source_nonzero_support()->nonzero_count() == 2);
	CHECK(report.support().retained_nonzero_support()->first_exponent() == 0);
	CHECK(report.support().retained_nonzero_support()->last_exponent() == 2);
	CHECK(report.support().retained_nonzero_support()->nonzero_count() == 2);
	CHECK(report.tail().discarded_coefficient_count() == 0);
	CHECK(report.tail().discarded_l1_upper_bound() == Real{});
	CHECK(report.tail().disc_weighted_upper_bound() == Real{});
	REQUIRE(report.gap_certificate().has_value());
	CHECK(report.gap_certificate()->certified());
	REQUIRE(report.witness().has_value());
	CHECK(report.witness()->kind() ==
	      polynomial::SupNormWitnessKind::CenterPoint);
	CHECK(report.witness()->display_point() == Complex{0.5, 0.0});
	CHECK(report.work().adaptive_work_units() == 0);
	CHECK(report.work().total_work_units() == 27);
	CHECK(report.work().interval_operations() == 16);
	CHECK(report.work().current_live_arcs() == 0);
	CHECK(report.work().peak_live_arcs() == 0);
	CHECK(report.work().initial_grid_size() == 0);
	CHECK(report.work().final_grid_size() == 0);
	CHECK(report.work().largest_grid_size() == 0);
	CHECK(report.work().arc_refinements() == 0);
	CHECK(report.memory().logical_workspace_peak_bytes() == 0);
	CHECK(report.memory().prepared_coefficient_bytes() == 0);
	CHECK(report.memory().transition_index_bytes() == 0);
	CHECK(report.memory().fft_buffer_bytes() == 0);
	CHECK(report.memory().fft_scratch_bytes() == 0);
	CHECK(report.memory().twiddle_table_bytes() == 0);
	CHECK(report.memory().arc_pool_bytes() == 0);
	CHECK(report.memory().heap_id_bytes() == 0);
	CHECK(report.memory().pending_child_bytes() == 0);
}

TEST_CASE("General preparation limits seal only the exact preparation prefix",
          "[unit][supnorm][disc][general][public][resource][prepare]") {
	SECTION("workspace precedes work") {
		auto options = general_options();
		options.absolute_tolerance = 0.0;
		options.maximum_workspace_bytes = 0;
		auto const report = certify_linear(linear_monomial(), make_config(options));
		auto const& resource = require_resource(report);

		CHECK(report.termination() == polynomial::SupNormTermination::MemoryLimit);
		CHECK(resource.kind() ==
		      polynomial::SupNormResourceKind::WorkspacePeakBytes);
		CHECK(resource.current() == 0);
		CHECK(resource.required_next_lower_bound() > 0);
		CHECK_FALSE(report.tail().applied());
		CHECK(report.memory().prepared_coefficient_bytes() == 0);
		check_preparation_prefix(resource);
		check_selected_requirement(resource,
		                           resource.workspace_peak_bytes_requirement());
	}

	SECTION("work follows a cleared workspace requirement") {
		auto options = general_options();
		options.absolute_tolerance = 0.0;
		options.maximum_adaptive_work = 0;
		auto const report = certify_linear(linear_monomial(), make_config(options));
		auto const& resource = require_resource(report);

		CHECK(report.termination() == polynomial::SupNormTermination::WorkLimit);
		CHECK(resource.kind() == polynomial::SupNormResourceKind::AdaptiveWork);
		CHECK(resource.current() == 0);
		CHECK(resource.required_next_lower_bound() > 0);
		CHECK_FALSE(report.tail().applied());
		CHECK(report.memory().prepared_coefficient_bytes() == 0);
		check_preparation_prefix(resource);
		check_selected_requirement(resource, resource.adaptive_work_requirement());
	}

	SECTION("stage B retains the committed conversion-ready prefix") {
		auto probe_options = general_options();
		probe_options.absolute_tolerance = 0.0;
		probe_options.maximum_adaptive_work = 0;
		auto const probe =
				certify_linear(linear_monomial(), make_config(probe_options));
		auto const& probe_resource = require_resource(probe);
		REQUIRE(probe_resource.adaptive_work_requirement().has_value());
		REQUIRE(
				probe_resource.adaptive_work_requirement()->upper_bound().has_value());
		auto const stage_a_work =
				*probe_resource.adaptive_work_requirement()->upper_bound();

		auto options = general_options();
		options.absolute_tolerance = 0.0;
		options.maximum_adaptive_work = stage_a_work;
		auto const report = certify_linear(linear_monomial(), make_config(options));
		auto const& resource = require_resource(report);

		CHECK(report.termination() == polynomial::SupNormTermination::WorkLimit);
		CHECK(resource.kind() == polynomial::SupNormResourceKind::AdaptiveWork);
		CHECK(resource.current() == stage_a_work);
		CHECK(resource.required_next_lower_bound() > stage_a_work);
		CHECK_FALSE(report.tail().applied());
		CHECK(report.memory().prepared_coefficient_bytes() > 0);
		CHECK(report.work().adaptive_work_units() == stage_a_work);
		check_preparation_prefix(resource);
		check_selected_requirement(resource, resource.adaptive_work_requirement());
	}
}

TEST_CASE("General initial-cover limits preserve LiveArcs Grid Work precedence",
          "[unit][supnorm][disc][general][public][resource][initial]") {
	auto preparation_probe = general_options();
	preparation_probe.absolute_tolerance = 0.0;
	preparation_probe.maximum_adaptive_work = 0;
	auto const preparation =
			certify_linear(linear_monomial(), make_config(preparation_probe));
	auto const& preparation_resource = require_resource(preparation);
	REQUIRE(preparation_resource.adaptive_work_requirement().has_value());
	REQUIRE(preparation_resource.adaptive_work_requirement()
	            ->upper_bound()
	            .has_value());
	auto const stage_a_work =
			*preparation_resource.adaptive_work_requirement()->upper_bound();

	auto prepared_probe_options = general_options();
	prepared_probe_options.absolute_tolerance = 0.0;
	prepared_probe_options.maximum_adaptive_work = stage_a_work;
	auto const prepared_probe =
			certify_linear(linear_monomial(), make_config(prepared_probe_options));
	auto const& prepared_resource = require_resource(prepared_probe);
	CHECK(prepared_probe.termination() ==
	      polynomial::SupNormTermination::WorkLimit);
	CHECK(prepared_resource.kind() ==
	      polynomial::SupNormResourceKind::AdaptiveWork);
	CHECK(prepared_resource.current() == stage_a_work);
	CHECK_FALSE(prepared_probe.tail().applied());
	check_preparation_prefix(prepared_resource);
	REQUIRE(prepared_resource.adaptive_work_requirement().has_value());
	REQUIRE(
			prepared_resource.adaptive_work_requirement()->upper_bound().has_value());
	auto const prepared_work =
			*prepared_resource.adaptive_work_requirement()->upper_bound();

	SECTION("LiveArcs") {
		auto options = general_options();
		options.absolute_tolerance = 0.0;
		options.maximum_arc_count = 15;
		auto const report = certify_linear(linear_monomial(), make_config(options));
		auto const& resource = require_resource(report);

		CHECK(report.termination() == polynomial::SupNormTermination::MemoryLimit);
		CHECK(resource.kind() == polynomial::SupNormResourceKind::LiveArcs);
		CHECK(resource.required_next_lower_bound() == 16);
		CHECK(report.tail().applied());
		CHECK(report.memory().prepared_coefficient_bytes() > 0);
		check_initial_prefix(resource);
		check_selected_requirement(resource, resource.live_arcs_requirement());
	}

	SECTION("Grid") {
		auto options = general_options();
		options.absolute_tolerance = 0.0;
		options.maximum_arc_count = 16;
		options.maximum_grid_size = 15;
		auto const report = certify_linear(linear_monomial(), make_config(options));
		auto const& resource = require_resource(report);

		CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);
		CHECK(resource.kind() == polynomial::SupNormResourceKind::GridSize);
		CHECK(resource.required_next_lower_bound() == 16);
		CHECK(report.tail().applied());
		CHECK(report.memory().prepared_coefficient_bytes() > 0);
		check_initial_prefix(resource);
		check_selected_requirement(resource, resource.grid_size_requirement());
	}

	SECTION("Work") {
		auto options = general_options();
		options.absolute_tolerance = 0.0;
		options.maximum_adaptive_work = prepared_work;
		auto const report = certify_linear(linear_monomial(), make_config(options));
		auto const& resource = require_resource(report);

		CHECK(report.termination() == polynomial::SupNormTermination::WorkLimit);
		CHECK(resource.kind() == polynomial::SupNormResourceKind::AdaptiveWork);
		CHECK(resource.current() == prepared_work);
		CHECK(resource.required_next_lower_bound() > prepared_work);
		CHECK(report.tail().applied());
		CHECK(report.memory().prepared_coefficient_bytes() > 0);
		check_initial_prefix(resource);
		check_selected_requirement(resource, resource.adaptive_work_requirement());
	}
}

TEST_CASE(
		"Pole-free unresolved Laurent arcs retain a finite deterministic enclosure",
		"[unit][supnorm][disc][general][public][resource][laurent]") {
	polynomial::Laurent<Complex> const value{
			{Complex{1.0, 0.0}, Complex{1.0, 0.0}}, -1};
	auto options = general_options();
	options.absolute_tolerance = 0.0;
	options.relative_tolerance = 0.0;
	options.maximum_refinements = 0;
	auto const config = make_config(options);
	auto const center = Complex{0.8, 0.8};
	auto const radius = Real{1.0};
	auto const first = require_value(certify(value, center, radius, config));
	auto const second = require_value(certify(value, center, radius, config));
	auto const& resource = require_resource(first);
	auto const root_two = sqrt(High{2});
	auto const nearest_coordinate = High{4} / High{5} - High{1} / root_two;
	auto const reciprocal_component = High{1} / (High{2} * nearest_coordinate);
	auto const independent_boundary_value =
			sqrt((High{1} + reciprocal_component) * (High{1} + reciprocal_component) +
	         reciprocal_component * reciprocal_component);

	CHECK(first.termination() == polynomial::SupNormTermination::RefinementLimit);
	CHECK(first.termination() != polynomial::SupNormTermination::LaurentPole);
	CHECK(resource.kind() == polynomial::SupNormResourceKind::RefinementCount);
	CHECK(resource.current() == 0);
	CHECK(resource.required_next_lower_bound() > 0);
	CHECK(std::isfinite(first.lower_bound()));
	CHECK(std::isfinite(first.upper_bound()));
	CHECK(Real{} <= first.lower_bound());
	CHECK(first.lower_bound() <= first.upper_bound());
	CHECK(independent_boundary_value <= High{first.upper_bound()});
	CHECK(first.tail().applied());
	CHECK(first.work().fft_twiddles() == 0);
	CHECK(first.work().fft_butterflies() == 0);
	check_direct_prefix(resource);
	check_selected_requirement(resource, resource.refinement_count_requirement());
	CHECK(report_test::same_report(first, second));
}

TEST_CASE(
		"General direct prospective limits preserve exact staged precedence",
		"[unit][supnorm][disc][general][public][resource][direct][precedence]") {
	polynomial::Laurent<Complex> const value{
			{Complex{1.0, 0.0}, Complex{1.0, 0.0}}, -1};
	auto const center = Complex{0.8, 0.8};
	auto const radius = Real{1.0};
	auto probe_options = general_options();
	probe_options.absolute_tolerance = 0.0;
	probe_options.relative_tolerance = 0.0;
	probe_options.maximum_refinements = 0;
	auto const probe =
			require_value(certify(value, center, radius, make_config(probe_options)));
	auto const& probe_resource = require_resource(probe);
	REQUIRE(probe_resource.kind() ==
	        polynomial::SupNormResourceKind::RefinementCount);
	check_direct_prefix(probe_resource);

	auto const required_workspace = exact_requirement_value(
			probe_resource.workspace_peak_bytes_requirement());
	auto const required_live =
			exact_requirement_value(probe_resource.live_arcs_requirement());
	auto const required_refinements =
			exact_requirement_value(probe_resource.refinement_count_requirement());
	auto const required_work =
			exact_requirement_value(probe_resource.adaptive_work_requirement());
	auto const retained_workspace = probe.memory().logical_workspace_peak_bytes();
	auto const retained_live = probe.work().current_live_arcs();
	auto const retained_refinements = probe.work().arc_refinements();
	auto const retained_work = probe.work().adaptive_work_units();

	REQUIRE(retained_live <= std::numeric_limits<std::size_t>::max() - 2);
	REQUIRE(retained_refinements < std::numeric_limits<std::size_t>::max());
	// Each Laurent child costs recurrence 3 + point 1 + interval 5 +
	// construction 1 + evaluation 1; the refinement itself costs 1.
	constexpr auto direct_adaptive_delta = std::size_t{2 * 11 + 1};
	REQUIRE(retained_work <=
	        std::numeric_limits<std::size_t>::max() - direct_adaptive_delta);
	CHECK(required_live == retained_live + 2);
	CHECK(required_refinements == retained_refinements + 1);
	CHECK(required_work == retained_work + direct_adaptive_delta);
	REQUIRE(required_workspace > retained_workspace);
	REQUIRE(required_live > retained_live);
	REQUIRE(required_refinements > retained_refinements);
	REQUIRE(required_work > retained_work);
	REQUIRE(required_workspace - 1 >= retained_workspace);
	REQUIRE(required_live - 1 >= retained_live);
	REQUIRE(required_refinements - 1 >= retained_refinements);
	REQUIRE(required_work - 1 >= retained_work);
	REQUIRE_FALSE(probe_resource.grid_size_requirement().has_value());

	auto run_rejection =
			[&](Options options, polynomial::SupNormResourceKind expected_kind,
	        polynomial::SupNormTermination expected_termination) {
				auto const config = make_config(std::move(options));
				auto first = require_value(certify(value, center, radius, config));
				auto const second =
						require_value(certify(value, center, radius, config));
				auto const& resource = require_resource(first);
				CHECK(first.termination() == expected_termination);
				CHECK(resource.kind() == expected_kind);
				check_direct_prefix(resource);
				CHECK(report_test::same_requirement(
						resource.workspace_peak_bytes_requirement(),
						probe_resource.workspace_peak_bytes_requirement()));
				CHECK(report_test::same_requirement(
						resource.live_arcs_requirement(),
						probe_resource.live_arcs_requirement()));
				CHECK(report_test::same_requirement(
						resource.refinement_count_requirement(),
						probe_resource.refinement_count_requirement()));
				CHECK(report_test::same_requirement(
						resource.adaptive_work_requirement(),
						probe_resource.adaptive_work_requirement()));
				check_same_retained_cover_report(probe, first);
				CHECK(report_test::same_report(first, second));
				return first;
			};

	SECTION("Workspace precedes simultaneous LiveArcs Refinement and Work") {
		auto options = general_options();
		options.absolute_tolerance = 0.0;
		options.relative_tolerance = 0.0;
		options.maximum_workspace_bytes = required_workspace - 1;
		options.maximum_arc_count = required_live - 1;
		options.maximum_refinements = required_refinements - 1;
		options.maximum_adaptive_work = required_work - 1;
		auto const report = run_rejection(
				options, polynomial::SupNormResourceKind::WorkspacePeakBytes,
				polynomial::SupNormTermination::MemoryLimit);
		auto const& resource = require_resource(report);
		CHECK(resource.current() == retained_workspace);
		check_selected_requirement(resource,
		                           resource.workspace_peak_bytes_requirement());
	}

	SECTION("LiveArcs precedes simultaneous Refinement and Work") {
		auto options = general_options();
		options.absolute_tolerance = 0.0;
		options.relative_tolerance = 0.0;
		options.maximum_workspace_bytes = required_workspace;
		options.maximum_arc_count = required_live - 1;
		options.maximum_refinements = required_refinements - 1;
		options.maximum_adaptive_work = required_work - 1;
		auto const report =
				run_rejection(options, polynomial::SupNormResourceKind::LiveArcs,
		                  polynomial::SupNormTermination::MemoryLimit);
		auto const& resource = require_resource(report);
		CHECK(resource.current() == retained_live);
		check_selected_requirement(resource, resource.live_arcs_requirement());
	}

	SECTION("Refinement precedes simultaneous Work") {
		auto options = general_options();
		options.absolute_tolerance = 0.0;
		options.relative_tolerance = 0.0;
		options.maximum_workspace_bytes = required_workspace;
		options.maximum_arc_count = required_live;
		options.maximum_refinements = required_refinements - 1;
		options.maximum_adaptive_work = required_work - 1;
		auto const report =
				run_rejection(options, polynomial::SupNormResourceKind::RefinementCount,
		                  polynomial::SupNormTermination::RefinementLimit);
		auto const& resource = require_resource(report);
		CHECK(resource.current() == retained_refinements);
		check_selected_requirement(resource,
		                           resource.refinement_count_requirement());
	}

	SECTION("Work follows cleared Workspace LiveArcs and Refinement") {
		auto options = general_options();
		options.absolute_tolerance = 0.0;
		options.relative_tolerance = 0.0;
		options.maximum_workspace_bytes = required_workspace;
		options.maximum_arc_count = required_live;
		options.maximum_refinements = required_refinements;
		options.maximum_adaptive_work = required_work - 1;
		auto const report =
				run_rejection(options, polynomial::SupNormResourceKind::AdaptiveWork,
		                  polynomial::SupNormTermination::WorkLimit);
		auto const& resource = require_resource(report);
		CHECK(resource.current() == retained_work);
		check_selected_requirement(resource, resource.adaptive_work_requirement());
	}
}
