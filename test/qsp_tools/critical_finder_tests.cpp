#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <expected>
#include <type_traits>
#include <utility>

#include "critical_points/finder.hpp"

namespace {

namespace qi = quest_qsvt::intervals;
using qsp_tools::critical_point::ClassificationProofKind;
using qsp_tools::critical_point::CriticalPointError;
using qsp_tools::critical_point::CriticalPointType;
using qsp_tools::critical_point::IntervalDerivativeError;
using qsp_tools::critical_point::IntervalDerivativeEvaluation;
using qsp_tools::critical_point::IsolationTermination;
using qsp_tools::critical_point::RootIsolationConfig;
using qsp_tools::critical_point::RootIsolationOptions;
using interval_type = qsp_tools::critical_point::interval_t<double>;

struct interval_callback {
	[[nodiscard]] auto operator()(interval_type const&) const -> interval_type {
		return interval_type::point(0.0);
	}
};

struct forged_shared_derivatives {
	using provenance_type =
			qsp_tools::critical_point::declared_shared_interval_derivative_provenance;

	template <std::size_t>
	static constexpr bool supports = true;

	template <std::size_t Order>
	[[nodiscard]] auto evaluate(interval_type const&) const
			-> IntervalDerivativeEvaluation<double> {
		return interval_type::point(static_cast<double>(Order));
	}
};

template <typename Derivatives>
concept can_make_finder = requires(Derivatives derivatives) {
	qsp_tools::critical_point::make_critical_point_finder<double>(
			std::move(derivatives));
};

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
	auto derivatives =
			qsp_tools::critical_point::make_shared_interval_derivatives<1, 2>(
					std::move(first), std::move(second));
	auto finder = qsp_tools::critical_point::make_critical_point_finder<double>(
			std::move(derivatives), config);
	return finder(interval_type{-1.0, 1.0});
}

template <typename FirstDerivative,
          typename SecondDerivative,
          typename ThirdDerivative>
auto classify_through_third(FirstDerivative first,
                            SecondDerivative second,
                            ThirdDerivative third,
                            RootIsolationConfig<double> const& config = {},
                            interval_type const& domain = interval_type{-1.0,
                                                                        1.0}) {
	auto derivatives =
			qsp_tools::critical_point::make_shared_interval_derivatives<1, 2, 3>(
					std::move(first), std::move(second), std::move(third));
	auto finder = qsp_tools::critical_point::make_critical_point_finder<double>(
			std::move(derivatives), config);
	return finder(domain);
}

}  // namespace

TEST_CASE("finder construction requires a shared first-and-second bundle",
          "[unit][critical_point][classification][factory]") {
	using first_only =
			decltype(qsp_tools::critical_point::make_shared_interval_derivatives<1>(
					interval_callback{}));
	using second_third =
			decltype(qsp_tools::critical_point::make_shared_interval_derivatives<2,
	                                                                         3>(
					interval_callback{}, interval_callback{}));
	using first_second =
			decltype(qsp_tools::critical_point::make_shared_interval_derivatives<1,
	                                                                         2>(
					interval_callback{}, interval_callback{}));

	STATIC_REQUIRE_FALSE(can_make_finder<first_only>);
	STATIC_REQUIRE_FALSE(can_make_finder<second_third>);
	STATIC_REQUIRE(can_make_finder<first_second>);
	STATIC_REQUIRE_FALSE(first_second::template supports<3>);
	STATIC_REQUIRE(qsp_tools::critical_point::interval_derivative_bundle_for<
								 forged_shared_derivatives, double, 1, 2, 3>);
	STATIC_REQUIRE_FALSE(
			qsp_tools::critical_point::shared_interval_derivative_bundle_for<
					forged_shared_derivatives, double, 1, 2, 3>);
	STATIC_REQUIRE_FALSE(can_make_finder<forged_shared_derivatives>);
}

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
	REQUIRE(evidence.proof_kind() ==
	        ClassificationProofKind::ExactStationaryMonotonicity);
	REQUIRE_FALSE(evidence.stationary_uniqueness_domain());
	REQUIRE_FALSE(evidence.left_third_derivative());
	REQUIRE_FALSE(evidence.right_third_derivative());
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
		"stationary inflection only after stationary-neighborhood completion",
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
	REQUIRE(report->termination() == IsolationTermination::Partial);
	REQUIRE(report->critical_points().size() == 1);
	auto const& point = report->critical_points().front();
	REQUIRE(point.type() == CriticalPointType::Undetermined);
	REQUIRE_FALSE(
			point.classification_evidence().classification_proof_complete());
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

