#include <catch2/catch_test_macros.hpp>
#include <chebyshev.hpp>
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
	options.retention.source = true;
	options.retention.normalized_target = true;
	options.retention.norm_bound = true;
	auto phase_request = qsp_tools::solvers::make_polynomial_phase_request(
			std::move(polynomial), options);
	REQUIRE(phase_request);
	auto admitted = qsp_tools::solvers::admit_qsp(
			test::approximation_bench::Sequenced{}, std::move(*phase_request));
	if (request.normalization == 2) {
		REQUIRE_FALSE(admitted);
		CHECK(admitted.error().code() ==
		      qsp_tools::solvers::PipelineFailureCode::non_contractive_target);
		CHECK(admitted.error().location().stage ==
		      qsp_tools::solvers::PipelineStage::norm);
		auto const& evidence = admitted.error().available_evidence();
		REQUIRE(evidence);
		REQUIRE(evidence->source);
		auto const* source =
				std::get_if<qsp_tools::solvers::PolynomialSourceSnapshot<double>>(
						&*evidence->source);
		REQUIRE(source);
		REQUIRE(source->coefficients.size() ==
		        static_cast<Eigen::Index>(made.coefficients.size()));
		for (Eigen::Index j = 0; j < source->coefficients.size(); ++j)
			CHECK(source->coefficients[j] ==
			      Complex{made.coefficients[static_cast<std::size_t>(j)], 0});
		REQUIRE(evidence->norm_bound);
		CHECK_FALSE(evidence->admitted_gap_lower_bound);
		CHECK_FALSE(evidence->completion);
	} else {
		REQUIRE(admitted);
		CHECK(admitted->covers_margin(request.required_contractivity_margin));
	}
}
