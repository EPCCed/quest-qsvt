#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <glaze/glaze.hpp>
#include "native_dispatch.hpp"

TEST_CASE(
		"Analytic isolated filter preserves its hard-peak objective with strict "
		"slack",
		"[approximation][analytic_filter][lin_tong]") {
	// Independent exact oracle: R_1(y; 1/8) = 1/65 - (64/65) T_2(y).
	// Strict normalization changes the requested unit peak to amplitude 15/16.
	// Unknown fields are tolerated only here so the pre-extension implementation
	// reaches the existing constructor seam and fails on unsupported behavior.
	constexpr auto source = R"({
		"method":"lin_tong_isolated", "target":"isolated_filter",
		"degree":2, "parity":"even", "output_scale":0.9375,
		"normalization":1, "strict_slack":0.0625,
		"physical_domain":[-1,1],
		"fitting_set":[[-1,-0.125],[0,0],[0.125,1]],
		"target_parameters":{"map_center":0,"map_radius":1,
		                     "center":0,"gap":0.125}
	})";
	auto request = test::approximation_bench::Request{};
	auto parsed =
			glz::read<glz::opts{.error_on_unknown_keys = false}>(request, source);
	REQUIRE_FALSE(parsed);
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	REQUIRE(made.coefficients.size() == 3);
	CHECK_THAT(made.coefficients[0],
	           Catch::Matchers::WithinAbs(3.0 / 208.0, 1e-16));
	CHECK(made.coefficients[1] == 0.0);
	CHECK_THAT(made.coefficients[2],
	           Catch::Matchers::WithinAbs(-12.0 / 13.0, 2e-15));
	CHECK_THAT(made.coefficients[0] - made.coefficients[2],
	           Catch::Matchers::WithinAbs(15.0 / 16.0, 2e-15));
	CHECK(made.elapsed_ns.has_value());
}

TEST_CASE(
		"Integrated-Gaussian sign and window constructors match source "
		"coefficients",
		"[approximation][analytic_filter][erf]") {
	auto request = test::approximation_bench::Request{};
	request.strict_slack = 0.0625;
	request.output_scale = 0.9375;
	request.constructor_parameters.smoothing = 2;
	auto raw = std::vector<double>{};
	SECTION("odd sign has an excluded transition and no constant term") {
		request.method = "erf_sign";
		request.target = "sign";
		request.degree = 7;
		request.parity = "odd";
		request.target_parameters.transition_width = 0.5;
		request.fitting_set = {{-1, -0.25}, {0.25, 1}};
		raw = {0, 1.182039490698208639418717032746348,
		       0, -0.232076242696763376224127865593232,
		       0, 0.055078559425109378564056655030721,
		       0, -0.009282118806167896413461873477222};
	}
	SECTION("even central-pass window uses the corrected half difference") {
		request.method = "erf_window";
		request.target = "window";
		request.degree = 4;
		request.parity = "even";
		request.target_parameters.half_width = 0.5;
		request.target_parameters.transition_width = 0.25;
		request.fitting_set = {{-1, -0.625}, {-0.375, 0.375}, {0.625, 1}};
		raw = {0.387105233805404148020614310207466, 0,
		       -0.329567887277350090602328996195985, 0,
		       0.052698518422324431791259305794104};
	}
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	REQUIRE(made.coefficients.size() == raw.size());
	// Independent 80-digit Mathematica evaluations of Low--Chuang Eq. (70),
	// followed by its exact shifted-erf identity for the central-pass window.
	for (std::size_t j = 0; j < raw.size(); ++j) {
		if (raw[j] == 0)
			CHECK(made.coefficients[j] == 0);
		else
			CHECK_THAT(made.coefficients[j],
			           Catch::Matchers::WithinAbs(0.9375 * raw[j], 3e-15));
	}
	CHECK_FALSE(made.fitting_uniform_upper_bound);
}