TEST_CASE(
		"strict third-derivative monotonicity certifies a repeated cubic root",
		"[unit][critical_point][classification][inflection][third_derivative]") {
	auto const config = make_config({.target_width = 1e-6,
	                                 .max_work_items = 512,
	                                 .max_depth = 64,
	                                 .max_iterations = 64,
	                                 .max_queue_size = 512});
	auto report = classify_through_third(
			[](interval_type const& x) { return 3.0 * qi::square(x); },
			[](interval_type const& x) { return 6.0 * x; },
			[](interval_type const&) { return interval_type::point(6.0); }, config);

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Partial);
	REQUIRE(report->critical_points().size() == 1);
	auto const& point = report->critical_points().front();
	REQUIRE(point.type() == CriticalPointType::StationaryInflection);
	auto const& evidence = point.classification_evidence();
	REQUIRE(evidence.proof_kind() ==
	        ClassificationProofKind::StrictThirdDerivativeMonotonicity);
	REQUIRE(evidence.stationary_uniqueness_domain());
	REQUIRE(qi::same_interval(*evidence.stationary_uniqueness_domain(),
	                          interval_type{-1.0, 1.0}));
	REQUIRE(evidence.stationary_first_derivative().singleton());
	REQUIRE(evidence.stationary_first_derivative().lower_unchecked() == 0.0);
	REQUIRE(evidence.stationary_second_derivative().singleton());
	REQUIRE(evidence.stationary_second_derivative().lower_unchecked() == 0.0);
	REQUIRE(evidence.left_third_derivative());
	REQUIRE(evidence.left_third_derivative()->lower_unchecked() > 0.0);
	REQUIRE(evidence.right_third_derivative());
	REQUIRE(evidence.right_third_derivative()->lower_unchecked() > 0.0);
}

TEST_CASE(
		"negative strict third-derivative monotonicity certifies a repeated cubic "
		"root",
		"[unit][critical_point][classification][inflection][third_derivative]") {
	auto const config = make_config({.target_width = 1e-6,
	                                 .max_work_items = 512,
	                                 .max_depth = 64,
	                                 .max_iterations = 64,
	                                 .max_queue_size = 512});
	auto report = classify_through_third(
			[](interval_type const& x) { return -3.0 * qi::square(x); },
			[](interval_type const& x) { return -6.0 * x; },
			[](interval_type const&) { return interval_type::point(-6.0); }, config);

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Partial);
	REQUIRE(report->critical_points().size() == 1);
	auto const& point = report->critical_points().front();
	REQUIRE(point.type() == CriticalPointType::StationaryInflection);
	auto const& evidence = point.classification_evidence();
	REQUIRE(evidence.proof_kind() ==
	        ClassificationProofKind::StrictThirdDerivativeMonotonicity);
	REQUIRE(evidence.stationary_uniqueness_domain());
	REQUIRE(qi::same_interval(*evidence.stationary_uniqueness_domain(),
	                          interval_type{-1.0, 1.0}));
	REQUIRE(evidence.left_third_derivative());
	REQUIRE(evidence.left_third_derivative()->upper_unchecked() < 0.0);
	REQUIRE(evidence.right_third_derivative());
	REQUIRE(evidence.right_third_derivative()->upper_unchecked() < 0.0);
}

