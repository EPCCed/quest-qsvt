#include <catch2/catch_test_macros.hpp>

#include <expected>
#include <type_traits>

#include "critical_points/finder.hpp"

namespace {

namespace qi = quest_qsvt::intervals;
using qsp_tools::critical_point::ContractorEvaluation;
using qsp_tools::critical_point::CriticalPointError;
using qsp_tools::critical_point::CriticalPointType;
using qsp_tools::critical_point::IsolationTermination;
using qsp_tools::critical_point::RootIsolationConfig;
using qsp_tools::critical_point::RootIsolationOptions;
using interval_type = qsp_tools::critical_point::interval_t<double>;
using evaluation = ContractorEvaluation<double>;

auto make_config(RootIsolationOptions<double> options)
		-> RootIsolationConfig<double> {
	auto config = RootIsolationConfig<double>::create(options);
	REQUIRE(config);
	return *config;
}

template <typename FirstDerivative, typename SecondDerivative>
auto classify(FirstDerivative first,
              SecondDerivative second,
              RootIsolationConfig<double> const& config = {}) {
	auto finder = qsp_tools::critical_point::make_critical_point_finder<double>(
			std::move(first), std::move(second), config);
	return finder(interval_type{-1.0, 1.0});
}

}  // namespace

TEST_CASE("one-sided first-derivative evidence certifies a quadratic minimum",
          "[unit][critical_point][classification]") {
	auto report =
			classify([](interval_type const& x) { return 2.0 * x; },
	             [](interval_type const&) { return interval_type::point(2.0); });

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Complete);
	REQUIRE(report->critical_points().size() == 1);
	auto const& point = report->critical_points().front();
	REQUIRE(point.type() == CriticalPointType::LocalMinimum);
	REQUIRE(point.location().contains(0.0));
	REQUIRE(point.classification_evidence()
	            .left_first_derivative()
	            .upper_unchecked() <= 0.0);
	REQUIRE(point.classification_evidence()
	            .right_first_derivative()
	            .lower_unchecked() >= 0.0);
	REQUIRE(report->root_isolation().certified_roots().size() == 1);
}

TEST_CASE("one-sided first-derivative evidence certifies a quadratic maximum",
          "[unit][critical_point][classification]") {
	auto report =
			classify([](interval_type const& x) { return -2.0 * x; },
	             [](interval_type const&) { return interval_type::point(-2.0); });

	REQUIRE(report);
	REQUIRE(report->critical_points().size() == 1);
	REQUIRE(report->critical_points().front().type() ==
	        CriticalPointType::LocalMaximum);
}

TEST_CASE("a repeated stationary point can be a certified quartic minimum",
          "[unit][critical_point][classification][repeated]") {
	auto const config = make_config({.target_width = 1e-6,
	                                 .max_work_items = 512,
	                                 .max_depth = 64,
	                                 .max_iterations = 64,
	                                 .max_queue_size = 512});
	auto report = classify(
			[](interval_type const& x) { return 4.0 * qi::pow(x, 3); },
			[](interval_type const& x) { return 12.0 * qi::square(x); }, config);

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Partial);
	REQUIRE(report->critical_points().size() == 1);
	REQUIRE(report->critical_points().front().type() ==
	        CriticalPointType::LocalMinimum);
	REQUIRE(report->critical_points().front().location().singleton());
	auto const& evidence =
			report->critical_points().front().classification_evidence();
	REQUIRE(evidence.classification_proof_complete());
	REQUIRE(evidence.left_neighborhood().upper_unchecked() == 0.0);
	REQUIRE(evidence.right_neighborhood().lower_unchecked() == 0.0);
	REQUIRE(evidence.left_first_derivative().upper_unchecked() <= 0.0);
	REQUIRE(evidence.right_first_derivative().lower_unchecked() >= 0.0);
	REQUIRE_FALSE(report->root_isolation().unresolved_regions().empty());
	REQUIRE_FALSE(report->root_isolation()
	                  .unresolved_regions()
	                  .front()
	                  .evidence()
	                  .uniqueness());
}

TEST_CASE(
		"same-side derivative and opposite one-sided concavity certify a "
		"stationary inflection",
		"[unit][critical_point][classification][inflection]") {
	auto const config = make_config({.target_width = 1e-6,
	                                 .max_work_items = 512,
	                                 .max_depth = 64,
	                                 .max_iterations = 64,
	                                 .max_queue_size = 512});
	auto report =
			classify([](interval_type const& x) { return 3.0 * qi::square(x); },
	             [](interval_type const& x) { return 6.0 * x; }, config);

	REQUIRE(report);
	REQUIRE(report->critical_points().size() == 1);
	auto const& point = report->critical_points().front();
	REQUIRE(point.type() == CriticalPointType::StationaryInflection);
	REQUIRE(point.classification_evidence().classification_proof_complete());
	REQUIRE(point.classification_evidence().left_representative().singleton());
	REQUIRE(point.classification_evidence().right_representative().singleton());
	REQUIRE(point.classification_evidence()
	            .left_first_derivative()
	            .lower_unchecked() >= 0.0);
	REQUIRE(point.classification_evidence()
	            .right_first_derivative()
	            .lower_unchecked() >= 0.0);
	REQUIRE(point.classification_evidence()
	            .left_representative_first_derivative()
	            .lower_unchecked() > 0.0);
	REQUIRE(point.classification_evidence()
	            .right_representative_first_derivative()
	            .lower_unchecked() > 0.0);
	REQUIRE(point.classification_evidence()
	            .left_second_derivative()
	            .upper_unchecked() <= 0.0);
	REQUIRE(point.classification_evidence()
	            .right_second_derivative()
	            .lower_unchecked() >= 0.0);
	REQUIRE(point.classification_evidence()
	            .left_representative_second_derivative()
	            .upper_unchecked() < 0.0);
	REQUIRE(point.classification_evidence()
	            .right_representative_second_derivative()
	            .lower_unchecked() > 0.0);
}

