#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glaze/glaze.hpp>
#include <cfenv>
#include "native_dispatch.hpp"

TEST_CASE("Constrained minimax constructors preserve the bounded inverse problem",
          "[approximation][constrained][inverse]") {
	// Independent exact oracle, Mathematica minimax-checks.wlt:
	// min ||p-1/(2y)|| on [-1,-1/2] U [1/2,1], p=c*T1,
	// subject to |p|<=3/4 on [-1,1], has c=3/4 and error 5/8.
	// Unknown fields are tolerated only for this pre-extension runtime RED.
	constexpr auto source = R"({
		"method":"constrained_lp", "target":"inverse",
		"degree":1, "parity":"odd", "output_scale":0.5,
		"normalization":1, "strict_slack":0.5,
		"physical_domain":[-1,1],
		"fitting_set":[[-1,-0.5],[0.5,1]],
		"constructor_parameters":{"global_bound":0.75,
		  "sampling_nodes":5,"separation_nodes":129,
		  "optimizer_tolerance":1e-10,"max_optimizer_iterations":4096}
	})";
	auto request = test::approximation_bench::Request{};
	auto parsed =
			glz::read<glz::opts{.error_on_unknown_keys = false}>(request, source);
	REQUIRE_FALSE(parsed);
	SECTION("LP constraint generation") { request.method = "constrained_lp"; }
	SECTION("independent active-set exchange") {
		request.method = "constrained_exchange";
	}
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	INFO("failure stage: " << (made.failure ? made.failure->stage : "none"));
	INFO("failure code: " << (made.failure ? made.failure->code : "none"));
	INFO("optimizer termination: " << made.optimizer_termination.value_or("none"));
	REQUIRE_FALSE(made.failure);
	REQUIRE(made.coefficients.size() == 2);
	CHECK(made.coefficients[0] == 0);
	CHECK_THAT(made.coefficients[1], Catch::Matchers::WithinAbs(0.75, 2e-10));
	CHECK_THAT(std::abs(0.5 * made.coefficients[1] - 1.0),
	           Catch::Matchers::WithinAbs(0.625, 2e-10));
	CHECK(made.elapsed_ns.has_value());
	CHECK_FALSE(made.fitting_uniform_upper_bound);
	CHECK_FALSE(made.minimax_optimality_gap);
}

TEST_CASE("Constrained optimizer budgets fail before an unfinished candidate is published",
          "[approximation][constrained][resources]") {
	auto request = test::approximation_bench::Request{};
	request.method = "constrained_lp";
	request.target = "inverse";
	request.degree = 1;
	request.parity = "odd";
	request.output_scale = 0.5;
	request.strict_slack = 0.5;
	request.fitting_set = {{-1, -0.5}, {0.5, 1}};
	request.constructor_parameters.global_bound = 0.75;
	request.constructor_parameters.retain_candidate_on_failure = true;
	auto code = std::string{"resource_limit"};
	auto unit = std::string{};
	SECTION("coefficient count") { request.max_coefficients = 1; unit = "coefficients"; }
	SECTION("modeled bytes") { request.max_workspace_bytes = 8; unit = "bytes"; }
	SECTION("logical work") { request.max_work = 1; unit = "logical_work"; }
	SECTION("optimizer cap is nonconvergence") {
		request.constructor_parameters.max_optimizer_iterations = 1;
		code = "nonconvergence";
		unit = "optimizer_iterations";
	}
	auto made = test::approximation_bench::construct(request, test::approximation_bench::Sequenced{});
	INFO("failure code: " << (made.failure ? made.failure->code : "none"));
	INFO("optimizer termination: " << made.optimizer_termination.value_or("none"));
	REQUIRE(made.failure);
	CHECK(made.failure->code == code);
	REQUIRE(made.failure->exhausted);
	CHECK(made.failure->exhausted->unit == unit);
	CHECK(made.failure->exhausted->requested > made.failure->exhausted->available);
	CHECK(made.coefficients.empty());
	CHECK_FALSE(made.output_owned_bytes);
	CHECK_FALSE(made.fitting_uniform_upper_bound);
}

