#include "foundation_test_support.hpp"

using namespace qsp_disc_norm_foundation_test;

TEST_CASE("Every complex polynomial basis prepares rigorous general evidence",
          "[unit][supnorm][disc][certified][foundation][bases]") {
	using Complex = std::complex<double>;
	auto const center = Complex{0.3, -0.2};
	auto const radius = 0.4;
	auto const config = no_grid_config();
	auto check = [&](auto const& value, polynomial::Basis expected_working_basis,
	                 std::size_t expected_adaptive_scans,
	                 std::size_t expected_adaptive_recurrences,
	                 std::size_t expected_adaptive_intervals,
	                 auto const& independent_evaluate) {
		using Value = std::remove_cvref_t<decltype(value)>;
		auto const reference =
				independent_boundary_sample(independent_evaluate, center, radius);
		auto const center_value = independent_evaluate(HighComplex{
				HighPrecision{center.real()}, HighPrecision{center.imag()}});
		auto report = require_value(certify(value, center, radius, config));
		CHECK(report.lower_bound() >= 0.0);
		CHECK(report.lower_bound() <= report.upper_bound());
		CHECK(HighPrecision{report.upper_bound()} >= reference);
		CHECK(HighPrecision{report.lower_bound()} <= high_magnitude(center_value));
		CHECK(report.rigor() == polynomial::SupNormRigor::OutwardRounded);
		CHECK(report.support().source_basis() == Value::basis_v);
		CHECK(report.support().working_basis() == expected_working_basis);
		REQUIRE(report.support().source_nonzero_support());
		CHECK(report.support().source_nonzero_support()->first_exponent() == 0);
		CHECK(report.support().source_nonzero_support()->last_exponent() == 2);
		CHECK(report.support().source_nonzero_support()->nonzero_count() == 3);
		REQUIRE(report.support().converted_nonzero_support());
		CHECK(report.support().converted_nonzero_support()->first_exponent() == 0);
		CHECK(report.support().converted_nonzero_support()->last_exponent() == 2);
		CHECK(report.support().converted_nonzero_support()->nonzero_count() == 3);
		REQUIRE(report.support().retained_nonzero_support());
		CHECK(report.support().retained_nonzero_support()->first_exponent() == 0);
		CHECK(report.support().retained_nonzero_support()->last_exponent() == 2);
		CHECK(report.support().retained_nonzero_support()->nonzero_count() == 3);
		CHECK(report.tail().applied());
		CHECK(report.tail().discarded_coefficient_count() == 0);
		CHECK(report.tail().discarded_l1_upper_bound() == 0.0);
		CHECK(report.tail().disc_weighted_upper_bound() == 0.0);
		CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);
		REQUIRE(report.resource_evidence());
		CHECK(report.resource_evidence()->kind() ==
		      polynomial::SupNormResourceKind::GridSize);
		CHECK(report.resource_evidence()->current() == 0);
		CHECK(report.resource_evidence()->required_next_lower_bound() ==
		      std::bit_ceil(config.minimum_grid_size()));
		CHECK(report.resource_evidence()->required_next_lower_bound() >
		      config.maximum_grid_size());
		CHECK(report.work().adaptive_work_units() ==
		      expected_adaptive_scans + expected_adaptive_recurrences +
		          expected_adaptive_intervals);
		CHECK(report.work().adaptive_coefficient_scans() ==
		      expected_adaptive_scans);
		CHECK(report.work().adaptive_native_recurrence_steps() ==
		      expected_adaptive_recurrences);
		CHECK(report.work().adaptive_point_evaluations() == 0);
		CHECK(report.work().adaptive_interval_operations() ==
		      expected_adaptive_intervals);
		CHECK(report.work().initial_grid_size() == 0);
		CHECK(report.work().final_grid_size() == 0);
		CHECK(report.work().largest_grid_size() == 0);
		CHECK(report.work().fft_twiddles() == 0);
		CHECK(report.work().fft_butterflies() == 0);
		CHECK(report.work().arcs_constructed() == 0);
		CHECK(report.work().arcs_evaluated() == 0);
		CHECK(report.work().arc_refinements() == 0);
		CHECK(report.work().current_live_arcs() == 0);
		CHECK(report.work().peak_live_arcs() == 0);
		REQUIRE(report.witness());
		CHECK(report.witness()->kind() ==
		      polynomial::SupNormWitnessKind::CenterPoint);
		CHECK_FALSE(report.witness()->angle());
		CHECK(report.witness()->point().real().contains(center.real()));
		CHECK(report.witness()->point().imaginary().contains(center.imag()));
		CHECK(report.witness()->display_point() == center);
		CHECK(report.lower_bound() == report.witness()->magnitude_lower_bound());
	};

	auto const a0 = HighComplex{HighPrecision{0.2}, HighPrecision{0.1}};
	auto const a1 = HighComplex{HighPrecision{-0.5}, HighPrecision{0.3}};
	auto const a2 = HighComplex{HighPrecision{0.4}, HighPrecision{-0.2}};
	auto const ordinary = [&](HighComplex z) {
		return a0 + (a1 * z) + (a2 * z * z);
	};
	check(polynomial::Monomial<Complex>{{Complex{0.2, 0.1}, Complex{-0.5, 0.3},
	                                     Complex{0.4, -0.2}}},
	      polynomial::Basis::Monomial, 9, 0, 21, ordinary);
	check(
			polynomial::Laurent<Complex>{
					{Complex{0.2, 0.1}, Complex{-0.5, 0.3}, Complex{0.4, -0.2}}, 0},
			polynomial::Basis::Laurent, 9, 0, 21, ordinary);
	check(polynomial::Chebyshev<Complex>{{Complex{0.2, 0.1}, Complex{-0.5, 0.3},
	                                      Complex{0.4, -0.2}}},
	      polynomial::Basis::Monomial, 15, 1, 33, [&](HighComplex z) {
					return a0 + (a1 * z) +
		             (a2 * ((HighPrecision{2} * z * z) - HighPrecision{1}));
				});
	check(polynomial::Hermite<Complex>{{Complex{0.2, 0.1}, Complex{-0.5, 0.3},
	                                    Complex{0.4, -0.2}}},
	      polynomial::Basis::Monomial, 15, 1, 33, [&](HighComplex z) {
					return a0 + (a1 * HighPrecision{2} * z) +
		             (a2 * ((HighPrecision{4} * z * z) - HighPrecision{2}));
				});
	check(polynomial::Laguerre<Complex>{{Complex{0.2, 0.1}, Complex{-0.5, 0.3},
	                                     Complex{0.4, -0.2}}},
	      polynomial::Basis::Monomial, 15, 1, 35, [&](HighComplex z) {
					return a0 + (a1 * (HighPrecision{1} - z)) +
		             (a2 * (HighPrecision{1} - (HighPrecision{2} * z) +
		                    (z * z / HighPrecision{2})));
				});
	auto jacobi =
			require_value(polynomial::BasisParams<double>::jacobi(0.25, 0.5));
	check(polynomial::Jacobi<Complex>{{Complex{0.2, 0.1}, Complex{-0.5, 0.3},
	                                   Complex{0.4, -0.2}},
	                                  0,
	                                  jacobi},
	      polynomial::Basis::Monomial, 15, 1, 40, [&](HighComplex z) {
					auto const alpha = HighPrecision{0.25};
					auto const beta = HighPrecision{0.5};
					auto const p1 =
							((alpha - beta) / HighPrecision{2}) +
							(((alpha + beta + HighPrecision{2}) / HighPrecision{2}) * z);
					auto const p2 =
							(((beta + HighPrecision{2}) * (beta + HighPrecision{1}) /
		            HighPrecision{2}) *
		               (z - HighPrecision{1}) * (z - HighPrecision{1}) +
		           ((alpha + HighPrecision{2}) * (beta + HighPrecision{2}) *
		            (z - HighPrecision{1}) * (z + HighPrecision{1})) +
		           (((alpha + HighPrecision{2}) * (alpha + HighPrecision{1}) /
		             HighPrecision{2}) *
		            (z + HighPrecision{1}) * (z + HighPrecision{1}))) /
							HighPrecision{4};
					return a0 + (a1 * p1) + (a2 * p2);
				});
}

