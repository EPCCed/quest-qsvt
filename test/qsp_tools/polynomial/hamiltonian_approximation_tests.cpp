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

TEST_CASE(
		"Jacobi-Anger tail selection separates theorem estimates from stored "
		"accuracy",
		"[unit][approximation][jacobi_anger][jacobi_anger_tail]") {
	auto prototype = FixedDegreeRequest<double>::create(
			{.degree = 0, .physical_domain = {-2.0, 2.0}, .normalization = 2.0});
	REQUIRE(prototype);
	// Independent 80-digit Wolfram enumeration of the stated first-omitted
	// order bounds; these are retained polynomial degrees, not Bessel orders.
	auto const times = std::array{1.0, 4.0, 16.0, 64.0, 128.0};
	auto const kapteyn_degrees = std::array{8, 14, 32, 89, 160};
	auto const factorial_degrees = std::array{7, 13, 32, 98, 185};
	for (std::size_t i = 0; i < times.size(); ++i) {
		for (auto sign : {-1.0, 1.0}) {
			auto target = HamiltonianCosine<double>{sign * times[i] / 2.0};
			auto kapteyn = select_jacobi_anger_degree<JacobiAngerTail::kapteyn>(
					target, *prototype, {.tolerance = 1e-6, .max_degree = 256});
			auto factorial = select_jacobi_anger_degree<JacobiAngerTail::factorial>(
					target, *prototype, {.tolerance = 1e-6, .max_degree = 256});
			REQUIRE(kapteyn);
			REQUIRE(factorial);
			CHECK(kapteyn->request.degree() == kapteyn_degrees[i]);
			CHECK(factorial->request.degree() == factorial_degrees[i]);
			CHECK(kapteyn->first_omitted_order ==
			      static_cast<std::size_t>(kapteyn_degrees[i] + 1));
			CHECK(kapteyn->effective_time == sign * times[i]);
			CHECK(kapteyn->bound == JacobiAngerTail::kapteyn);
			CHECK(kapteyn->log_tail_estimate <= std::log(1e-6));
			CHECK(kapteyn->request.output_scale() == 0.5);
			auto actual =
					approximate(hpx::execution::sequenced_executor{},
					            JacobiAnger<double>{}, target, kapteyn->request);
			REQUIRE(actual);
			CHECK_FALSE(actual->error().uniform_upper_bound);
			CHECK_THAT(actual->evaluate(0.625),
			           Catch::Matchers::WithinAbs(
										 0.5 * std::cos(target.physical_time * 0.625), 1e-6));
		}
	}

	SECTION("zero time needs no tail search and keeps exact degree zero") {
		auto selected = select_jacobi_anger_degree<JacobiAngerTail::kapteyn>(
				HamiltonianSine<double>{0.0}, *prototype,
				{.tolerance = 1e-20,
				 .max_degree = 0,
				 .max_iterations = 0,
				 .max_work = 0});
		REQUIRE(selected);
		CHECK(selected->request.degree() == 0);
		CHECK(selected->first_omitted_order == 1);
		CHECK(selected->log_tail_estimate ==
		      -std::numeric_limits<double>::infinity());
		CHECK(selected->charged_work == 0);
	}

	SECTION("the declared tail domains include the factorial endpoint only") {
		auto factorial = jacobi_anger_log_tail<JacobiAngerTail::factorial>(1.0, 1);
		auto kapteyn = jacobi_anger_log_tail<JacobiAngerTail::kapteyn>(1.0, 1);
		REQUIRE(factorial);
		CHECK_THAT(*factorial, Catch::Matchers::WithinAbs(std::log(2.0), 2e-15));
		REQUIRE_FALSE(kapteyn);
		CHECK(kapteyn.error().code == FailureCode::invalid_request);
		auto near = jacobi_anger_log_tail<JacobiAngerTail::kapteyn>(
				1000.0 - std::ldexp(1.0, -40), 1000);
		REQUIRE(near);
		CHECK_THAT(*near,
		           Catch::Matchers::WithinAbs(17.6633948622947529131, 1e-12));
	}

	SECTION(
			"degree work iteration and precision limits have deterministic "
			"failures") {
		auto target = HamiltonianSine<double>{0.5};
		auto degree = select_jacobi_anger_degree<JacobiAngerTail::kapteyn>(
				target, *prototype, {.tolerance = 1e-6, .max_degree = 2});
		REQUIRE_FALSE(degree);
		REQUIRE(degree.error().exhausted);
		CHECK(degree.error().exhausted->resource == Resource::degree);
		auto work = select_jacobi_anger_degree<JacobiAngerTail::kapteyn>(
				target, *prototype, {.tolerance = 1e-6, .max_work = 0});
		REQUIRE_FALSE(work);
		REQUIRE(work.error().exhausted);
		CHECK(work.error().exhausted->resource == Resource::logical_work);
		auto iterations = select_jacobi_anger_degree<JacobiAngerTail::kapteyn>(
				target, *prototype, {.tolerance = 1e-6, .max_iterations = 0});
		REQUIRE_FALSE(iterations);
		CHECK(iterations.error().code == FailureCode::nonconvergence);
		auto precision = select_jacobi_anger_degree<JacobiAngerTail::kapteyn>(
				target, *prototype, {.tolerance = 1e-20});
		REQUIRE_FALSE(precision);
		CHECK(precision.error().code == FailureCode::nonconvergence);
	}
}

TEST_CASE(
		"Jacobi-Anger scales the completed Bessel coefficient without spurious "
		"overflow",
		"[unit][approximation][jacobi_anger][jacobi_anger_scaling]") {
	auto executor = hpx::execution::sequenced_executor{};
	SECTION("a finite coefficient survives an overflowing scale times two") {
		auto request = FixedDegreeRequest<double>::create(
				{.degree = 1,
				 .normalization = std::ldexp(1.0, -1023),
				 .parity = ParityRequirement::odd});
		REQUIRE(request);
		CHECK(request->output_scale() == std::ldexp(1.0, 1023));
		for (auto time : {-1.0, 1.0}) {
			auto actual = approximate(executor, JacobiAnger<double>{},
			                          HamiltonianSine<double>{time}, *request);
			REQUIRE(actual);
			REQUIRE(actual->coefficients().size() == 2);
			CHECK(std::isfinite(actual->coefficients()[1]));
			CHECK(actual->coefficients()[0] == 0.0);
			// Independent high-precision Jacobi-Anger reference: 2 J_1(1).
			CHECK_THAT(actual->coefficients()[1] / request->output_scale(),
			           Catch::Matchers::WithinRel(
										 time * 0.8801011714898670319184054972, 2e-15));
		}
	}
	SECTION(
			"a representable subnormal coefficient remains explicitly unresolved") {
		auto request = FixedDegreeRequest<double>::create(
				{.degree = 1,
				 .normalization = std::ldexp(1.0, 1023),
				 .strict_slack = 1.0 - std::ldexp(1.0, -51),
				 .parity = ParityRequirement::odd});
		REQUIRE(request);
		CHECK(request->output_scale() == std::numeric_limits<double>::denorm_min());
		// 2 J_1(1) * denorm_min rounds to denorm_min; scale*J_1 first
		// would round to zero. The declared policy publishes neither result.
		auto unresolved = approximate(executor, JacobiAnger<double>{},
		                              HamiltonianSine<double>{1.0}, *request);
		REQUIRE_FALSE(unresolved);
		CHECK(unresolved.error().code == FailureCode::nonconvergence);
	}
}