TEST_CASE("loose point enclosures do not manufacture strict inflection signs",
          "[unit][critical_point][classification][inflection][loose]") {
	auto first = [](interval_type const& x) {
		if (x.singleton() && x.lower_unchecked() == 0.0) {
			return interval_type::point(0.0);
		}
		return interval_type{0.0, 1.0};
	};
	auto second = [](interval_type const& x) {
		if (x.upper_unchecked() <= 0.0) {
			return interval_type{-1.0, 0.0};
		}
		if (x.lower_unchecked() >= 0.0) {
			return interval_type{0.0, 1.0};
		}
		return interval_type{-1.0, 1.0};
	};
	auto const config = make_config({.target_width = 0.25,
	                                 .max_work_items = 64,
	                                 .max_depth = 8,
	                                 .max_iterations = 8,
	                                 .max_queue_size = 64});
	auto report = classify(first, second, config);

	REQUIRE(report);
	REQUIRE(report->critical_points().size() == 1);
	REQUIRE(report->critical_points().front().type() ==
	        CriticalPointType::Undetermined);
	REQUIRE_FALSE(report->critical_points()
	                  .front()
	                  .classification_evidence()
	                  .classification_proof_complete());
}

TEST_CASE("coarse partial stationary evidence remains undetermined",
          "[unit][critical_point][classification][partial]") {
	auto coarse_first = [](interval_type const& x) {
		if (x.singleton() && x.lower_unchecked() == 0.0) {
			return interval_type::point(0.0);
		}
		return interval_type{-1.0, 1.0};
	};
	auto coarse_second = [](interval_type const&) {
		return interval_type{-2.0, 2.0};
	};
	auto const config = make_config({.target_width = 0.25,
	                                 .max_work_items = 64,
	                                 .max_depth = 8,
	                                 .max_iterations = 8,
	                                 .max_queue_size = 64});
	auto report = classify(coarse_first, coarse_second, config);

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Partial);
	REQUIRE(report->critical_points().size() == 1);
	REQUIRE(report->critical_points().front().type() ==
	        CriticalPointType::Undetermined);
}

TEST_CASE(
		"an exact-zero derivative interval is retained without fabricated points",
		"[unit][critical_point][classification][zero_region]") {
	auto zero = [](interval_type const&) { return interval_type::point(0.0); };
	auto report = classify(zero, zero);

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Complete);
	REQUIRE(report->critical_points().empty());
	REQUIRE(report->root_isolation().zero_regions().size() == 1);
	REQUIRE(qi::same_interval(
			report->root_isolation().zero_regions().front().interval(),
			interval_type{-1.0, 1.0}));
}

TEST_CASE("a stationary-root-free derivative is a normal complete report",
          "[unit][critical_point][classification][no_roots]") {
	auto positive = [](interval_type const&) {
		return interval_type::point(1.0);
	};
	auto zero = [](interval_type const&) { return interval_type::point(0.0); };
	auto report = classify(positive, zero);

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Complete);
	REQUIRE(report->critical_points().empty());
	REQUIRE(report->root_isolation().unresolved_regions().empty());
	REQUIRE(report->root_isolation().zero_regions().empty());
}

TEST_CASE(
		"explicit and autodiff factories adapt interval callbacks to fallible "
		"evaluation",
		"[unit][critical_point][classification][factory]") {
	auto explicit_finder =
			qsp_tools::critical_point::make_critical_point_finder<double>(
					[](interval_type const& x) { return 2.0 * x; },
					[](interval_type const&) { return interval_type::point(2.0); });
	auto autodiff_finder =
			qsp_tools::critical_point::make_critical_point_finder<double>(
					[](auto const& x) {
						using scalar_type = std::remove_cvref_t<decltype(x)>;
						return scalar_type{x * x};
					});

	auto explicit_report = explicit_finder(interval_type{-1.0, 1.0});
	auto autodiff_report = autodiff_finder(interval_type{-1.0, 1.0});
	REQUIRE(explicit_report);
	REQUIRE(autodiff_report);
	REQUIRE(explicit_report->critical_points().front().type() ==
	        CriticalPointType::LocalMinimum);
	REQUIRE(autodiff_report->critical_points().front().type() ==
	        CriticalPointType::LocalMinimum);
}

TEST_CASE("fallible factory callbacks preserve arithmetic failures",
          "[unit][critical_point][classification][error]") {
	auto broken = [](interval_type const&) -> evaluation {
		return std::unexpected(CriticalPointError::DerivativeUndefined);
	};
	auto finder = qsp_tools::critical_point::make_critical_point_finder<double>(
			broken, broken);
	auto report = finder(interval_type{-1.0, 1.0});

	REQUIRE_FALSE(report);
	REQUIRE(report.error() == CriticalPointError::DerivativeUndefined);
}

TEST_CASE("autodiff factories preserve empty derivative arithmetic failures",
          "[unit][critical_point][classification][factory][error]") {
	auto broken = []<typename Scalar>(Scalar const& x) -> Scalar {
		if constexpr (qsp_tools::autodiff_expr<Scalar>) {
			return x * Scalar{interval_type::empty()};
		}
		return x * x;
	};
	auto finder =
			qsp_tools::critical_point::make_critical_point_finder<double>(broken);
	auto report = finder(interval_type{-1.0, 1.0});

	REQUIRE_FALSE(report);
	REQUIRE(report.error() == CriticalPointError::CallbackFailure);
}
