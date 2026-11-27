#include <qsp_approximation_hamiltonian.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hpx/modules/executors.hpp>

using namespace qsp_tools::approximation;

TEST_CASE(
		"Jacobi-Anger preserves signed physical time and stable-basis metadata",
		"[unit][approximation][jacobi_anger]") {
	auto request =
			FixedDegreeRequest<double>::create({.degree = 16,
			                                    .physical_domain = {-2.0, 2.0},
			                                    .normalization = 2.0,
			                                    .strict_slack = 0.125});
	REQUIRE(request);
	auto executor = hpx::execution::sequenced_executor{};
	for (auto time : {-0.5, 0.0, 0.5}) {
		CAPTURE(time);
		auto cosine = approximate(executor, JacobiAnger<double>{},
		                          HamiltonianCosine<double>{time}, *request);
		auto sine = approximate(executor, JacobiAnger<double>{},
		                        HamiltonianSine<double>{time}, *request);
		REQUIRE(cosine);
		REQUIRE(sine);
		CHECK(cosine->method() == "jacobi_anger_fixed");
		CHECK(cosine->producing_precision() == ScalarPrecision::of<double>());
		CHECK(cosine->domain_map().scale() == 2.0);
		CHECK(cosine->output_scale() == 0.4375);
		CHECK_FALSE(cosine->error().uniform_upper_bound);
		CHECK_FALSE(sine->error().uniform_upper_bound);
		REQUIRE(cosine->coefficients().size() == 17);
		REQUIRE(sine->coefficients().size() == 17);
		for (Eigen::Index n = 0; n < 17; ++n) {
			if (n % 2 == 1)
				CHECK(cosine->coefficients()[n] == 0.0);
			else
				CHECK(sine->coefficients()[n] == 0.0);
		}
		for (auto energy : {-2.0, -0.3, 0.0, 0.8, 2.0}) {
			CHECK_THAT(
					cosine->evaluate(energy),
					Catch::Matchers::WithinAbs(0.4375 * std::cos(time * energy), 1e-14));
			CHECK_THAT(
					sine->evaluate(energy),
					Catch::Matchers::WithinAbs(0.4375 * std::sin(time * energy), 1e-14));
		}
	}
}