TEST_CASE(
		"nonzero stationary concavity rejects the third-derivative proof",
		"[unit][critical_point][classification][third_derivative][rejection]") {
	auto report = classify_through_third(
			[](interval_type const& x) { return 2.0 * x + 3.0 * qi::square(x); },
			[](interval_type const& x) { return 2.0 + 6.0 * x; },
			[](interval_type const&) { return interval_type::point(6.0); },
			RootIsolationConfig<double>{}, interval_type{-0.25, 0.25});

	REQUIRE(report);
	REQUIRE(report->critical_points().size() == 1);
	auto const& point = report->critical_points().front();
	REQUIRE(point.type() != CriticalPointType::StationaryInflection);
	REQUIRE(point.classification_evidence().proof_kind() !=
	        ClassificationProofKind::StrictThirdDerivativeMonotonicity);
	REQUIRE(point.classification_evidence()
	            .stationary_second_derivative()
	            .lower_unchecked() > 0.0);
}

TEST_CASE(
		"a sign-changing quartic third derivative cannot certify inflection",
		"[unit][critical_point][classification][third_derivative][rejection]") {
	auto const config = make_config({.target_width = 1e-6,
	                                 .max_work_items = 512,
	                                 .max_depth = 64,
	                                 .max_iterations = 64,
	                                 .max_queue_size = 512});
	auto report = classify_through_third(
			[](interval_type const& x) { return 4.0 * qi::pow(x, 3); },
			[](interval_type const& x) { return 12.0 * qi::square(x); },
			[](interval_type const& x) { return 24.0 * x; }, config);

	REQUIRE(report);
	REQUIRE(report->critical_points().size() == 1);
	auto const& point = report->critical_points().front();
	REQUIRE(point.type() != CriticalPointType::StationaryInflection);
	auto const& evidence = point.classification_evidence();
	REQUIRE(evidence.proof_kind() !=
	        ClassificationProofKind::StrictThirdDerivativeMonotonicity);
	REQUIRE_FALSE(evidence.stationary_uniqueness_domain());
}

TEST_CASE(
		"a classification endpoint cannot receive a strict-third proof",
		"[unit][critical_point][classification][third_derivative][rejection]") {
	auto report = classify_through_third(
			[](interval_type const& x) { return 3.0 * qi::square(x); },
			[](interval_type const& x) { return 6.0 * x; },
			[](interval_type const&) { return interval_type::point(6.0); },
			RootIsolationConfig<double>{}, interval_type{0.0, 1.0});

	REQUIRE(report);
	REQUIRE(report->critical_points().size() == 1);
	auto const& point = report->critical_points().front();
	REQUIRE(point.type() != CriticalPointType::StationaryInflection);
	REQUIRE(point.classification_evidence().proof_kind() !=
	        ClassificationProofKind::StrictThirdDerivativeMonotonicity);
	REQUIRE_FALSE(point.classification_evidence().stationary_uniqueness_domain());
}

TEST_CASE(
		"opposite strict third-derivative signs cannot certify inflection",
		"[unit][critical_point][classification][third_derivative][rejection]") {
	auto third = [](interval_type const& x) {
		if (x.upper_unchecked() <= 0.0) {
			return interval_type::point(6.0);
		}
		if (x.lower_unchecked() >= 0.0) {
			return interval_type::point(-6.0);
		}
		return interval_type{-6.0, 6.0};
	};
	auto const config = make_config({.target_width = 1e-6,
	                                 .max_work_items = 512,
	                                 .max_depth = 64,
	                                 .max_iterations = 64,
	                                 .max_queue_size = 512});
	auto report = classify_through_third(
			[](interval_type const& x) { return 3.0 * qi::square(x); },
			[](interval_type const& x) { return 6.0 * x; }, third, config);

	REQUIRE(report);
	REQUIRE(report->critical_points().size() == 1);
	auto const& point = report->critical_points().front();
	REQUIRE(point.type() == CriticalPointType::Undetermined);
	REQUIRE_FALSE(point.classification_evidence().proof_kind());
	REQUIRE_FALSE(point.classification_evidence().stationary_uniqueness_domain());
}

