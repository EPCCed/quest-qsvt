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
