#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cfenv>
#include <chebyshev.hpp>
#include <glaze/glaze.hpp>
#include <qsp_solver.hpp>
#include "native_dispatch.hpp"

namespace {
auto explicit_request() -> test::approximation_bench::Request {
	auto request = test::approximation_bench::Request{};
	request.method = "sunderhauf_reciprocal";
	request.target = "inverse";
	request.degree = 3;
	request.parity = "odd";
	request.normalization = 4;
	request.strict_slack = 0.0625;
	request.output_scale = 0.234375;
	request.target_parameters.gap = 0.5;
	request.fitting_set = {{-1, -0.5}, {0.5, 1}};
	return request;
}
auto evaluate(std::vector<double> const& values, double x) -> double {
	auto coefficients = Eigen::Map<Eigen::VectorXd const>{
			values.data(), static_cast<Eigen::Index>(values.size())};
	return qsp_tools::chebyshev::evaluate_chebyshev(coefficients, x);
}
}  // namespace

TEST_CASE("Explicit reciprocal preserves the physical inverse and odd degree",
          "[approximation][reciprocal][explicit]") {
	auto request = test::approximation_bench::Request{};
	request.method = "sunderhauf_reciprocal";
	request.target = "inverse";
	request.degree = 1;
	request.parity = "odd";
	request.strict_slack = 0.0625;
	request.normalization = 2;
	request.output_scale = 0.46875;
	request.target_parameters.gap = 0.5;
	request.fitting_set = {{-1, -0.5}, {0.5, 1}};
	SECTION("unit physical radius") {}
	SECTION("physical dilation changes the inverse amplitude") {
		request.physical_domain = {-2, 2};
		request.target_parameters.map_radius = 2;
		request.target_parameters.gap = 1;
		request.fitting_set = {{-2, -1}, {1, 2}};
	}
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	REQUIRE(made.coefficients.size() == 2);
	CHECK(made.coefficients[0] == 0);
	// Theorem 1 at n=1, a=1/2 gives 2y; physical x=radius*y
	// requires dividing the approximation by radius to represent 1/x.
	CHECK_THAT(made.coefficients[1],
	           Catch::Matchers::WithinAbs(
								 0.9375 / request.target_parameters.map_radius, 1e-15));
	CHECK_FALSE(made.fitting_uniform_upper_bound);
	CHECK_FALSE(made.minimax_optimality_gap);
	CHECK(made.elapsed_ns.has_value());
}

TEST_CASE("Windowed inverse retains the full product and its requested scale",
          "[approximation][reciprocal][window]") {
	constexpr auto source = R"({
		"method":"windowed_inverse", "target":"inverse", "degree":7,
		"parity":"odd", "normalization":4, "strict_slack":0.0625,
		"output_scale":0.234375, "physical_domain":[-1,1],
		"fitting_set":[[-1,-0.5],[0.5,1]],
		"target_parameters":{"gap":0.5},
		"constructor_parameters":{"window_degree":4,"smoothing":2}
	})";
	auto request = test::approximation_bench::Request{};
	REQUIRE_FALSE(
			glz::read<glz::opts{.error_on_unknown_keys = false}>(request, source));
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	// Independent Mathematica 60-digit public formulas: g_2(y)=2y-y^3,
	// high-pass complement of Low--Chuang finite erf at half-width3/8.
	constexpr auto raw = std::array{0.0, 1.055004725095737714492850162102875868,
	                                0.0, -0.027937474128998320620175789540753309,
	                                0.0, -0.071915755935477545606444136833175308,
	                                0.0, 0.006924494483302382906478750022266122};
	REQUIRE(made.coefficients.size() == raw.size());
	for (std::size_t j = 0; j < raw.size(); ++j) {
		if (j % 2 == 0)
			CHECK(made.coefficients[j] == 0);
		else
			CHECK_THAT(
					made.coefficients[j],
					Catch::Matchers::WithinAbs(request.output_scale * raw[j], 3e-15));
	}
	CHECK_FALSE(made.fitting_uniform_upper_bound);
	CHECK_FALSE(made.minimax_optimality_gap);
	REQUIRE(made.reciprocal);
	CHECK(made.reciprocal->inverse_degree == 3);
	CHECK(made.reciprocal->window_degree == 4);
	REQUIRE(made.reciprocal->stored_window_coefficient_l1_upper_bound);
	CHECK(test::approximation_bench::parse_scalar(
						*made.reciprocal->stored_window_coefficient_l1_upper_bound) > 0);
}