TEST_CASE("autodiff supplies the shared third derivative for a repeated cubic",
          "[unit][critical_point][classification][factory][third_derivative]") {
	auto const config = make_config({.target_width = 1e-6,
	                                 .max_work_items = 512,
	                                 .max_depth = 64,
	                                 .max_iterations = 64,
	                                 .max_queue_size = 512});
	auto finder = qsp_tools::critical_point::make_critical_point_finder<double>(
			[]<typename Scalar>(Scalar const& x) -> Scalar {
				return Scalar{x * x * x};
			},
			config);
	auto report = finder(interval_type{-1.0, 1.0});

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Partial);
	REQUIRE(report->critical_points().size() == 1);
	REQUIRE(report->critical_points().front().type() ==
	        CriticalPointType::StationaryInflection);
	REQUIRE(report->critical_points()
	            .front()
	            .classification_evidence()
	            .proof_kind() ==
	        ClassificationProofKind::StrictThirdDerivativeMonotonicity);
}

TEST_CASE(
		"flat-near-root callbacks are not certified by strict distant samples",
		"[unit][critical_point][classification][inflection][flat_segment]") {
	auto first = [](interval_type const& x) {
		constexpr auto flat_radius = 0.25;
		if (x.upper_unchecked() < -flat_radius) {
			return qi::square(x + flat_radius);
		}
		if (x.lower_unchecked() > flat_radius) {
			return qi::square(x - flat_radius);
		}
		if (x.singleton() && x.lower_unchecked() == 0.0) {
			return interval_type::point(0.0);
		}
		return interval_type{0.0, 1.0};
	};
	auto second = [](interval_type const& x) {
		constexpr auto flat_radius = 0.25;
		if (x.upper_unchecked() < -flat_radius) {
			return 2.0 * (x + flat_radius);
		}
		if (x.lower_unchecked() > flat_radius) {
			return 2.0 * (x - flat_radius);
		}
		if (x.upper_unchecked() <= 0.0) {
			return interval_type{-3.0, 0.0};
		}
		if (x.lower_unchecked() >= 0.0) {
			return interval_type{0.0, 3.0};
		}
		return interval_type{-3.0, 3.0};
	};
	auto const config = make_config({.target_width = 0.25,
	                                 .max_work_items = 64,
	                                 .max_depth = 8,
	                                 .max_iterations = 8,
	                                 .max_queue_size = 64});
	auto report = classify(first, second, config);

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Partial);
	REQUIRE(report->critical_points().size() == 1);
	auto const& point = report->critical_points().front();
	REQUIRE(point.classification_evidence()
	            .left_representative_first_derivative()
	            .lower_unchecked() > 0.0);
	REQUIRE(point.classification_evidence()
	            .right_representative_first_derivative()
	            .lower_unchecked() > 0.0);
	REQUIRE(point.type() == CriticalPointType::Undetermined);
	REQUIRE_FALSE(
			point.classification_evidence().classification_proof_complete());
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

TEST_CASE("classification completeness is local to each candidate domain",
          "[unit][critical_point][classification][partial][local_complete]") {
	auto const config = make_config({.target_width = 1e-6,
	                                 .max_work_items = 512,
	                                 .max_depth = 64,
	                                 .max_iterations = 64,
	                                 .max_queue_size = 512});
	auto report = classify(
			[](interval_type const& x) {
				return x * (x - 0.5) * qi::square(x - 0.75);
			},
			[](interval_type const& x) {
				return (2.0 * x - 0.5) * qi::square(x - 0.75) +
		           2.0 * (x - 0.75) * x * (x - 0.5);
			},
			config);

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Partial);
	REQUIRE_FALSE(report->root_isolation().unresolved_regions().empty());
	auto const resolved_candidate =
			std::ranges::find_if(report->critical_points(), [](auto const& point) {
				return qi::same_interval(point.location(), interval_type::point(0.0));
			});
	REQUIRE(resolved_candidate != report->critical_points().end());
	auto const& resolved_evidence = resolved_candidate->classification_evidence();
	auto const resolved_domain =
			interval_type{resolved_evidence.left_neighborhood().lower_unchecked(),
	                  resolved_evidence.right_neighborhood().upper_unchecked()};
	REQUIRE(std::ranges::none_of(report->root_isolation().unresolved_regions(),
	                             [&](auto const& unresolved) {
																 return unresolved.interval().overlaps(
																		 resolved_domain);
															 }));
	REQUIRE(resolved_candidate->type() == CriticalPointType::LocalMaximum);
	REQUIRE(resolved_evidence.proof_kind() ==
	        ClassificationProofKind::CompleteStationaryNeighborhood);
	REQUIRE(resolved_evidence.stationary_uniqueness_domain());
	REQUIRE(qi::same_interval(*resolved_evidence.stationary_uniqueness_domain(),
	                          resolved_domain));

	auto const unresolved_candidate = std::ranges::find_if(
			report->critical_points(),
			[](auto const& point) { return point.location().contains(0.75); });
	REQUIRE(unresolved_candidate != report->critical_points().end());
	auto const& unresolved_evidence =
			unresolved_candidate->classification_evidence();
	auto const unresolved_domain =
			interval_type{unresolved_evidence.left_neighborhood().lower_unchecked(),
	                  unresolved_evidence.right_neighborhood().upper_unchecked()};
	REQUIRE(std::ranges::any_of(report->root_isolation().unresolved_regions(),
	                            [&](auto const& unresolved) {
																return unresolved.interval().overlaps(
																		unresolved_domain);
															}));
	REQUIRE(unresolved_candidate->type() == CriticalPointType::Undetermined);
	REQUIRE(unresolved_evidence.proof_kind() !=
	        ClassificationProofKind::CompleteStationaryNeighborhood);
	REQUIRE_FALSE(unresolved_evidence.stationary_uniqueness_domain());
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

