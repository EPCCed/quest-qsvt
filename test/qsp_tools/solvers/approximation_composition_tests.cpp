#include <qsp_approximation_synthesis.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hpx/modules/executors.hpp>

using namespace qsp_tools;
using namespace qsp_tools::solvers;

namespace {
struct MappedLinear final {
	std::size_t* evaluations{};
	template <typename Scalar>
	auto operator()(Scalar const& value) const -> Scalar {
		if (evaluations != nullptr) {
			++*evaluations;
		}
		return Scalar{(value - Scalar{4.0}) / Scalar{8.0}};
	}
};
}  // namespace

TEST_CASE(
		"Standalone approximation composition preserves ownership and evidence "
		"scope",
		"[unit][qsp_solver][approximation_composition]") {
	auto fixed = approximation::FixedDegreeRequest<double>::create(
			{.degree = 1,
			 .physical_domain = {2.0, 6.0},
			 .required_contractivity_margin = 1e-12});
	REQUIRE(fixed);
	auto executor = hpx::execution::sequenced_executor{};
	auto algorithm = approximation::CertifiedRemez<double>{};

	SECTION(
			"a polynomial request shares its immutable approximation and owns its "
			"lifetime") {
		auto request = [&] {
			auto source = approximation::approximate(executor, algorithm,
			                                         MappedLinear{}, *fixed);
			REQUIRE(source);
			auto options = PipelineOptions<double>{};
			options.retention.source = true;
			auto request = make_approximation_phase_request(*source, options);
			REQUIRE(request);
			CHECK(&request->polynomial() == &source->polynomial());
			return request;
		}();
		auto result = run_qsp(executor, std::move(*request));
		REQUIRE(result);
		REQUIRE(result->numerical);
		CHECK_FALSE(result->numerical->phases.values().empty());
		REQUIRE(result->retained);
		REQUIRE(result->retained->source);
		CHECK(std::holds_alternative<PolynomialSourceSnapshot<double>>(
				*result->retained->source));
	}

	SECTION(
			"explicit and convenience operations retain matching approximation after "
			"inverse rejection") {
		auto source =
				approximation::approximate(executor, algorithm, MappedLinear{}, *fixed);
		REQUIRE(source);
		auto options = ApproximationSynthesisOptions<double>{};
		options.pipeline.nlft.max_resident_bytes = 1;
		options.retain_approximation_on_failure = true;
		auto explicit_result = run_approximation_qsp(executor, *source, options);
		auto convenience =
				run_function_qsp(executor, algorithm, MappedLinear{}, *fixed, options);
		REQUIRE_FALSE(explicit_result.synthesis);
		REQUIRE_FALSE(convenience.synthesis);
		REQUIRE(explicit_result.approximation);
		REQUIRE(convenience.approximation);
		CHECK(&explicit_result.approximation->polynomial() ==
		      &source->polynomial());
		auto const* failure = std::get_if<PipelineFailure<double>>(
				&explicit_result.synthesis.error());
		auto const* other_failure =
				std::get_if<PipelineFailure<double>>(&convenience.synthesis.error());
		REQUIRE(failure != nullptr);
		REQUIRE(other_failure != nullptr);
		CHECK(failure->location().stage == PipelineStage::inverse_nlft);
		CHECK(failure->location() == other_failure->location());
		CHECK(failure->code() == other_failure->code());
		CHECK(convenience.approximation->domain_map().center() == 4.0);
		CHECK(convenience.approximation->domain_map().scale() == 2.0);
		CHECK(convenience.approximation->method() == "certified_remez");
		CHECK_THAT(convenience.approximation->evaluate(6.0),
		           Catch::Matchers::WithinAbs(0.25, 1e-12));
		REQUIRE(convenience.approximation->error().uniform_upper_bound);
		CHECK(convenience.approximation->coefficients().isApprox(
				source->coefficients(), 1e-12));
	}

	SECTION(
			"failure retention is opt-in and includes preparation rejection when "
			"selected") {
		auto source =
				approximation::approximate(executor, algorithm, MappedLinear{}, *fixed);
		REQUIRE(source);
		auto options = ApproximationSynthesisOptions<double>{};
		options.pipeline.preparation.max_coefficients = 1;
		auto omitted = run_approximation_qsp(executor, *source, options);
		REQUIRE_FALSE(omitted.synthesis);
		CHECK_FALSE(omitted.approximation);
		options.retain_approximation_on_failure = true;
		auto retained = run_approximation_qsp(executor, *source, options);
		REQUIRE_FALSE(retained.synthesis);
		REQUIRE(retained.approximation);
		CHECK(&retained.approximation->polynomial() == &source->polynomial());
		CHECK_THAT(retained.approximation->evaluate(6.0),
		           Catch::Matchers::WithinAbs(0.25, 1e-12));
	}

	SECTION("retention admission precedes the approximation producer") {
		auto evaluations = std::size_t{};
		auto options = ApproximationSynthesisOptions<double>{};
		options.retain_approximation_on_failure = true;
		options.max_retained_approximation_bytes = 1;
		auto result = run_function_qsp(executor, algorithm,
		                               MappedLinear{&evaluations}, *fixed, options);
		REQUIRE_FALSE(result.synthesis);
		CHECK_FALSE(result.approximation);
		auto const* failure =
				std::get_if<approximation::Failure>(&result.synthesis.error());
		REQUIRE(failure != nullptr);
		CHECK(failure->code == approximation::FailureCode::resource_limit);
		CHECK(failure->available_bytes == 1);
		CHECK(evaluations == 0);
	}

	SECTION(
			"completion stopping is independent of the required admission margin") {
		auto evaluations = std::size_t{};
		auto options = ApproximationSynthesisOptions<double>{};
		options.pipeline.completion_tolerance = 1e-14;
		options.pipeline.nlft.max_resident_bytes = 1;
		auto result = run_function_qsp(executor, algorithm,
		                               MappedLinear{&evaluations}, *fixed, options);
		REQUIRE_FALSE(result.synthesis);
		CHECK_FALSE(result.approximation);
		auto const* failure =
				std::get_if<PipelineFailure<double>>(&result.synthesis.error());
		REQUIRE(failure != nullptr);
		CHECK(failure->location().stage == PipelineStage::inverse_nlft);
		CHECK(failure->code() == PipelineFailureCode::resource_limit);
		CHECK(evaluations > 0);
	}
}