TEST_CASE(
		"Explicit reciprocal coefficients agree with exact independent examples",
		"[approximation][reciprocal][coefficients]") {
	auto request = explicit_request();
	auto raw = std::vector<double>{};
	SECTION("gap one half degree three") {
		raw = {0, 14.0 / 9, 0, -8.0 / 9};
	}
	SECTION("gap one half degree five") {
		request.degree = 5;
		raw = {0, 130.0 / 81, 0, -8.0 / 9, 0, 32.0 / 81};
	}
	SECTION("gap one quarter degree three") {
		request.target_parameters.gap = 0.25;
		raw = {0, 44.0 / 25, 0, -64.0 / 25};
		request.fitting_set = {{-1, -0.25}, {0.25, 1}};
	}
	SECTION("gap one quarter degree five") {
		request.degree = 5;
		request.target_parameters.gap = 0.25;
		request.fitting_set = {{-1, -0.25}, {0.25, 1}};
		raw = {0, 1108.0 / 625, 0, -832.0 / 625, 0, 1024.0 / 625};
	}
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	REQUIRE(made.coefficients.size() == raw.size());
	for (std::size_t j = 0; j < raw.size(); ++j)
		CHECK_THAT(made.coefficients[j], Catch::Matchers::WithinAbs(
																				 request.output_scale * raw[j], 2e-14));
	CHECK(evaluate(made.coefficients, 0) == 0);
	CHECK(std::isfinite(evaluate(made.coefficients, 1e-30)));
	CHECK(evaluate(made.coefficients, 1e-30) ==
	      -evaluate(made.coefficients, -1e-30));
	if (request.degree == 3 && request.target_parameters.gap == 0.5)
		CHECK_THAT(
				evaluate(made.coefficients, 1e-30) / 1e-30,
				Catch::Matchers::WithinAbs(request.output_scale * 38.0 / 9, 2e-14));
}

TEST_CASE(
		"A small diagonal inverse distinguishes absolute scaled and residual "
		"errors",
		"[approximation][reciprocal][diagonal]") {
	auto request = explicit_request();
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	// Exact independent oracle: P_3(1/2)=P_3(3/4)=5/3; inverse
	// targets are 2 and4/3. Equal input probabilities give action error1/3.
	auto scaled_error = 0.0, residual_error = 0.0, action_square = 0.0;
	for (auto x : {0.5, 0.75}) {
		auto const value = evaluate(made.coefficients, x);
		CHECK_THAT(value / request.output_scale,
		           Catch::Matchers::WithinAbs(5.0 / 3, 2e-14));
		scaled_error =
				std::max(scaled_error, std::abs(value - request.output_scale / x));
		residual_error = std::max(residual_error,
		                          std::abs(1 - x * value / request.output_scale));
		auto const error = value / request.output_scale - 1 / x;
		action_square += 0.5 * error * error;
	}
	CHECK_THAT(scaled_error, Catch::Matchers::WithinAbs(5.0 / 64, 2e-14));
	CHECK_THAT(scaled_error / request.output_scale,
	           Catch::Matchers::WithinAbs(1.0 / 3, 2e-14));
	CHECK_THAT(residual_error, Catch::Matchers::WithinAbs(0.25, 2e-14));
	CHECK_THAT(std::sqrt(action_square),
	           Catch::Matchers::WithinAbs(1.0 / 3, 2e-14));
}

TEST_CASE(
		"Reciprocal construction preserves non-dyadic inputs under directed "
		"rounding",
		"[approximation][reciprocal][rounding]") {
	struct Restore final {
		int mode{std::fegetround()};
		~Restore() { static_cast<void>(std::fesetround(mode)); }
	} restore;
	REQUIRE(restore.mode != -1);
	REQUIRE(std::fesetround(FE_TONEAREST) == 0);
	auto request = explicit_request();
	request.degree = 7;
	request.physical_domain = {-1.3, 1.3};
	request.target_parameters.map_radius = 1.3;
	request.target_parameters.gap = 0.3;
	request.fitting_set = {{-1.3, -0.3}, {0.3, 1.3}};
	SECTION("explicit inverse") {}
	SECTION("windowed inverse") {
		request.method = "windowed_inverse";
		request.constructor_parameters.window_degree = 4;
		request.constructor_parameters.smoothing = 2.3;
	}
	auto nearest = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(nearest.failure);
	REQUIRE(std::fesetround(FE_UPWARD) == 0);
	auto upward = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(upward.failure);
	CHECK(upward.coefficients == nearest.coefficients);
	CHECK(std::fegetround() == FE_UPWARD);
	request.max_work = 1;
	auto rejected = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE(rejected.failure);
	CHECK(rejected.failure->code == "resource_limit");
	CHECK(std::fegetround() == FE_UPWARD);
}

