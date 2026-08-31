#include "solver_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <complex>

#include "qsp.hpp"
#include "qsp_oracles.hpp"

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

TEST_CASE("py-qsp 0.2.0 Wx convention fixtures preserve response and order",
          "[unit][qsp][convention][oracle]") {
	auto const fixture = test::oracles::load_pyqsp_conventions();
	REQUIRE(fixture);
	CHECK(fixture->pyqsp_version == "0.2.0");
	REQUIRE(fixture->cases.size() == 12U);

	for (auto const& oracle : fixture->cases) {
		INFO("case=" << oracle.name);
		INFO("convention=" << oracle.convention);
		CHECK(oracle.max_target_error < 1e-4);
		REQUIRE_FALSE(oracle.angles.empty());
		if (oracle.convention == "pyqsp-wx-symmetric") {
			auto phases = make_pyqsp_wx_symmetric_phases<Real>(oracle.angles);
			REQUIRE(phases);
			for (auto const& sample : oracle.samples) {
				auto const unitary =
						eval_qsp_sequence(phases->values(), wx_signal(sample.x));
				CHECK_THAT(std::imag(unitary(0, 0)),
				           Catch::Matchers::WithinAbs(sample.value, 1e-12));
				auto const canonical = lower_to_canonical(*phases);
				CHECK_THAT(std::imag(eval_qsp_sequence(canonical.values(),
				                                       wx_signal(sample.x))(0, 0)),
				           Catch::Matchers::WithinAbs(sample.value, 1e-12));
			}
			continue;
		}

		REQUIRE(oracle.convention == "pyqsp-wx-laurent");
		auto phases = make_pyqsp_wx_laurent_phases<Real>(oracle.angles);
		REQUIRE(phases);
	Eigen::Vector2cd const plus =
				(Eigen::Vector2cd{} << 1.0, 1.0).finished() / std::sqrt(2.0);
		for (auto const& sample : oracle.samples) {
			auto const unitary =
					eval_qsp_sequence(phases->values(), wx_signal(sample.x));
			auto const expectation = (plus.adjoint() * unitary * plus)(0, 0);
			CHECK_THAT(std::real(expectation),
			           Catch::Matchers::WithinAbs(sample.value, 1e-12));
			auto const canonical = lower_to_canonical(*phases);
			CHECK_THAT(std::imag(eval_qsp_sequence(canonical.values(),
			                                       wx_signal(sample.x))(0, 0)),
			           Catch::Matchers::WithinAbs(sample.value, 1e-12));
		}
	}
}
