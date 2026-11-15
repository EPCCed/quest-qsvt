#include "late_inverse_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Scalar;

constexpr auto required_margin = 0x1.fffffffffe800p-2;
constexpr auto admissible_upper = 0x1.0000000000c00p-1;

auto target_polynomial() -> polynomial::Laurent<Scalar> {
	return polynomial::Laurent<Scalar>{
			{Scalar{0.5, 0.0}, Scalar{0x1p-42, 0.0}, Scalar{-0x1p-42, 0.0}}, 0};
}
}  // namespace

TEST_CASE("Generic norm accuracy can leave the admission margin undecided",
          "[unit][qsp][pipeline][admission-threshold]") {
	auto target = target_polynomial();
	REQUIRE(target.offset() == 0);
	REQUIRE(target.size() == 3);
	CHECK(required_margin == 0.5 - 1.5 * 0x1p-42);
	CHECK(admissible_upper == 1.0 - required_margin);
	auto input =
			polynomial::make_certified_disc_norm_input(target, Scalar{}, 1.0);
	REQUIRE(input);
	auto options = polynomial::SupNormOptions<double>{};
	options.maximum_adaptive_work = 0;
	auto config = polynomial::SupNormConfig<double>::create(options);
	REQUIRE(config);
	auto baseline = polynomial::certify_sup_norm_on_disc(*input, *config);
	REQUIRE(baseline);
	CHECK(baseline->termination() ==
	      polynomial::SupNormTermination::CertifiedTolerance);
	CHECK_FALSE(baseline->resource_evidence());
	CHECK(baseline->work().adaptive_work_units() == 0);
	CHECK(baseline->lower_bound() == 0.5);
	CHECK(baseline->upper_bound() == 0x1.0000000001000p-1);
	CHECK(baseline->lower_bound() < admissible_upper);
	CHECK(baseline->upper_bound() > admissible_upper);
}

TEST_CASE("Admission refines a generically converged but uncovered bound",
          "[unit][qsp][pipeline][admission-threshold]") {
	// For t=2^-42, the exact maximum squared norm is
	// 1/4 + 9t/8 + 3t^2/2 + t^3/2 < (1/2 + 3t/2)^2.
	// Thus the exact stored polynomial has the requested gap despite the
	// inconclusive coefficient bound and its satisfied generic norm tolerance.
	auto const scheduled = GENERATE(false, true);
	CAPTURE(scheduled);
	qsp_pipeline_test::with_executor(
			scheduled, [&](auto executor) {
				auto options = Options{};
				options.required_contractivity_margin = required_margin;
				options.retention.norm_bound = true;
				auto target = target_polynomial();
				auto request = make_polynomial_control_request(target, options);
				REQUIRE(request);
				auto admitted = admit_qsp(executor, std::move(*request));
				INFO("admission code="
		         << (admitted ? -1 : static_cast<int>(admitted.error().code())));
				REQUIRE(admitted);
				CHECK(admitted->route() == PipelineRoute::controls);
				CHECK(admitted->polynomial().offset() == 0);
				CHECK(admitted->polynomial().coeffs_dense() == target.coeffs_dense());
				CHECK(admitted->covers_margin(required_margin));
				CHECK(admitted->gap_lower_bound() >= required_margin);
				CHECK(admitted->norm_enclosure().upper_bound() <= admissible_upper);
				CHECK(admitted->norm_enclosure().work().adaptive_work_units() > 0);
				CHECK(admitted->norm_enclosure().work().adaptive_work_units() <=
				      options.norm.max_work);
			});
}

TEST_CASE("Uncovered admission reports bounded refinement exhaustion",
          "[unit][qsp][pipeline][admission-threshold]") {
	auto const scheduled = GENERATE(false, true);
	CAPTURE(scheduled);
	qsp_pipeline_test::with_executor(scheduled, [&](auto executor) {
		auto options = Options{};
		options.required_contractivity_margin = required_margin;
		options.norm.max_work = 1;
		options.retention.norm_bound = true;
		auto target = target_polynomial();
		auto request = make_polynomial_control_request(target, options);
		REQUIRE(request);
		auto result = admit_qsp(executor, std::move(*request));
		REQUIRE_FALSE(result);
		CHECK(result.error().location().stage == PipelineStage::norm);
		REQUIRE(result.error().code() == PipelineFailureCode::resource_limit);
		CHECK(std::get<weiss::Error>(result.error().cause()) ==
		      weiss::Error::WorkLimit);
		auto const& evidence = result.error().available_evidence();
		REQUIRE(evidence);
		REQUIRE(evidence->normalized_target);
		CHECK(evidence->normalized_target->coeffs_dense() == target.coeffs_dense());
		REQUIRE(evidence->norm_bound);
		REQUIRE(evidence->norm_bound->resource_evidence());
		CHECK(evidence->norm_bound->resource_evidence()->kind() ==
		      polynomial::SupNormResourceKind::AdaptiveWork);
		CHECK(evidence->norm_bound->work().adaptive_work_units() <=
		      options.norm.max_work);
		CHECK_FALSE(evidence->admitted_gap_lower_bound);
		CHECK_FALSE(evidence->completion);
	});
}
