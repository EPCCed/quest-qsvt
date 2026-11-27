#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cfenv>
#include <cmath>
#include <limits>
#include "native_dispatch.hpp"

namespace bench = test::approximation_bench;
namespace {
auto hamiltonian_request() -> bench::Request {
	auto input = bench::Request{};
	input.method = "jacobi_anger_kapteyn";
	input.target = "hamiltonian_cosine";
	input.parity = "even";
	input.route = "phases";
	input.normalization = 2;
	input.strict_slack = 0.0625;
	input.output_scale = 0.46875;
	input.constructor_parameters.degree_mode = "tolerance";
	input.constructor_parameters.approximation_tolerance = 1e-6;
	input.constructor_parameters.max_degree = 256;
	input.max_iterations = 300;
	return input;
}

TEST_CASE("Hamiltonian fixed construction preserves signed zero and parity",
          "[approximation][hamiltonian][fixed]") {
	auto input = hamiltonian_request();
	input.method = "jacobi_anger_fixed";
	input.constructor_parameters.degree_mode = "fixed";
	input.degree = 8;
	for (auto const time : {0.0, -0.0}) {
		input.target_parameters.effective_time = time;
		for (bool cosine : {true, false}) {
			input.target = cosine ? "hamiltonian_cosine" : "hamiltonian_sine";
			input.parity = cosine ? "even" : "odd";
			auto const result = bench::construct(input, bench::Sequenced{});
			REQUIRE_FALSE(result.failure);
			REQUIRE(result.coefficients.size() == 9);
			CHECK(result.coefficients[0] == (cosine ? input.output_scale : 0));
			for (std::size_t n = 1; n < result.coefficients.size(); ++n)
				CHECK(result.coefficients[n] == 0);
		}
	}
}

TEST_CASE("Hamiltonian signed time preserves cosine and reverses sine",
          "[approximation][hamiltonian][fixed]") {
	auto input = hamiltonian_request();
	input.method = "jacobi_anger_fixed";
	input.constructor_parameters.degree_mode = "fixed";
	input.degree = 128;
	for (auto const time : {1.0, 4.0, 16.0, 64.0}) {
		for (bool cosine : {true, false}) {
			input.target = cosine ? "hamiltonian_cosine" : "hamiltonian_sine";
			input.parity = cosine ? "even" : "odd";
			input.target_parameters.effective_time = time;
			auto const positive = bench::construct(input, bench::Sequenced{});
			input.target_parameters.effective_time = -time;
			auto const negative = bench::construct(input, bench::Sequenced{});
			REQUIRE_FALSE(positive.failure);
			REQUIRE_FALSE(negative.failure);
			for (std::size_t n = 0; n < positive.coefficients.size(); ++n) {
				CHECK(positive.coefficients[n] ==
				      (cosine ? 1 : -1) * negative.coefficients[n]);
				if (n % 2 == (cosine ? 1U : 0U))
					CHECK(positive.coefficients[n] == 0);
			}
			for (double x : {-1.0, -0.5, 0.0, 0.25, 1.0}) {
				double first = 0, second = 0;
				for (std::size_t n = positive.coefficients.size() - 1; n > 0; --n) {
					auto const next = positive.coefficients[n] + 2 * x * first - second;
					second = first;
					first = next;
				}
				auto const value = positive.coefficients[0] + x * first - second;
				auto const expected =
						input.output_scale *
						(cosine ? std::cos(time * x) : std::sin(time * x));
				CHECK_THAT(value, Catch::Matchers::WithinAbs(expected, 3e-14));
			}
		}
	}
}

TEST_CASE("Hamiltonian tail choices agree with independent bounded enumeration",
          "[approximation][hamiltonian][tail]") {
	auto input = hamiltonian_request();
	auto const times = std::array{1.0, 4.0, 16.0, 64.0, 128.0};
	auto const kapteyn = std::array<std::size_t, 5>{8, 14, 32, 89, 160};
	auto const factorial = std::array<std::size_t, 5>{7, 13, 32, 98, 185};
	for (std::size_t i = 0; i < times.size(); ++i) {
		input.target_parameters.effective_time = times[i];
		for (bool improved : {false, true}) {
			input.method =
					improved ? "jacobi_anger_kapteyn" : "jacobi_anger_factorial";
			auto const result = bench::construct(input, bench::Sequenced{});
			REQUIRE_FALSE(result.failure);
			CHECK(result.coefficients.size() ==
			      1 + (improved ? kapteyn[i] : factorial[i]));
			CHECK(result.first_omitted_order == result.coefficients.size());
			CHECK_FALSE(result.fitting_uniform_upper_bound);
		}
	}
}

TEST_CASE(
		"Hamiltonian fixed tails enforce strict Kapteyn and conservative factorial "
		"domains",
		"[approximation][hamiltonian][tail]") {
	auto input = hamiltonian_request();
	input.constructor_parameters.degree_mode = "fixed";
	input.degree = 0;
	auto invalid = bench::construct(input, bench::Sequenced{});
	REQUIRE(invalid.failure);
	CHECK(invalid.failure->code == "invalid_tail_domain");
	input.method = "jacobi_anger_factorial";
	auto valid = bench::construct(input, bench::Sequenced{});
	REQUIRE_FALSE(valid.failure);
	REQUIRE(valid.numerical_tail_log_estimate);
	CHECK_THAT(bench::parse_scalar(*valid.numerical_tail_log_estimate),
	           Catch::Matchers::WithinAbs(std::log(2.0), 2e-15));
	input.method = "jacobi_anger_fixed";
	input.target_parameters.effective_time = 64;
	auto low = bench::construct(input, bench::Sequenced{});
	REQUIRE_FALSE(low.failure);
	CHECK(low.coefficients.size() == 1);
	CHECK_FALSE(low.numerical_tail_log_estimate);
}

TEST_CASE(
		"Hamiltonian stable tail handles near-boundary cancellation and tiny time",
		"[approximation][hamiltonian][tail]") {
	auto input = hamiltonian_request();
	input.constructor_parameters.degree_mode = "fixed";
	input.target_parameters.effective_time = 1000 - std::ldexp(1.0, -40);
	input.degree = 999;
	auto result = bench::construct(input, bench::Sequenced{});
	REQUIRE_FALSE(result.failure);
	REQUIRE(result.numerical_tail_log_estimate);
	CHECK_THAT(bench::parse_scalar(*result.numerical_tail_log_estimate),
	           Catch::Matchers::WithinAbs(17.6633948622947529131, 1e-12));
	input.target_parameters.effective_time =
			std::numeric_limits<double>::denorm_min();
	input.degree = 32767;
	result = bench::construct(input, bench::Sequenced{});
	REQUIRE(result.failure);
	CHECK(result.coefficients.empty());
	REQUIRE(result.numerical_tail_log_estimate);
	CHECK_THAT(bench::parse_scalar(*result.numerical_tail_log_estimate),
	           Catch::Matchers::WithinAbs(-24724452.3325740532499, 2e-8));
}

TEST_CASE("Hamiltonian degree work bytes and precision limits are distinct",
          "[approximation][hamiltonian][limits]") {
	auto input = hamiltonian_request();
	input.constructor_parameters.max_degree = 7;
	auto result = bench::construct(input, bench::Sequenced{});
	REQUIRE(result.failure);
	REQUIRE(result.failure->exhausted);
	CHECK(result.failure->exhausted->unit == "degree");
	input.constructor_parameters.max_degree = 8;
	result = bench::construct(input, bench::Sequenced{});
	REQUIRE_FALSE(result.failure);
	REQUIRE(result.charged_work);
	auto const work = *result.charged_work;
	input.max_work = work - 1;
	result = bench::construct(input, bench::Sequenced{});
	REQUIRE(result.failure);
	REQUIRE(result.failure->exhausted);
	CHECK(result.failure->exhausted->unit == "logical_work");
	input.max_work = work;
	input.max_workspace_bytes = 9 * sizeof(double) - 1;
	result = bench::construct(input, bench::Sequenced{});
	REQUIRE(result.failure);
	REQUIRE(result.failure->exhausted);
	CHECK(result.failure->exhausted->unit == "bytes");
	input.max_workspace_bytes = 9 * sizeof(double);
	result = bench::construct(input, bench::Sequenced{});
	REQUIRE_FALSE(result.failure);
	input.max_iterations = 1;
	result = bench::construct(input, bench::Sequenced{});
	REQUIRE(result.failure);
	CHECK(result.failure->code == "nonconvergence");
	input.constructor_parameters.approximation_tolerance = 1e-18;
	result = bench::construct(input, bench::Sequenced{});
	REQUIRE(result.failure);
	CHECK(result.failure->code == "unresolved_requested_accuracy");
}

TEST_CASE("Remez Hamiltonian zero time gives the exact constant target",
          "[approximation][hamiltonian][remez-time]") {
	auto input = hamiltonian_request();
	input.method = "certified_remez";
	input.constructor_parameters.degree_mode = "fixed";
	input.parity = "unrestricted";
	input.target_parameters.effective_time = 0;
	input.degree = 0;
	auto const result = bench::construct(input, bench::Sequenced{});
	INFO("stage=" << (result.failure ? result.failure->stage : "absent"));
	INFO("code=" << (result.failure ? result.failure->code : "absent"));
	INFO("cause=" << (result.failure
												? result.failure->remez_cause.value_or("absent")
												: "absent"));
	INFO("termination=" << result.optimizer_termination.value_or("absent"));
	REQUIRE_FALSE(result.failure);
	REQUIRE(result.coefficients.size() == 1);
	// Remez's floating-point linear solve need not return the exact constant's
	// bits. Eight relative binary64 epsilons allow its rounding while decisively
	// distinguishing a fit to cos(x), which would ignore the declared zero time.
	CHECK_THAT(
			result.coefficients[0],
			Catch::Matchers::WithinAbs(
					input.output_scale,
					8 * std::numeric_limits<double>::epsilon() * input.output_scale));
	CHECK(result.optimizer_termination == "certified");
	REQUIRE(result.fitting_uniform_upper_bound);
	// The exported fitting bound promises the stored polynomial's scaled error.
	CHECK(std::abs(result.coefficients[0] - input.output_scale) <=
	      bench::parse_scalar(*result.fitting_uniform_upper_bound));
}

TEST_CASE("Hamiltonian Remez rejection preserves its optimizer termination",
          "[approximation][hamiltonian][remez-time]") {
	auto input = hamiltonian_request();
	input.method = "certified_remez";
	input.constructor_parameters.degree_mode = "fixed";
	input.parity = "unrestricted";
	input.target_parameters.effective_time = 2;
	input.degree = 8;
	auto const result = bench::construct(input, bench::Sequenced{});
	// Actual bounded Remez rejection, retained rather than retried or relaxed.
	REQUIRE(result.failure);
	CHECK(result.failure->stage == "approximation");
	CHECK(result.failure->code == "nonconvergence");
	CHECK(result.optimizer_termination == "insufficient_alternation");
}

TEST_CASE(
		"Hamiltonian arithmetic restores rounding while preserving nearest results",
		"[approximation][hamiltonian][rounding]") {
	struct Restore final {
		int previous{std::fegetround()};
		~Restore() { static_cast<void>(std::fesetround(previous)); }
	} restore;
	REQUIRE(std::fesetround(FE_TONEAREST) == 0);
	auto input = hamiltonian_request();
	input.target_parameters.effective_time = 4;
	auto const nearest = bench::construct(input, bench::Sequenced{});
	REQUIRE_FALSE(nearest.failure);
	for (auto mode : {FE_UPWARD, FE_DOWNWARD}) {
		REQUIRE(std::fesetround(mode) == 0);
		auto const directed = bench::construct(input, bench::Sequenced{});
		CHECK(std::fegetround() == mode);
		REQUIRE(std::fesetround(FE_TONEAREST) == 0);
		REQUIRE_FALSE(directed.failure);
		CHECK(directed.coefficients == nearest.coefficients);
		CHECK(directed.numerical_tail_log_estimate ==
		      nearest.numerical_tail_log_estimate);
	}
}
}  // namespace

TEST_CASE(
		"Hamiltonian tail search distinguishes retained degree from first omitted "
		"order",
		"[approximation][hamiltonian][tail]") {
	auto input = hamiltonian_request();
	input.target_parameters.effective_time = 64;
	auto const result = bench::construct(input, bench::Sequenced{});
	REQUIRE_FALSE(result.failure);
	REQUIRE(result.first_omitted_order);
	// Independent Mathematica 80-digit enumeration, unscaled tail epsilon=1e-6.
	CHECK(*result.first_omitted_order == 90);
	CHECK(result.coefficients.size() == 90);
	REQUIRE(result.numerical_tail_log_estimate);
	CHECK_THAT(bench::parse_scalar(*result.numerical_tail_log_estimate),
	           Catch::Matchers::WithinAbs(-14.09201065020092020465, 2e-12));
	CHECK_FALSE(result.fitting_uniform_upper_bound);
}