TEST_CASE(
		"Gaussian-damped sign coefficients match an independent high-precision "
		"reference",
		"[approximation][analytic_filter][rule_sign]") {
	auto request = test::approximation_bench::Request{};
	request.method = "rule_gaussian_sign";
	request.target = "sign";
	request.degree = 7;
	request.parity = "odd";
	request.strict_slack = 0.0625;
	request.output_scale = 0.9375;
	request.target_parameters.transition_width = 0.5;
	request.constructor_parameters.smoothing = 2;
	request.fitting_set = {{-1, -0.25}, {0.25, 1}};
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	// Mathematica 15.0.1, 80 decimal digits, Rule Eq. (22), N=7, a=0, k=2.
	constexpr auto raw = std::array{0.0, 1.196097860414894697637460947571445,
	                                0.0, -0.241823341452771802535433624033889,
	                                0.0, 0.053377101429513944215168777216330,
	                                0.0, -0.008507172278733163663641999214927};
	REQUIRE(made.coefficients.size() == raw.size());
	for (std::size_t j = 0; j < raw.size(); ++j) {
		if (j % 2 == 0)
			CHECK(made.coefficients[j] == 0);
		else
			CHECK_THAT(made.coefficients[j],
			           Catch::Matchers::WithinAbs(0.9375 * raw[j], 2e-15));
	}
	CHECK_FALSE(made.fitting_uniform_upper_bound);
	CHECK_FALSE(made.minimax_optimality_gap);
}

TEST_CASE("Gaussian-damped central-pass window retains its constant term",
          "[approximation][analytic_filter][rule_window]") {
	auto request = test::approximation_bench::Request{};
	request.method = "rule_gaussian_window";
	request.target = "window";
	request.degree = 4;
	request.parity = "even";
	request.strict_slack = 0.0625;
	request.output_scale = 0.9375;
	request.target_parameters.half_width = 0.5;
	request.target_parameters.transition_width = 0.25;
	request.constructor_parameters.smoothing = 2;
	request.fitting_set = {{-1, -0.625}, {-0.375, 0.375}, {0.625, 1}};
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	// Independent 80-digit Mathematica evaluation of the central-pass
	// complement of Rule Eq. (23): a=1/2, k=2, N=4.
	constexpr auto raw =
			std::array{1.0 / 3.0, 0.0, -0.429375375484384330564990942731237, 0.0,
			           0.101411282974718712085493856473501};
	REQUIRE(made.coefficients.size() == raw.size());
	for (std::size_t j = 0; j < raw.size(); ++j) {
		if (j % 2 != 0)
			CHECK(made.coefficients[j] == 0);
		else
			CHECK_THAT(made.coefficients[j],
			           Catch::Matchers::WithinAbs(0.9375 * raw[j], 3e-15));
	}
	CHECK_FALSE(made.fitting_uniform_upper_bound);
	CHECK_FALSE(made.minimax_optimality_gap);
}

TEST_CASE("Shifted filters retain physical mapping and mixed parity",
          "[approximation][analytic_filter][shifted]") {
	auto request = test::approximation_bench::Request{};
	request.parity = "unrestricted";
	request.strict_slack = 0.0625;
	request.output_scale = 0.9375;
	request.target_parameters.center = 0.25;
	request.constructor_parameters.smoothing = 2;
	auto raw = std::vector<double>{};
	SECTION("isolated hard peak uses a safe shifted global radius") {
		request.method = "lin_tong_isolated";
		request.target = "isolated_filter";
		request.degree = 2;
		request.target_parameters.gap = 0.125;
		request.fitting_set = {{-1, 0.125}, {0.25, 0.25}, {0.375, 1}};
		// Exact source polynomial R_1((4y-1)/5;1/10), independently
		// expanded by Mathematica: the central unit peak is at physical x=1/4.
		raw = {29.0 / 101.0, 64.0 / 101.0, -64.0 / 101.0};
	}
	SECTION("Gaussian-damped shifted window") {
		request.method = "rule_gaussian_window";
		raw = {0.451124567677567696799882352224707,
		       0.264415724933394775440026785215834,
		       -0.305953786439839559913376699986465,
		       -0.083076123012889568946699829541262,
		       0.041538061506444784473349914770631};
	}
	SECTION("integrated-Gaussian shifted window") {
		request.method = "erf_window";
		raw = {0.478119477800926387026276205803283,
		       0.205527119571058036170065604652114,
		       -0.227112432716842123431765416305379,
		       -0.043170626291568174523399623306530,
		       0.021585313145784087261699811653265};
	}
	if (request.method != "lin_tong_isolated") {
		request.target = "window";
		request.degree = 4;
		request.target_parameters.half_width = 0.625;
		request.target_parameters.transition_width = 0.15625;
		request.fitting_set = {
				{-1, -0.453125}, {-0.296875, 0.796875}, {0.953125, 1}};
	}
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	REQUIRE(made.coefficients.size() == raw.size());
	// The window references use 80-digit public formulas followed by the exact
	// substitution y -> (4y-1)/5; no binary64 recurrence is used as the oracle.
	for (std::size_t j = 0; j < raw.size(); ++j)
		CHECK_THAT(made.coefficients[j],
		           Catch::Matchers::WithinAbs(0.9375 * raw[j], 4e-15));
	CHECK(made.coefficients[1] != 0);
	CHECK_FALSE(made.fitting_uniform_upper_bound);

	// Translate and dilate the physical problem without changing its polynomial
	// coordinate: physical x'=4+2x, with the same stored coefficients.
	request.physical_domain = {2, 6};
	request.target_parameters.map_center = 4;
	request.target_parameters.map_radius = 2;
	request.target_parameters.center = 4.5;
	request.target_parameters.gap *= 2;
	request.target_parameters.half_width *= 2;
	request.target_parameters.transition_width *= 2;
	for (auto& piece : request.fitting_set)
		for (auto& endpoint : piece)
			endpoint = 4 + 2 * endpoint;
	auto mapped = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(mapped.failure);
	CHECK(mapped.coefficients == made.coefficients);
}

