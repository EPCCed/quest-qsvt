#include <catch2/catch_test_macros.hpp>
#include "../../nlft_bench_models.hpp"

namespace {
namespace bench = test::nlft_bench;
TEST_CASE(
		"Control campaign validation uses the route's analytic interpretation",
		"[unit][qsp][benchmark][control-route-validation]") {
	using Complex = bench::scalar_type;
	auto input = bench::poly_variant{
			bench::monomial_poly{{Complex{}, Complex{}, Complex{0.25, 0.0}}, 0}};
	// x^2 / 4 = (T0 + T2) / 8; the control route interprets these
	// Chebyshev coefficients as (1 + z^2) / 8 on the unit circle.
	auto expected = bench::laurent_poly{
			{Complex{0.125, 0.0}, Complex{}, Complex{0.125, 0.0}}, 0};
	SECTION("Converted Monomial coefficients") {}
	SECTION("Laurent coefficients retain their existing analytic meaning") {
		// Parentheses separate the offset from the coefficient list: an outer
		// braced initializer can interpret 2 as a second complex coefficient.
		input = bench::laurent_poly({Complex{0.25, 0.0}}, 2);
		expected = bench::laurent_poly({Complex{0.25, 0.0}}, 2);
		auto const& stored = std::get<bench::laurent_poly>(input);
		REQUIRE(stored.offset() == 2);
		REQUIRE(stored.size() == 1);
		REQUIRE(stored.coeffs_dense()[0] == Complex{0.25, 0.0});
	}
	auto report = bench::run_solver_once(input, 2);
	INFO((report ? "synthesis succeeded"
	             : report.error().stage + ":" + report.error().code));
	REQUIRE(report);
	REQUIRE(bench::validate_control_response(report->controls().gates, expected,
	                                         1e-8));
	auto validated = bench::validate_control_report(*report, input);
	REQUIRE(validated);
	CHECK(*validated <= 1e-8);
	auto corrupted = report->controls().gates;
	corrupted.front() *= std::exp(Complex{0.0, 0.1});
	CHECK_FALSE(bench::validate_control_response(corrupted, expected, 1e-8));
}
}  // namespace
