#include "late_inverse_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Polynomial;
using qsp_pipeline_test::Scalar;

auto sign_source() -> Polynomial {
	// Exact stored binomial-sign-7 fixture, including its 15/16 output scale.
	return Polynomial{{Scalar{}, Scalar{0x1.1f1cp+0, 0.0}, Scalar{},
	                   Scalar{-0x1.cb6p-3, 0.0}, Scalar{},
	                   Scalar{0x1.6f8p-5, 0.0}, Scalar{},
	                   Scalar{-0x1.2cp-8, 0.0}},
	                  0};
}

auto sign_target() -> polynomial::Laurent<Scalar> {
	// The phase lift has coefficient l1 norm 5715/4096 and value 15/16 at one.
	return polynomial::Laurent<Scalar>{
			{Scalar{-0x1.2cp-9, 0.0}, Scalar{0x1.6f8p-6, 0.0},
			 Scalar{-0x1.cb6p-4, 0.0}, Scalar{0x1.1f1cp-1, 0.0},
			 Scalar{0x1.1f1cp-1, 0.0}, Scalar{-0x1.cb6p-4, 0.0},
			 Scalar{0x1.6f8p-6, 0.0}, Scalar{-0x1.2cp-9, 0.0}},
			0};
}
}  // namespace

TEST_CASE("Admission bounds work by the requested sign target margin",
          "[unit][qsp][pipeline][admission-work]") {
	auto const scheduled = GENERATE(false, true);
	CAPTURE(scheduled);
	qsp_pipeline_test::with_executor(scheduled, [&](auto executor) {
		auto options = Options{};
		options.required_contractivity_margin = 0x1p-5;
		options.norm.max_work = 65536;
		auto source = sign_source();
		auto const expected = sign_target();
		auto request = make_polynomial_phase_request(source, options);
		REQUIRE(request);
		auto admitted = admit_qsp(executor, std::move(*request));
		INFO("admission code="
		     << (admitted ? -1 : static_cast<int>(admitted.error().code())));
		REQUIRE(admitted);
		CHECK(admitted->route() == PipelineRoute::phases);
		CHECK(admitted->polynomial().offset() == expected.offset());
		CHECK(admitted->polynomial().coeffs_dense() == expected.coeffs_dense());
		CHECK(std::get<PolynomialSourceSnapshot<double>>(admitted->source())
		          .coefficients == source.coeffs_dense());
		CHECK(admitted->covers_margin(options.required_contractivity_margin));
		CHECK(admitted->gap_lower_bound() >= options.required_contractivity_margin);
		auto const& bound = admitted->norm_enclosure();
		CHECK(bound.center() == Scalar{});
		CHECK(bound.radius() == 1.0);
		CHECK(bound.rigor() == polynomial::SupNormRigor::OutwardRounded);
		CHECK(bound.lower_bound() <= 0x1.ep-1);
		CHECK(bound.upper_bound() >= 0x1.ep-1);
		CHECK(bound.upper_bound() <= 0x1.fp-1);
		CHECK(bound.work().adaptive_work_units() > 0);
		// The larger safety cap bounds a regressed run. Admission must establish
		// this visible gap without spending that cap on generic norm accuracy.
		CHECK(bound.work().adaptive_work_units() <= 16384);
	});
}
