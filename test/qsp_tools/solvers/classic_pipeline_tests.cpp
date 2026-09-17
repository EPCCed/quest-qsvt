#include "solver_test_support.hpp"

#include <utility>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <complex>
#include <cstddef>
#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

TEST_CASE("Typed phase route exports certified Wx action",
          "[unit][qsp][pipeline][classic][action]") {
	for (int degree = 0; degree <= 5; ++degree) {
		Eigen::VectorX<Scalar> coefficients =
				Eigen::VectorX<Scalar>::Zero(degree + 1);
		coefficients(degree) = Scalar{0.5, 0.0};
		auto result = run_phase(Monomial{std::move(coefficients), 0});
		REQUIRE(result.has_value());
		auto const* outcome = phase_outcome(*result);
		REQUIRE(outcome != nullptr);
		REQUIRE(outcome->phases.values().size() ==
		        static_cast<std::size_t>(degree + 1));
		CHECK(outcome->evidence.exported_phase_certificate.response_upper_bound() <=
		      result->options().phase_response_tolerance);

		for (int sample = 0; sample <= 40; ++sample) {
			auto const x = -1.0 + 2.0 * static_cast<Real>(sample) / 40.0;
			auto const response = std::imag(
					eval_qsp_sequence(outcome->phases.values(), wx_signal(x))(0, 0));
			CHECK_THAT(response,
			           Catch::Matchers::WithinAbs(0.5 * std::pow(x, degree), 5e-8));
		}
	}
}

TEST_CASE("Typed classic route synthesizes a nonzero constant response",
          "[unit][qsp][pipeline][classic][constant][weiss-integration]") {
	auto result = run_phase(Monomial{{Scalar{0.5, 0.0}}});

	REQUIRE(result.has_value());
	auto const* outcome = phase_outcome(*result);
	REQUIRE(outcome != nullptr);
	REQUIRE(outcome->phases.values().size() == 1U);
	CHECK(result->reflection().completion.termination() ==
	      weiss::Termination::ExactConstant);
	CHECK(result->reflection().normalized_target.offset() == 0);
	CHECK(result->reflection().normalized_target.size() == 1);
	CHECK(result->reflection().normalized_target.at(0) == Scalar{0.5, 0.0});
	CHECK(outcome->evidence.exported_phase_certificate.response_upper_bound() <=
	      result->options().phase_response_tolerance);

	auto const* source =
			std::get_if<PolynomialSourceSnapshot<Real>>(&result->source());
	REQUIRE(source != nullptr);
	CHECK(source->basis == polynomial::Basis::Monomial);
	CHECK(source->offset == 0);
	REQUIRE(source->coefficients.size() == 1);
	CHECK(source->coefficients(0) == Scalar{0.5, 0.0});

	auto const response = std::imag(
			eval_qsp_sequence(outcome->phases.values(), wx_signal(-0.75))(0, 0));
	CHECK_THAT(response, Catch::Matchers::WithinAbs(0.5, 5e-8));
}
