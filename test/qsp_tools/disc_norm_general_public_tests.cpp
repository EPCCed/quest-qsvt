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

void check_selected_requirement(
		polynomial::SupNormResourceEvidence const& resource,
		std::optional<polynomial::SupNormResourceRequirement> const& requirement) {
	check_exact_requirement(requirement);
	CHECK(resource.required_next_lower_bound() == requirement->lower_bound());
	CHECK(resource.required_next_upper_bound() == requirement->upper_bound());
}

void check_direct_prefix(polynomial::SupNormResourceEvidence const& resource) {
	check_exact_requirement(resource.workspace_peak_bytes_requirement());
	check_exact_requirement(resource.live_arcs_requirement());
	CHECK_FALSE(resource.grid_size_requirement().has_value());
	check_exact_requirement(resource.refinement_count_requirement());
	check_exact_requirement(resource.adaptive_work_requirement());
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