TEST_CASE("Constrained construction scopes nearest arithmetic to the executor body",
          "[approximation][constrained][rounding]") {
	struct Restore {
		int original{std::fegetround()};
		~Restore() { static_cast<void>(std::fesetround(original)); }
	} restore;
	REQUIRE(std::fesetround(FE_TONEAREST) == 0);
	auto request = test::approximation_bench::Request{};
	request.method = "constrained_exchange";
	request.target = "inverse";
	request.degree = 1;
	request.parity = "odd";
	request.output_scale = 0.5;
	request.strict_slack = 0.5;
	request.fitting_set = {{-1, -0.5}, {0.5, 1}};
	request.constructor_parameters.global_bound = 0.75;
	auto const reference = test::approximation_bench::construct(request, test::approximation_bench::Sequenced{});
	INFO("reference failure: " << (reference.failure ? reference.failure->code : "none"));
	REQUIRE_FALSE(reference.failure);
	for (int mode : {FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO}) {
		REQUIRE(std::fesetround(mode) == 0);
		auto made = test::approximation_bench::construct(request, test::approximation_bench::Sequenced{});
		CHECK(std::fegetround() == mode);
		REQUIRE(std::fesetround(FE_TONEAREST) == 0);
		INFO("failure code: " << (made.failure ? made.failure->code : "none"));
		INFO("optimizer termination: " << made.optimizer_termination.value_or("none"));
		REQUIRE_FALSE(made.failure);
		CHECK(made.coefficients == reference.coefficients);
	}
}

TEST_CASE("Constrained separation retains only the requested completed candidate",
          "[approximation][constrained][retention]") {
	auto request = test::approximation_bench::Request{};
	request.method = "constrained_lp";
	SECTION("LP constraint generation") { request.method = "constrained_lp"; }
	SECTION("independent active-set exchange") { request.method = "constrained_exchange"; }
	request.target = "sign";
	request.degree = 3;
	request.parity = "odd";
	request.fitting_set = {{-1, -0.5}, {0.5, 1}};
	request.strict_slack = 1.0 / 16;
	request.output_scale = 15.0 / 16;
	request.max_iterations = 1;
	request.constructor_parameters.global_bound = 15.0 / 16;
	request.constructor_parameters.sampling_nodes = 2;
	request.constructor_parameters.separation_nodes = 129;
	request.constructor_parameters.retain_candidate_on_failure = true;
	auto made = test::approximation_bench::construct(
	    request, test::approximation_bench::Sequenced{});
	INFO("failure stage: " << (made.failure ? made.failure->stage : "none"));
	INFO("failure code: " << (made.failure ? made.failure->code : "none"));
	INFO("optimizer termination: " << made.optimizer_termination.value_or("none"));
	REQUIRE(made.failure);
	REQUIRE(made.failure->code == "nonconvergence");
	CHECK(made.optimizer_termination == "constraint_generation_iteration_limit");
	REQUIRE(made.coefficients.size() == 4);
	// Exact endpoint optimum checked with Mathematica: the finite fit is zero,
	// but its continuum peak is 35*sqrt(7/3)/48 > 1. No retraction is permitted.
	CHECK(made.coefficients[0] == 0);
	CHECK(made.coefficients[2] == 0);
	CHECK_THAT(made.coefficients[1], Catch::Matchers::WithinAbs(1.25, 2e-10));
	CHECK_THAT(made.coefficients[3], Catch::Matchers::WithinAbs(-0.3125, 2e-10));
	REQUIRE(made.constrained);
	REQUIRE(made.constrained->finite_objective);
	CHECK_THAT(test::approximation_bench::parse_scalar(*made.constrained->finite_objective),
	           Catch::Matchers::WithinAbs(0, 2e-10));
	REQUIRE(made.constrained->sampled_global_max);
	CHECK(test::approximation_bench::parse_scalar(*made.constrained->sampled_global_max) > 1);
	CHECK_FALSE(made.fitting_uniform_upper_bound);
	CHECK_FALSE(made.minimax_optimality_gap);
	request.constructor_parameters.retain_candidate_on_failure = false;
	auto declined = test::approximation_bench::construct(
	    request, test::approximation_bench::Sequenced{});
	REQUIRE(declined.failure);
	CHECK(declined.coefficients.empty());
}