TEST_CASE("General preparation preserves parameters and degree-two identities",
          "[unit][supnorm][disc][certified][foundation][basis-identities]") {
	using Complex = std::complex<double>;
	auto const config = no_grid_config();
	auto check_known_norm = [&](auto const& value, double exact_norm,
	                            HighComplex center_value) {
		auto report = require_value(certify(value, Complex{}, 1.0, config));
		CHECK(contains(report, exact_norm));
		CHECK(HighPrecision{report.lower_bound()} <= high_magnitude(center_value));
		CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);
		REQUIRE(report.witness());
		CHECK(report.witness()->kind() ==
		      polynomial::SupNormWitnessKind::CenterPoint);
		CHECK(report.witness()->display_point() == Complex{});
		CHECK(report.lower_bound() == report.witness()->magnitude_lower_bound());
		return report;
	};

	auto chebyshev =
			check_known_norm(polynomial::Chebyshev<Complex>{{{}, {}, {1.0, 0.0}}},
	                     3.0, HighComplex{HighPrecision{1}, HighPrecision{}});
	// T2(z)=2z^2-1
	CHECK(chebyshev.support().source_basis() == polynomial::Basis::Chebyshev);

	auto const physicists = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Physicists);
	auto h2 = check_known_norm(
			polynomial::Hermite<Complex>{{{}, {}, {1.0, 0.0}}, 0, physicists}, 6.0,
			HighComplex{HighPrecision{2}, HighPrecision{}});
	// H2(z)=4z^2-2
	CHECK(h2.support().source_parameters().hermite_convention() ==
	      polynomial::HermiteConvention::Physicists);

	auto const probabilists = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Probabilists);
	auto he2 = check_known_norm(
			polynomial::Hermite<Complex>{{{}, {}, {1.0, 0.0}}, 0, probabilists}, 2.0,
			HighComplex{HighPrecision{-1}, HighPrecision{}});
	// He2(z)=z^2-1
	CHECK(he2.support().source_parameters().hermite_convention() ==
	      polynomial::HermiteConvention::Probabilists);

	auto laguerre_parameters =
			require_value(polynomial::BasisParams<double>::laguerre(1.0));
	auto laguerre = check_known_norm(
			polynomial::Laguerre<Complex>{
					{{}, {}, {1.0, 0.0}}, 0, laguerre_parameters},
			6.5, HighComplex{HighPrecision{3}, HighPrecision{}});
	// L2^1(z)=z^2/2-3z+3
	CHECK(laguerre.support().source_parameters().laguerre_alpha() == 1.0);

	auto jacobi_parameters =
			require_value(polynomial::BasisParams<double>::jacobi(1.0, 0.0));
	polynomial::Jacobi<Complex> const jacobi{
			{{}, {}, {1.0, 0.0}}, 0, jacobi_parameters};
	auto const jacobi_reference = sqrt(HighPrecision{54} / HighPrecision{5});
	auto jacobi_report = require_value(certify(jacobi, Complex{}, 1.0, config));
	CHECK(HighPrecision{jacobi_report.lower_bound()} <= jacobi_reference);
	CHECK(jacobi_reference <= HighPrecision{jacobi_report.upper_bound()});
	CHECK(HighPrecision{jacobi_report.lower_bound()} <=
	      HighPrecision{1} / HighPrecision{2});
	REQUIRE(jacobi_report.witness());
	CHECK(jacobi_report.witness()->kind() ==
	      polynomial::SupNormWitnessKind::CenterPoint);
	CHECK(jacobi_report.witness()->display_point() == Complex{});
	CHECK(jacobi_report.lower_bound() ==
	      jacobi_report.witness()->magnitude_lower_bound());
	CHECK(jacobi_report.support().source_parameters().jacobi_alpha() == 1.0);
	CHECK(jacobi_report.support().source_parameters().jacobi_beta() == 0.0);
}

