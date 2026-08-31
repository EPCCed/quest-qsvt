#include "solver_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <complex>
#include <cstddef>

#include "qsp_oracles.hpp"

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

namespace {

auto check_classic_case(test::oracles::ClassicCase const& oracle) -> void {
	auto const polynomial = monomial_poly(oracle.monomial_coefficients);
	auto result = run_phase(polynomial);
	REQUIRE(result.has_value());
	auto const* outcome = phase_outcome(*result);
	REQUIRE(outcome != nullptr);
	REQUIRE_FALSE(oracle.pyqsp_angles.empty());
	REQUIRE(oracle.pyqsp_samples.size() == oracle.nlft_qsp_samples.size());

	for (std::size_t sample = 0; sample < oracle.pyqsp_samples.size(); ++sample) {
		auto const& pyqsp = oracle.pyqsp_samples[sample];
		auto const& nlft = oracle.nlft_qsp_samples[sample];
		REQUIRE(pyqsp.x == nlft.x);
		auto const response = std::imag(
				eval_qsp_sequence(outcome->phases.values(), wx_signal(pyqsp.x))(0, 0));
		auto const target = eval_real_poly(polynomial, pyqsp.x);
		INFO("case=" << oracle.name);
		INFO("x=" << pyqsp.x);
		CHECK_THAT(pyqsp.value, Catch::Matchers::WithinAbs(target, 5e-8));
		CHECK_THAT(nlft.value, Catch::Matchers::WithinAbs(target, 5e-8));
		CHECK_THAT(response, Catch::Matchers::WithinAbs(pyqsp.value, 5e-8));
		CHECK_THAT(response, Catch::Matchers::WithinAbs(nlft.value, 5e-8));
	}
}

}  // namespace

TEST_CASE("Classic oracle fixtures match dense-grid Wx action",
          "[unit][qsp][pipeline][classic][oracle]") {
	auto const fixture = test::oracles::load_classic();
	if (!fixture) {
		SKIP(
				"Classic oracle fixtures are not committed yet. Regenerate with "
				"`test/data/gen_qsp_oracles.py`.");
	}
	for (auto const& oracle : fixture->cases) {
		check_classic_case(oracle);
	}
}