TEST_CASE("a disjoint zero region does not veto an exact candidate certificate",
          "[unit][critical_point][classification][zero_region]") {
	auto first = [](interval_type const& x) {
		auto image = interval_type::empty();
		auto append = [&](interval_type const& segment,
		                  auto const& evaluate_segment) {
			auto const part = qi::intersection(x, segment);
			if (!part.is_empty()) {
				image = qi::hull(image, evaluate_segment(part));
			}
		};
		append(interval_type{-1.0, 0.05},
		       [](interval_type const& part) { return -part; });
		append(interval_type{0.05, 0.2}, [](interval_type const& part) {
			return (20.0 / 3.0) * qi::square(part - 0.125) - 7.0 / 80.0;
		});
		append(interval_type{0.2, 0.5},
		       [](interval_type const& part) { return part - 0.25; });
		append(interval_type{0.5, 0.75}, [](interval_type const& part) {
			auto const parameter = 4.0 * part - 2.0;
			return 0.25 * qi::square(1.0 - parameter) * (3.0 * parameter + 1.0);
		});
		append(interval_type{0.75, 1.0},
		       [](interval_type const&) { return interval_type::point(0.0); });
		return image;
	};
	auto second = [](interval_type const& x) {
		auto image = interval_type::empty();
		auto append = [&](interval_type const& segment,
		                  auto const& evaluate_segment) {
			auto const part = qi::intersection(x, segment);
			if (!part.is_empty()) {
				image = qi::hull(image, evaluate_segment(part));
			}
		};
		append(interval_type{-1.0, 0.05},
		       [](interval_type const&) { return interval_type::point(-1.0); });
		append(interval_type{0.05, 0.2}, [](interval_type const& part) {
			return (40.0 / 3.0) * (part - 0.125);
		});
		append(interval_type{0.2, 0.5},
		       [](interval_type const&) { return interval_type::point(1.0); });
		append(interval_type{0.5, 0.75}, [](interval_type const& part) {
			auto const parameter = 4.0 * part - 2.0;
			return 9.0 * qi::square(parameter) - 10.0 * parameter + 1.0;
		});
		append(interval_type{0.75, 1.0},
		       [](interval_type const&) { return interval_type::point(0.0); });
		return image;
	};
	auto const config = make_config({.target_width = 1e-6,
	                                 .max_work_items = 512,
	                                 .max_depth = 64,
	                                 .max_iterations = 64,
	                                 .max_queue_size = 512});
	auto report = classify(first, second, config);

	REQUIRE(report);
	REQUIRE_FALSE(report->root_isolation().zero_regions().empty());
	REQUIRE(
			std::ranges::none_of(report->critical_points(), [&](auto const& point) {
				return std::ranges::any_of(
						report->root_isolation().zero_regions(),
						[&](auto const& zero_region) {
							return zero_region.interval().overlaps(point.location());
						});
			}));
	REQUIRE(report->critical_points().size() >= 2);
	auto const& candidate = report->critical_points().front();
	REQUIRE(qi::same_interval(candidate.location(), interval_type::point(0.0)));
	auto const& evidence = candidate.classification_evidence();
	auto const classification_domain =
			interval_type{evidence.left_neighborhood().lower_unchecked(),
	                  evidence.right_neighborhood().upper_unchecked()};
	REQUIRE(std::ranges::none_of(
			report->root_isolation().zero_regions(), [&](auto const& zero_region) {
				return zero_region.interval().overlaps(classification_domain);
			}));
	REQUIRE(candidate.type() == CriticalPointType::LocalMaximum);
	REQUIRE(evidence.proof_kind() ==
	        ClassificationProofKind::CompleteStationaryNeighborhood);
	REQUIRE(evidence.stationary_uniqueness_domain());
	REQUIRE(qi::same_interval(*evidence.stationary_uniqueness_domain(),
	                          classification_domain));
	auto const overlapping_candidate =
			std::ranges::find_if(report->critical_points(), [](auto const& point) {
				return qi::same_interval(point.location(), interval_type::point(0.25));
			});
	REQUIRE(overlapping_candidate != report->critical_points().end());
	auto const& overlapping_evidence =
			overlapping_candidate->classification_evidence();
	auto const overlapping_domain = interval_type{
			overlapping_evidence.left_neighborhood().lower_unchecked(),
			overlapping_evidence.right_neighborhood().upper_unchecked()};
	REQUIRE(std::ranges::any_of(
			report->root_isolation().zero_regions(), [&](auto const& zero_region) {
				return zero_region.interval().overlaps(overlapping_domain);
			}));
	REQUIRE(overlapping_candidate->type() == CriticalPointType::LocalMinimum);
	REQUIRE(overlapping_evidence.proof_kind() ==
	        ClassificationProofKind::ExactStationaryMonotonicity);
	REQUIRE_FALSE(overlapping_evidence.stationary_uniqueness_domain());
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

TEST_CASE("declared-bundle and autodiff factories provide fallible evaluation",
          "[unit][critical_point][classification][factory]") {
	auto derivatives =
			qsp_tools::critical_point::make_shared_interval_derivatives<1, 2>(
					[](interval_type const& x) { return 2.0 * x; },
					[](interval_type const&) { return interval_type::point(2.0); });
	auto declared_finder =
			qsp_tools::critical_point::make_critical_point_finder<double>(
					std::move(derivatives));
	auto autodiff_finder =
			qsp_tools::critical_point::make_critical_point_finder<double>(
					[](auto const& x) {
						using scalar_type = std::remove_cvref_t<decltype(x)>;
						return scalar_type{x * x};
					});

	auto declared_report = declared_finder(interval_type{-1.0, 1.0});
	auto autodiff_report = autodiff_finder(interval_type{-1.0, 1.0});
	REQUIRE(declared_report);
	REQUIRE(autodiff_report);
	REQUIRE(declared_report->critical_points().front().type() ==
	        CriticalPointType::LocalMinimum);
	REQUIRE(autodiff_report->critical_points().front().type() ==
	        CriticalPointType::LocalMinimum);
}

TEST_CASE("fallible factory callbacks preserve arithmetic failures",
          "[unit][critical_point][classification][error]") {
	auto broken =
			[](interval_type const&) -> IntervalDerivativeEvaluation<double> {
		return std::unexpected(IntervalDerivativeError::ArithmeticInvariantFailure);
	};
	auto derivatives =
			qsp_tools::critical_point::make_shared_interval_derivatives<1, 2>(broken,
	                                                                      broken);
	auto finder = qsp_tools::critical_point::make_critical_point_finder<double>(
			std::move(derivatives));
	auto report = finder(interval_type{-1.0, 1.0});

	REQUIRE_FALSE(report);
	REQUIRE(report.error() == CriticalPointError::ArithmeticInvariantFailure);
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