TEST_CASE("Analytic filters cover endpoint bands and narrow isolated gaps",
          "[approximation][analytic_filter][boundary]") {
	auto request = test::approximation_bench::Request{};
	request.parity = "even";
	request.degree = 4;
	request.strict_slack = 0.0625;
	request.output_scale = 0.9375;
	auto raw = std::vector<double>{};
	SECTION("endpoint-adjacent window retains both short stopbands") {
		request.method = "rule_gaussian_window";
		request.target = "window";
		request.constructor_parameters.smoothing = 2;
		request.target_parameters.half_width = 0.96875;
		request.target_parameters.transition_width = 0.03125;
		request.fitting_set = {
				{-1, -0.984375}, {-0.953125, 0.953125}, {0.984375, 1}};
		raw = {0.840427649300927081710244541641143, 0,
		       -0.238269531058303107096938364132942, 0,
		       -0.098701562689733829345434951567071};
	}
	SECTION("narrow isolated gap retains the finite hard-peak polynomial") {
		request.method = "lin_tong_isolated";
		request.target = "isolated_filter";
		request.target_parameters.gap = 0.015625;
		request.fitting_set = {{-1, -0.015625}, {0, 0}, {0.015625, 1}};
		raw = {8193.0 / 16801793.0, 0, -16384.0 / 16801793.0, 0,
		       16777216.0 / 16801793.0};
	}
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	REQUIRE(made.coefficients.size() == raw.size());
	// Independent Mathematica exact rational / 80-digit source references.
	for (std::size_t j = 0; j < raw.size(); ++j) {
		CHECK(std::isfinite(made.coefficients[j]));
		CHECK_THAT(made.coefficients[j],
		           Catch::Matchers::WithinAbs(0.9375 * raw[j], 4e-15));
	}
}

TEST_CASE("Analytic construction rejects incompatible promises before work",
          "[approximation][analytic_filter][rejection]") {
	auto request = test::approximation_bench::Request{};
	request.method = "rule_gaussian_sign";
	request.target = "sign";
	request.degree = 7;
	request.parity = "odd";
	request.strict_slack = 0.0625;
	request.output_scale = 0.9375;
	request.target_parameters.transition_width = 0.5;
	request.constructor_parameters.smoothing = 2;
	request.fitting_set = {{-1, -0.25}, {0.25, 1}};
	auto code = std::string{};
	SECTION("strict slack must remain explicit") {
		request.strict_slack = 0;
		request.output_scale = 1;
		code = "invalid_request";
	}
	SECTION("a fitting set may not enter the excluded transition") {
		request.fitting_set[0][1] = -0.125;
		code = "invalid_fitting_set";
	}
	SECTION("a shifted sign cannot claim parity around the original center") {
		request.target_parameters.center = 0.125;
		code = "unsupported_request";
	}
	SECTION("coefficient count is preflighted") {
		request.max_coefficients = 2;
		code = "resource_limit";
	}
	SECTION("modeled workspace is preflighted") {
		request.max_workspace_bytes = 1;
		code = "resource_limit";
	}
	SECTION("coefficient work is preflighted") {
		request.max_work = 1;
		code = "resource_limit";
	}
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE(made.failure);
	CHECK(made.failure->code == code);
	CHECK(made.coefficients.empty());
	CHECK_FALSE(made.elapsed_ns);
	CHECK(made.target_evaluations == 0);
	if (code == "resource_limit") {
		REQUIRE(made.failure->exhausted);
		CHECK(made.failure->exhausted->requested >
		      made.failure->exhausted->available);
	}
}
