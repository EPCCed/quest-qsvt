#include <qsp_approximation_synthesis.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace app = qsp_tools::approximation;
namespace solvers = qsp_tools::solvers;

namespace {
struct QuarterLinear final {
	template <typename Scalar>
	auto operator()(Scalar const& x) const -> Scalar {
		return Scalar{x / Scalar{4}};
	}
};

// FixedDegreeConstructor promises operator(), not construct_candidate().
struct OperatorOnlyRemez final {
	static constexpr std::string_view name = "operator_only_remez";
	template <typename Executor, typename Function>
	auto operator()(Executor const& executor, Function const& function,
	                app::FixedDegreeRequest<double> const& request) const
			-> std::expected<qsp_tools::remez::RemezReport<double>, app::Failure> {
		return app::CertifiedRemez<double>{}(executor, function, request);
	}
};

struct NumericalWithCandidate final {
	static constexpr std::string_view name = "numerical_with_candidate";
	template <typename Executor, typename Function>
	auto operator()(Executor const&, Function const&,
	                app::FixedDegreeRequest<double> const&) const
			-> std::expected<app::NumericalConstruction<double>, app::Failure> {
		return app::NumericalConstruction<double>{
				.coefficients = Eigen::VectorXd::Constant(1, 0.25),
				.completion_failure = app::Failure{.code = app::FailureCode::nonconvergence}};
	}
	template <typename Executor, typename Function>
	auto construct_candidate(Executor const&, Function const&,
	                         app::FixedDegreeRequest<double> const&) const
			-> std::expected<app::NumericalConstruction<double>, app::Failure> {
		return app::NumericalConstruction<double>{.coefficients = Eigen::VectorXd::Zero(1)};
	}
};

struct RemezWithCandidate final {
	static constexpr std::string_view name = "remez_with_candidate";
	template <typename Executor, typename Function>
	auto operator()(Executor const&, Function const&,
	                app::FixedDegreeRequest<double> const&) const
			-> std::expected<qsp_tools::remez::RemezReport<double>, app::Failure> {
		return std::unexpected(app::Failure{.code = app::FailureCode::unsupported_request});
	}
	template <typename Executor, typename Function>
	auto construct_candidate(Executor const& executor, Function const& function,
	                         app::FixedDegreeRequest<double> const& request) const
			-> std::expected<qsp_tools::remez::RemezReport<double>, app::Failure> {
		return app::CertifiedRemez<double>{}(executor, function, request);
	}
};
}  // namespace

TEST_CASE("Function composition preserves operator-only constructor compatibility",
          "[unit][approximation_review][operator_only_composition]") {
	auto request = app::FixedDegreeRequest<double>::create({.degree = 1});
	REQUIRE(request);
	auto options = solvers::ApproximationSynthesisOptions<double>{};
	options.retain_approximation_on_failure = true;
	options.pipeline.nlft.max_resident_bytes = 1;
	auto result = solvers::run_function_qsp(qsp_tools::execution::SequencedExecutor{},
			OperatorOnlyRemez{}, QuarterLinear{}, *request, options);
	REQUIRE_FALSE(result.synthesis);
	REQUIRE(result.approximation);
	CHECK(result.approximation->method() == OperatorOnlyRemez::name);
	CHECK(std::abs(result.approximation->evaluate(0.5) - 0.125) < 1e-12);
	CHECK_FALSE(result.approximation->completion_failure());
	auto const* failure = std::get_if<solvers::PipelineFailure<double>>(&result.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->location().stage == solvers::PipelineStage::inverse_nlft);
}

TEST_CASE("Function composition honors the numerical constructor operator contract",
          "[unit][approximation_review][numerical_operator_contract]") {
	auto request = app::FixedDegreeRequest<double>::create({.degree = 0});
	REQUIRE(request);
	auto options = solvers::ApproximationSynthesisOptions<double>{};
	options.retain_approximation_on_failure = true;
	auto result = solvers::run_function_qsp(qsp_tools::execution::SequencedExecutor{},
			NumericalWithCandidate{}, QuarterLinear{}, *request, options);
	// An optional construct_candidate member is outside FixedDegreeConstructor's
	// numerical producer contract and cannot bypass its recorded stopping failure.
	REQUIRE_FALSE(result.synthesis);
	REQUIRE(result.approximation);
	CHECK(result.approximation->evaluate(0) == 0.25);
	REQUIRE(result.approximation->completion_failure());
	CHECK(result.approximation->completion_failure()->code == app::FailureCode::nonconvergence);
	auto const* failure = std::get_if<app::Failure>(&result.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->code == app::FailureCode::nonconvergence);
}

TEST_CASE("Function composition honors a custom Remez constructor operator rejection",
          "[unit][approximation_review][custom_remez_operator_contract]") {
	auto request = app::FixedDegreeRequest<double>::create({.degree = 1});
	REQUIRE(request);
	auto options = solvers::ApproximationSynthesisOptions<double>{};
	options.retain_approximation_on_failure = true;
	options.pipeline.nlft.max_resident_bytes = 1;
	auto result = solvers::run_function_qsp(qsp_tools::execution::SequencedExecutor{},
			RemezWithCandidate{}, QuarterLinear{}, *request, options);
	REQUIRE_FALSE(result.synthesis);
	CHECK_FALSE(result.approximation);
	auto const* failure = std::get_if<app::Failure>(&result.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->code == app::FailureCode::unsupported_request);
}