TEST_CASE("General preparation accounts for degree-three recurrences",
          "[unit][supnorm][disc][certified][foundation][basis-degree-three]") {
	using Complex = std::complex<double>;
	auto const config = no_grid_config();
	auto check = [&](auto const& value, HighComplex at_i, HighComplex at_center) {
		auto report = require_value(certify(value, Complex{}, 1.0, config));
		CHECK(HighPrecision{report.upper_bound()} >= high_magnitude(at_i));
		CHECK(HighPrecision{report.lower_bound()} <= high_magnitude(at_center));
		CHECK(report.support().working_basis() == polynomial::Basis::Monomial);
		CHECK(report.work().native_recurrence_steps() == 8);
		CHECK(report.work().adaptive_native_recurrence_steps() == 2);
		CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);
		REQUIRE(report.witness());
		CHECK(report.witness()->kind() ==
		      polynomial::SupNormWitnessKind::CenterPoint);
		CHECK(report.witness()->display_point() == Complex{});
		CHECK(report.lower_bound() == report.witness()->magnitude_lower_bound());
	};
	auto const i = HighComplex{HighPrecision{}, HighPrecision{1}};
	check(polynomial::Chebyshev<Complex>{{{}, {}, {}, {1.0, 0.0}}},
	      (HighPrecision{4} * i * i * i) - (HighPrecision{3} * i), HighComplex{});
	auto const physicists = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Physicists);
	check(polynomial::Hermite<Complex>{{{}, {}, {}, {1.0, 0.0}}, 0, physicists},
	      (HighPrecision{8} * i * i * i) - (HighPrecision{12} * i),
	      HighComplex{});
	auto const probabilists = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Probabilists);
	check(polynomial::Hermite<Complex>{{{}, {}, {}, {1.0, 0.0}}, 0, probabilists},
	      (i * i * i) - (HighPrecision{3} * i), HighComplex{});
	auto laguerre_parameters =
			require_value(polynomial::BasisParams<double>::laguerre(1.0));
	auto laguerre_formula = [](HighComplex z) {
		return HighPrecision{4} - (HighPrecision{6} * z) +
		       (HighPrecision{2} * z * z) - (z * z * z / HighPrecision{6});
	};
	check(
			polynomial::Laguerre<Complex>{
					{{}, {}, {}, {1.0, 0.0}}, 0, laguerre_parameters},
			laguerre_formula(i), laguerre_formula(HighComplex{}));
	auto jacobi_parameters =
			require_value(polynomial::BasisParams<double>::jacobi(1.0, 0.0));
	auto jacobi_formula = [](HighComplex z) {
		return ((HighPrecision{35} * z * z * z) + (HighPrecision{15} * z * z) -
		        (HighPrecision{15} * z) - HighPrecision{3}) /
		       HighPrecision{8};
	};
	check(
			polynomial::Jacobi<Complex>{
					{{}, {}, {}, {1.0, 0.0}}, 0, jacobi_parameters},
			jacobi_formula(i), jacobi_formula(HighComplex{}));
}