TEST_CASE("Reciprocal fitting success does not bypass actual global admission",
          "[approximation][reciprocal][admission]") {
	auto request = explicit_request();
	request.degree = 31;
	SECTION("gap growth rejects a fit normalized only by the inverse peak") {
		request.normalization = 2;
	}
	SECTION("larger normalization is admitted for the same fitting polynomial") {
		request.normalization = 8;
	}
	request.output_scale = (1 - request.strict_slack) / request.normalization;
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	for (auto x : {-1.0, -0.75, -0.5, 0.5, 0.75, 1.0})
		CHECK(std::abs(evaluate(made.coefficients, x) / request.output_scale -
		               1 / x) < 1e-6);
	CHECK(std::abs(evaluate(made.coefficients, 0.25) / request.output_scale) > 3);
	using Complex = std::complex<double>;
	auto coefficients = Eigen::VectorX<Complex>(
			static_cast<Eigen::Index>(made.coefficients.size()));
	std::ranges::transform(made.coefficients, coefficients.data(),
	                       [](double x) { return Complex{x, 0}; });
	auto polynomial =
			qsp_tools::polynomial::Chebyshev<Complex>{std::move(coefficients), 0};
	auto options = qsp_tools::solvers::PipelineOptions<double>{};
	options.required_contractivity_margin = request.required_contractivity_margin;
	auto phase_request = qsp_tools::solvers::make_polynomial_phase_request(
			std::move(polynomial), options);
	REQUIRE(phase_request);
	auto admitted = qsp_tools::solvers::admit_qsp(
			test::approximation_bench::Sequenced{}, std::move(*phase_request));
	if (request.normalization == 2) {
		REQUIRE_FALSE(admitted);
		CHECK(admitted.error().code() ==
		      qsp_tools::solvers::PipelineFailureCode::non_contractive_target);
	} else {
		REQUIRE(admitted);
		CHECK(admitted->covers_margin(request.required_contractivity_margin));
	}
}

TEST_CASE(
		"Reciprocal construction rejects invalid promises and capped work before "
		"allocation",
		"[approximation][reciprocal][rejection]") {
	auto request = explicit_request();
	auto code = std::string{"invalid_request"};
	SECTION("no reciprocal through the origin") {
		request.target_parameters.gap = 0;
	}
	SECTION("an odd inverse needs odd total degree") {
		request.degree = 4;
	}
	SECTION("fitting gap agrees with physical promise") {
		request.fitting_set[0][1] = -0.25;
		code = "invalid_fitting_set";
	}
	SECTION("window factor cannot consume the inverse degree") {
		request.method = "windowed_inverse";
		request.constructor_parameters.window_degree = 4;
	}
	SECTION("window factor must have even degree") {
		request.method = "windowed_inverse";
		request.constructor_parameters.window_degree = 1;
	}
	SECTION("explicit family does not silently use a window parameter") {
		request.constructor_parameters.window_degree = 2;
	}
	SECTION("fixed degree cap precedes coefficient allocation") {
		request.degree = 2147483647;
		code = "resource_limit";
	}
	SECTION("coefficient cap") {
		request.max_coefficients = 1;
		code = "resource_limit";
	}
	SECTION("workspace cap") {
		request.max_workspace_bytes = 1;
		code = "resource_limit";
	}
	SECTION("work cap") {
		request.max_work = 1;
		code = "resource_limit";
	}
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE(made.failure);
	CHECK(made.failure->code == code);
	CHECK(made.coefficients.empty());
	CHECK_FALSE(made.elapsed_ns);
	if (code == "resource_limit") {
		REQUIRE(made.failure->exhausted);
		CHECK(made.failure->exhausted->requested >
		      made.failure->exhausted->available);
	}
}