TEST_CASE("Constrained targets preserve soft-filter and Hamiltonian objectives",
          "[approximation][constrained][families]") {
	auto request = test::approximation_bench::Request{};
	request.degree = 2;
	request.parity = "even";
	request.target = "isolated_filter";
	request.strict_slack = 0.25;
	request.output_scale = 0.75;
	request.fitting_set = {{-1, -0.5}, {0, 0}, {0.5, 1}};
	request.target_parameters.gap = 0.5;
	request.constructor_parameters.global_bound = 0.75;
	request.constructor_parameters.sampling_nodes = 5;
	request.constructor_parameters.separation_nodes = 129;
	auto expected = std::vector<double>{3.0 / 32, 0, -3.0 / 8};
	SECTION("soft isolated peak uses the fitting singleton") {}
	SECTION("affine soft peak preserves the standard-coordinate objective") {
		request.physical_domain = {-0.25, 1};
		request.target_parameters.map_center = request.target_parameters.center = 0.375;
		request.target_parameters.map_radius = 0.625;
		request.target_parameters.gap = 0.3125;
		request.fitting_set = {{-0.25, 0.0625}, {0.375, 0.375}, {0.6875, 1}};
	}
	SECTION("window fits its passband and stopbands at equal weight") {
		request.target = "window";
		request.degree = 0;
		request.target_parameters.half_width = 0.25;
		request.target_parameters.transition_width = 0.25;
		request.fitting_set = {{-1, -0.375}, {-0.125, 0.125}, {0.375, 1}};
		expected = {0.375};
	}
	SECTION("zero-time Hamiltonian cosine keeps the normalized constant") {
		request.target = "hamiltonian_cosine";
		request.degree = 0;
		request.target_parameters.effective_time = 0;
		request.fitting_set = {{-1, 1}};
		expected = {0.75};
	}
	SECTION("zero-time Hamiltonian sine remains exactly zero") {
		request.target = "hamiltonian_sine";
		request.degree = 1;
		request.parity = "odd";
		request.target_parameters.effective_time = 0;
		request.fitting_set = {{-1, 1}};
		expected = {0, 0};
	}
	SECTION("unrestricted cosine constant has independent endpoint optimum") {
		request.target = "cosine";
		request.degree = 0;
		request.parity = "unrestricted";
		request.fitting_set = {{-1, 1}};
		// Mathematica 80-digit value of (3/8)*(1+cos(1)); exact dual
		// weights 1/2 at the low/high target values prove this constant optimum.
		expected = {0.5776133647005523940253512277911162264};
	}
	for (auto const& method : {std::string{"constrained_lp"}, std::string{"constrained_exchange"}}) {
		request.method = method;
		auto made = test::approximation_bench::construct(request, test::approximation_bench::Sequenced{});
		INFO("method: " << method << "; target: " << request.target);
		INFO("failure stage: " << (made.failure ? made.failure->stage : "none"));
		INFO("failure code: " << (made.failure ? made.failure->code : "none"));
		INFO("optimizer termination: " << made.optimizer_termination.value_or("none"));
		REQUIRE_FALSE(made.failure);
		REQUIRE(made.coefficients.size() == expected.size());
		for (std::size_t j = 0; j < expected.size(); ++j)
			CHECK_THAT(made.coefficients[j], Catch::Matchers::WithinAbs(expected[j], 2e-10));
		CHECK_FALSE(made.fitting_uniform_upper_bound);
		CHECK_FALSE(made.minimax_optimality_gap);
	}
}

TEST_CASE("Constrained isolated targets preserve physical fitting singletons",
          "[approximation][constrained][roundtrip]") {
	auto request = test::approximation_bench::Request{};
	request.target = "isolated_filter";
	request.degree = 0;
	request.parity = "even";
	request.physical_domain = {-1, 0};
	request.target_parameters.map_center = -0.5;
	request.target_parameters.map_radius = 0.5;
	request.target_parameters.center = -0.1;
	request.target_parameters.gap = 1.0 / 16;
	request.fitting_set = {{-1, -0.25}, {-0.1, -0.1}, {-0.03125, 0}};
	request.strict_slack = 0.25;
	request.output_scale = 0.75;
	request.constructor_parameters.global_bound = 0.75;
	for (auto const& method : {std::string{"constrained_lp"},
	                          std::string{"constrained_exchange"}}) {
		request.method = method;
		auto made = test::approximation_bench::construct(
		    request, test::approximation_bench::Sequenced{});
		INFO("method: " << method);
		INFO("failure stage: " << (made.failure ? made.failure->stage : "none"));
		INFO("failure code: " << (made.failure ? made.failure->code : "none"));
		INFO("optimizer termination: " << made.optimizer_termination.value_or("none"));
		REQUIRE_FALSE(made.failure);
		REQUIRE(made.coefficients.size() == 1);
		// The target values are exactly 0 and 3/4, so their constant minimax
		// midpoint is 3/8. Coordinate roundoff must not erase the singleton.
		// Mathematica confirms that reconstructing this stored -0.1 changes it
		// by 2^-55; an equality test on reconstructed x changes the objective.
		CHECK_THAT(made.coefficients[0], Catch::Matchers::WithinAbs(0.375, 2e-10));
		CHECK_FALSE(made.fitting_uniform_upper_bound);
		CHECK_FALSE(made.minimax_optimality_gap);
	}
}