TEST_CASE("Laurent fallback distinguishes poles zeros and signed support",
          "[unit][supnorm][disc][certified][foundation][laurent]") {
	using Complex = std::complex<double>;

	polynomial::Laurent<Complex> const signed_value{
			{{0.4, -0.1}, {0.3, 0.2}, {-0.25, 0.5}}, -1};
	auto const center = Complex{2.0, 0.25};
	auto const radius = 0.5;
	auto const reference = independent_boundary_sample(
			[](HighComplex z) {
				return HighComplex{HighPrecision{0.4}, HighPrecision{-0.1}} / z +
		           HighComplex{HighPrecision{0.3}, HighPrecision{0.2}} +
		           HighComplex{HighPrecision{-0.25}, HighPrecision{0.5}} * z;
			},
			center, radius);
	auto report =
			require_value(certify(signed_value, center, radius, no_grid_config()));
	CHECK(HighPrecision{report.upper_bound()} >= reference);
	REQUIRE(report.witness());
	CHECK(report.lower_bound() == report.witness()->magnitude_lower_bound());
	CHECK(report.termination() != polynomial::SupNormTermination::LaurentPole);
	CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);

	polynomial::Laurent<Complex> const zero_negative{
			{Complex{}, Complex{2.0, -1.0}}, -1};
	auto constant = require_value(certify(zero_negative, Complex{}, 1.0));
	CHECK(constant.termination() ==
	      polynomial::SupNormTermination::AnalyticCompletion);
	REQUIRE(constant.support().source_nonzero_support());
	CHECK(constant.support().source_nonzero_support()->first_exponent() == 0);

	polynomial::Laurent<Complex> const edge_and_internal_zeros{
			{Complex{}, Complex{0.5, 0.0}, Complex{}, Complex{0.25, 0.0}, Complex{}},
			-2};
	auto trimmed = require_value(certify(
			edge_and_internal_zeros, Complex{2.0, 0.0}, 0.25, no_grid_config()));
	REQUIRE(trimmed.support().source_allocated_range());
	CHECK(trimmed.support().source_allocated_range()->first_exponent() == -2);
	REQUIRE(trimmed.support().source_nonzero_support());
	CHECK(trimmed.support().source_nonzero_support()->first_exponent() == -1);
	CHECK(trimmed.support().source_nonzero_support()->last_exponent() == 1);
	CHECK(trimmed.support().source_nonzero_support()->nonzero_count() == 2);
	CHECK(trimmed.tail().applied());
	CHECK(trimmed.tail().discarded_l1_upper_bound() == 0.0);
}
