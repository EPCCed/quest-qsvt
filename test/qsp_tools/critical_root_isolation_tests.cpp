#include <critical_points/root_isolation.hpp>

#include "critical_root_isolation_telemetry.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <expected>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace qi = quest_qsvt::intervals;
using qsp_tools::critical_point::ContractorOutcome;
using qsp_tools::critical_point::ContractorProvenance;
using qsp_tools::critical_point::CriticalPointError;
using qsp_tools::critical_point::IsolationTermination;
using qsp_tools::critical_point::RootExistenceEvidence;
using qsp_tools::critical_point::RootIsolationConfig;
using qsp_tools::critical_point::RootIsolationOptions;
using qsp_tools::critical_point::UnresolvedReason;
using qsp_tools::critical_point::test_support::contractor_outcomes;
using qsp_tools::critical_point::test_support::format_root_isolation_telemetry;
using qsp_tools::critical_point::test_support::RootIsolationTelemetry;
using qsp_tools::critical_point::test_support::scalar_contractor_provenances;

using interval_type = qi::interval<double>;
using evaluation = std::expected<interval_type, CriticalPointError>;

auto make_config(RootIsolationOptions<double> options)
		-> RootIsolationConfig<double> {
	auto config = RootIsolationConfig<double>::create(options);
	REQUIRE(config);
	return *config;
}

auto quadratic_minus_one(interval_type const& x) -> evaluation {
	return qi::square(x) - 1.0;
}

auto quadratic_derivative(interval_type const& x) -> evaluation {
	return 2.0 * x;
}

auto repeated_quadratic(interval_type const& x) -> evaluation {
	return qi::square(x);
}

auto repeated_quadratic_derivative(interval_type const& x) -> evaluation {
	return 2.0 * x;
}

auto repeated_cubic(interval_type const& x) -> evaluation {
	return qi::cube(x);
}

auto repeated_cubic_derivative(interval_type const& x) -> evaluation {
	return 3.0 * qi::square(x);
}

auto root_free(interval_type const& x) -> evaluation {
	return qi::square(x) + 1.0;
}

auto contains(interval_type const& enclosure, double value) -> bool {
	return enclosure.lower_unchecked() <= value &&
	       value <= enclosure.upper_unchecked();
}

auto ordered_signature(auto const& report) {
	auto signature = std::vector<std::pair<double, std::uint64_t>>{};
	for (auto const& root : report.certified_roots()) {
		signature.emplace_back(root.interval().lower_unchecked(), root.lineage());
	}
	for (auto const& region : report.unresolved_regions()) {
		signature.emplace_back(region.interval().lower_unchecked(),
		                       region.lineage());
	}
	return signature;
}

struct RootIsolationWorkload final {
	std::string_view name;
	interval_type domain;
	std::function<evaluation(interval_type const&)> function;
	std::function<evaluation(interval_type const&)> derivative;
	RootIsolationConfig<double> config;
};

auto root_isolation_workloads() -> std::vector<RootIsolationWorkload> {
	auto const repeated_config = make_config({.target_width = 1e-6,
	                                          .max_work_items = 128,
	                                          .max_depth = 32,
	                                          .max_iterations = 32,
	                                          .max_queue_size = 128});
	auto const close_config = make_config({.target_width = 1e-9,
	                                       .max_work_items = 512,
	                                       .max_depth = 64,
	                                       .max_iterations = 64,
	                                       .max_queue_size = 512});
	auto flat = [](interval_type const& x) -> evaluation {
		return qi::square(qi::square(x));
	};
	auto flat_derivative = [](interval_type const& x) -> evaluation {
		return 4.0 * qi::cube(x);
	};
	constexpr auto close_left = 0.125;
	constexpr auto close_right = 0.12500001;
	auto close = [=](interval_type const& x) -> evaluation {
		return (x - close_left) * (x - close_right);
	};
	auto close_derivative = [=](interval_type const& x) -> evaluation {
		return 2.0 * x - (close_left + close_right);
	};

	return {
			{"root_free", interval_type{-2.0, 2.0}, root_free, quadratic_derivative,
	     RootIsolationConfig<double>{}},
			{"split", interval_type{-2.0, 2.0}, quadratic_minus_one,
	     quadratic_derivative, RootIsolationConfig<double>{}},
			{"repeated", interval_type{-1.0, 1.0}, repeated_quadratic,
	     repeated_quadratic_derivative, repeated_config},
			{"flat", interval_type{-1.0, 1.0}, flat, flat_derivative,
	     repeated_config},
			{"close", interval_type{0.124, 0.126}, close, close_derivative,
	     close_config},
	};
}

}  // namespace

TEST_CASE("root-isolation telemetry has a stable machine-readable schema",
          "[unit][critical_point][root_isolation][telemetry]") {
	auto const telemetry =
			RootIsolationTelemetry{"split", 1, 2, 3, 4, 5, 6, 7, 8, 9};
	CHECK(format_root_isolation_telemetry(telemetry) ==
	      "QSP_ROOT_ISOLATION_V1 workload=split processed_work=1 "
	      "value_evaluations=2 derivative_evaluations=3 "
	      "contractor_invocations=4 contractions=5 splits=6 bisections=7 "
	      "maximum_queue_size=8 total_runtime_ns=9");
}

TEST_CASE("root-isolation workload counters obey conservation invariants",
          "[unit][critical_point][root_isolation][telemetry][invariant]") {
	for (auto const& workload : root_isolation_workloads()) {
		INFO("workload=" << workload.name);
		auto report = qsp_tools::critical_point::isolate_roots<double>(
				workload.domain, workload.function, workload.derivative,
				workload.config);
		auto repeated_report = qsp_tools::critical_point::isolate_roots<double>(
				workload.domain, workload.function, workload.derivative,
				workload.config);
		REQUIRE(report);
		REQUIRE(repeated_report);
		auto const& statistics = report->statistics();
		CHECK(
				qsp_tools::critical_point::test_support::make_root_isolation_telemetry(
						workload.name, *report, std::chrono::nanoseconds::zero()) ==
				qsp_tools::critical_point::test_support::make_root_isolation_telemetry(
						workload.name, *repeated_report, std::chrono::nanoseconds::zero()));

		CHECK(statistics.processed_work() == statistics.work_order().size());
		CHECK(statistics.value_evaluations() >= statistics.processed_work());
		CHECK(statistics.maximum_queue_size() >= 1);
		CHECK(statistics.maximum_queue_size() <= workload.config.max_queue_size());

		auto recorded_splits = std::size_t{};
		auto contracting_outcomes = std::size_t{};
		for (auto const provenance : scalar_contractor_provenances) {
			auto outcome_total = std::size_t{};
			for (auto const outcome : contractor_outcomes) {
				outcome_total += statistics.contractor_outcomes(provenance, outcome);
			}
			CHECK(outcome_total == statistics.contractor_invocations(provenance));
			recorded_splits +=
					statistics.contractor_outcomes(provenance, ContractorOutcome::Split);
			contracting_outcomes += statistics.contractor_outcomes(
					provenance, ContractorOutcome::Contracted);
			contracting_outcomes += statistics.contractor_outcomes(
					provenance, ContractorOutcome::CertifiedUnique);
		}
		CHECK(statistics.splits() == recorded_splits);
		CHECK(statistics.contractions() <= contracting_outcomes);
		CHECK(statistics.contractor_invocations(
							ContractorProvenance::VectorHansenSengupta) == 0);
		for (auto const outcome : contractor_outcomes) {
			CHECK(statistics.contractor_outcomes(
								ContractorProvenance::VectorHansenSengupta, outcome) == 0);
		}
	}
}

TEST_CASE(
		"root-isolation configuration rejects malformed widths but accepts zero "
		"budgets",
		"[unit][critical_point][root_isolation][configuration]") {
	for (auto const width : {0.0, -1.0, std::numeric_limits<double>::infinity(),
	                         std::numeric_limits<double>::quiet_NaN()}) {
		auto config = RootIsolationConfig<double>::create(
				RootIsolationOptions<double>{.target_width = width});
		REQUIRE_FALSE(config);
		REQUIRE(config.error() == CriticalPointError::InvalidConfiguration);
	}

	for (auto const options :
	     {RootIsolationOptions<double>{.max_work_items = 0},
	      RootIsolationOptions<double>{.max_depth = 0},
	      RootIsolationOptions<double>{.max_iterations = 0},
	      RootIsolationOptions<double>{.max_queue_size = 0}}) {
		REQUIRE(RootIsolationConfig<double>::create(options));
	}
}

TEST_CASE(
		"exact duplicate normalization coalesces public closed-branch witnesses",
		"[unit][critical_point][root_isolation][report][evidence]") {
	auto const exact_root = interval_type::point(0.0);
	auto const identity = [](interval_type const& value) -> evaluation {
		return value;
	};
	auto const coarse_derivative = [](interval_type const& value) -> evaluation {
		return qi::width(value) > 1.0 ? interval_type{-1.0, 1.0}
		                              : interval_type::point(1.0);
	};
	auto report = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{-1.0, 1.0}, identity, coarse_derivative);

	REQUIRE(report);
	REQUIRE(report->certified_roots().size() == 1);
	REQUIRE(qi::same_interval(report->certified_roots().front().interval(),
	                          exact_root));
	REQUIRE(report->certified_roots().front().target_width_reached());
}

TEST_CASE(
		"zero resource budgets retain the full initial domain without callbacks",
		"[unit][critical_point][root_isolation][budget][no_loss]") {
	struct Case {
		RootIsolationOptions<double> options;
		UnresolvedReason reason;
	};
	auto const cases = std::vector<Case>{
			{{.max_work_items = 0}, UnresolvedReason::WorkBudget},
			{{.max_depth = 0}, UnresolvedReason::DepthBudget},
			{{.max_iterations = 0}, UnresolvedReason::IterationBudget},
			{{.max_queue_size = 0}, UnresolvedReason::QueueBudget}};

	for (auto const& test_case : cases) {
		auto evaluations = std::size_t{};
		auto callback = [&evaluations](interval_type const&) -> evaluation {
			++evaluations;
			return interval_type{-1.0, 1.0};
		};
		auto const domain = interval_type{-2.0, 3.0};
		auto report = qsp_tools::critical_point::isolate_roots<double>(
				domain, callback, callback, make_config(test_case.options));

		REQUIRE(report);
		REQUIRE(report->termination() == IsolationTermination::Partial);
		REQUIRE(report->certified_roots().empty());
		REQUIRE(report->zero_regions().empty());
		REQUIRE(report->unresolved_regions().size() == 1);
		REQUIRE(qi::same_interval(report->unresolved_regions().front().interval(),
		                          domain));
		REQUIRE(report->unresolved_regions().front().reason() == test_case.reason);
		REQUIRE(report->statistics().processed_work() == 0);
		REQUIRE(evaluations == 0);
	}
}

TEST_CASE("root-free ranges complete normally with range-rejection evidence",
          "[unit][critical_point][root_isolation][range_rejection]") {
	auto report = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{-2.0, 2.0}, root_free, quadratic_derivative,
			RootIsolationConfig<double>{});

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Complete);
	REQUIRE(report->certified_roots().empty());
	REQUIRE(report->zero_regions().empty());
	REQUIRE(report->unresolved_regions().empty());
	REQUIRE(report->statistics().range_rejections() == 1);
	REQUIRE(report->statistics().processed_work() == 1);
}

TEST_CASE("extended Newton split preserves and separately certifies both roots",
          "[unit][critical_point][root_isolation][extended_split]") {
	auto report = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{-2.0, 2.0}, quadratic_minus_one, quadratic_derivative,
			RootIsolationConfig<double>{});

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Complete);
	REQUIRE(report->unresolved_regions().empty());
	REQUIRE(report->certified_roots().size() == 2);
	REQUIRE(contains(report->certified_roots()[0].interval(), -1.0));
	REQUIRE(contains(report->certified_roots()[1].interval(), 1.0));
	REQUIRE(report->certified_roots()[0].lineage() !=
	        report->certified_roots()[1].lineage());
	for (auto const& root : report->certified_roots()) {
		REQUIRE(root.evidence().existence());
		REQUIRE(root.evidence().uniqueness());
	}
	REQUIRE(report->statistics().contractor_outcomes(
							ContractorProvenance::ExtendedNewton, ContractorOutcome::Split) >=
	        1);
}

TEST_CASE("work exhaustion after an extended split drains every live branch",
          "[unit][critical_point][root_isolation][budget][drain]") {
	auto config = make_config({.target_width = 1e-12,
	                           .max_work_items = 1,
	                           .max_depth = 32,
	                           .max_iterations = 32,
	                           .max_queue_size = 8});
	auto report = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{-2.0, 2.0}, quadratic_minus_one, quadratic_derivative,
			config);

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Partial);
	REQUIRE(report->certified_roots().empty());
	REQUIRE(report->unresolved_regions().size() == 2);
	REQUIRE(contains(report->unresolved_regions()[0].interval(), -1.0));
	REQUIRE(contains(report->unresolved_regions()[1].interval(), 1.0));
	for (auto const& region : report->unresolved_regions()) {
		REQUIRE(region.reason() == UnresolvedReason::WorkBudget);
	}
	REQUIRE(report->statistics().processed_work() == 1);
}

TEST_CASE("queue exhaustion retains every newly separated component",
          "[unit][critical_point][root_isolation][budget][queue]") {
	auto config = make_config({.target_width = 1e-12,
	                           .max_work_items = 32,
	                           .max_depth = 32,
	                           .max_iterations = 32,
	                           .max_queue_size = 1});
	auto report = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{-2.0, 2.0}, quadratic_minus_one, quadratic_derivative,
			config);

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Partial);
	REQUIRE(report->unresolved_regions().size() == 2);
	REQUIRE(contains(report->unresolved_regions()[0].interval(), -1.0));
	REQUIRE(contains(report->unresolved_regions()[1].interval(), 1.0));
	for (auto const& region : report->unresolved_regions()) {
		REQUIRE(region.reason() == UnresolvedReason::QueueBudget);
	}
	REQUIRE(report->statistics().queue_budget_exhaustions() == 1);
	REQUIRE(report->statistics().maximum_queue_size() <= config.max_queue_size());
}

TEST_CASE("later exact-endpoint evidence replaces a coarser existence witness",
          "[unit][critical_point][root_isolation][evidence][locality]") {
	auto identity = [](interval_type const& x) -> evaluation { return x; };
	auto derivative = [](interval_type const&) -> evaluation {
		return interval_type::point(1.0);
	};
	auto report = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{-2.0, 1.0}, identity, derivative,
			RootIsolationConfig<double>{});

	REQUIRE(report);
	REQUIRE(report->certified_roots().size() == 1);
	auto const& root = report->certified_roots().front();
	REQUIRE(root.evidence().existence() ==
	        RootExistenceEvidence::ExactEndpointRoot);
	REQUIRE(root.evidence_domains().existence());
	REQUIRE(qi::same_interval(*root.evidence_domains().existence(),
	                          interval_type::point(0.0)));
}

TEST_CASE("repeated roots retain exact existence without fabricated simplicity",
          "[unit][critical_point][root_isolation][repeated_root]") {
	auto const config = make_config({.target_width = 1e-6,
	                                 .max_work_items = 128,
	                                 .max_depth = 24,
	                                 .max_iterations = 24,
	                                 .max_queue_size = 128});
	for (auto const& callbacks :
	     {std::pair{repeated_quadratic, repeated_quadratic_derivative},
	      std::pair{repeated_cubic, repeated_cubic_derivative}}) {
		auto report = qsp_tools::critical_point::isolate_roots<double>(
				interval_type{-1.0, 1.0}, callbacks.first, callbacks.second, config);
		REQUIRE(report);
		REQUIRE(report->termination() == IsolationTermination::Partial);
		REQUIRE(report->certified_roots().empty());
		REQUIRE_FALSE(report->unresolved_regions().empty());
		REQUIRE(
				std::ranges::any_of(report->unresolved_regions(), [](auto const& r) {
					return contains(r.interval(), 0.0) &&
			           r.evidence().existence() ==
			               RootExistenceEvidence::ExactPointRoot &&
			           !r.evidence().uniqueness();
				}));
	}
}

TEST_CASE("an identically zero callback returns one non-isolated zero region",
          "[unit][critical_point][root_isolation][zero_region]") {
	auto zero = [](interval_type const&) -> evaluation {
		return interval_type::point(0.0);
	};
	auto report = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{-3.0, 4.0}, zero, zero, RootIsolationConfig<double>{});

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Complete);
	REQUIRE(report->certified_roots().empty());
	REQUIRE(report->unresolved_regions().empty());
	REQUIRE(report->zero_regions().size() == 1);
	REQUIRE(qi::same_interval(report->zero_regions().front().interval(),
	                          interval_type{-3.0, 4.0}));
}

TEST_CASE("representably close asymmetric roots are not tolerance-merged",
          "[unit][critical_point][root_isolation][close_roots]") {
	constexpr auto left_root = 0.125;
	constexpr auto right_root = 0.12500001;
	auto polynomial = [=](interval_type const& x) -> evaluation {
		return (x - left_root) * (x - right_root);
	};
	auto derivative = [=](interval_type const& x) -> evaluation {
		return 2.0 * x - (left_root + right_root);
	};
	auto const config = make_config({.target_width = 1e-9,
	                                 .max_work_items = 512,
	                                 .max_depth = 64,
	                                 .max_iterations = 64,
	                                 .max_queue_size = 512});
	auto report = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{0.124, 0.126}, polynomial, derivative, config);

	REQUIRE(report);
	REQUIRE(report->certified_roots().size() == 2);
	REQUIRE(contains(report->certified_roots()[0].interval(), left_root));
	REQUIRE(contains(report->certified_roots()[1].interval(), right_root));
	REQUIRE(report->certified_roots()[0].lineage() !=
	        report->certified_roots()[1].lineage());
}

TEST_CASE("malformed domains and broken callbacks are typed failures",
          "[unit][critical_point][root_isolation][error]") {
	auto const config = RootIsolationConfig<double>{};
	auto valid = [](interval_type const& x) -> evaluation { return x; };

	for (auto const& domain :
	     {interval_type::empty(),
	      interval_type{-std::numeric_limits<double>::infinity(), 1.0},
	      interval_type{0.0, std::numeric_limits<double>::infinity()}}) {
		auto report = qsp_tools::critical_point::isolate_roots<double>(
				domain, valid, valid, config);
		REQUIRE_FALSE(report);
		REQUIRE(report.error() == CriticalPointError::InvalidDomain);
	}

	auto failure = [](interval_type const&) -> evaluation {
		return std::unexpected(CriticalPointError::NumericalInstability);
	};
	auto failed = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{-1.0, 1.0}, failure, valid, config);
	REQUIRE_FALSE(failed);
	REQUIRE(failed.error() == CriticalPointError::NumericalInstability);

	auto empty = [](interval_type const&) -> evaluation {
		return interval_type::empty();
	};
	auto broken = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{-1.0, 1.0}, empty, valid, config);
	REQUIRE_FALSE(broken);
	REQUIRE(broken.error() == CriticalPointError::CallbackFailure);

	auto nonfinite = [](interval_type const&) -> evaluation {
		return interval_type{-std::numeric_limits<double>::infinity(),
		                     std::numeric_limits<double>::infinity()};
	};
	auto unbounded = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{-1.0, 1.0}, nonfinite, valid, config);
	REQUIRE_FALSE(unbounded);
	REQUIRE(unbounded.error() == CriticalPointError::CallbackFailure);
	REQUIRE(CriticalPointError::DirectedRoundingFailure !=
	        CriticalPointError::CallbackFailure);
}

TEST_CASE("non-shrinking singleton arithmetic becomes a precision stall",
          "[unit][critical_point][root_isolation][precision_stall]") {
	auto uncertain = [](interval_type const&) -> evaluation {
		return interval_type{-1.0, 1.0};
	};
	auto singular = [](interval_type const&) -> evaluation {
		return interval_type{-1.0, 1.0};
	};
	auto report = qsp_tools::critical_point::isolate_roots<double>(
			interval_type::point(1.0), uncertain, singular,
			RootIsolationConfig<double>{});

	REQUIRE(report);
	REQUIRE(report->termination() == IsolationTermination::Partial);
	REQUIRE(report->unresolved_regions().size() == 1);
	REQUIRE(report->unresolved_regions().front().reason() ==
	        UnresolvedReason::PrecisionStall);
}

TEST_CASE("serial root-isolation work and output order is deterministic",
          "[unit][critical_point][root_isolation][determinism]") {
	auto first = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{-2.0, 2.0}, quadratic_minus_one, quadratic_derivative,
			RootIsolationConfig<double>{});
	auto second = qsp_tools::critical_point::isolate_roots<double>(
			interval_type{-2.0, 2.0}, quadratic_minus_one, quadratic_derivative,
			RootIsolationConfig<double>{});

	REQUIRE(first);
	REQUIRE(second);
	REQUIRE(ordered_signature(*first) == ordered_signature(*second));
	REQUIRE(first->statistics().work_order() ==
	        second->statistics().work_order());
}

TEST_CASE(
		"depth budgets beyond thirty-one subdivisions remain ordinary partial "
		"reports",
		"[unit][critical_point][root_isolation][lineage][deep]") {
	auto coarse_repeated_quadratic = [](interval_type const& x) -> evaluation {
		if (x.singleton()) {
			return interval_type{-1.0, 1.0};
		}
		if (x.lower_unchecked() > 0.0) {
			return qi::square(x);
		}
		return interval_type{0.0, 1.0};
	};
	auto coarse_repeated_quadratic_derivative =
			[](interval_type const&) -> evaluation {
		return interval_type{0.0, 2.0};
	};
	auto const config = make_config({.target_width = 1e-30,
	                                 .max_work_items = 64,
	                                 .max_depth = 40,
	                                 .max_iterations = 64,
	                                 .max_queue_size = 64});
	auto run = [&] {
		return qsp_tools::critical_point::isolate_roots<double>(
				interval_type{0.0, 1.0}, coarse_repeated_quadratic,
				coarse_repeated_quadratic_derivative, config);
	};

	auto first = run();
	auto second = run();

	INFO("first_error=" << (first ? -1 : static_cast<int>(first.error())));
	REQUIRE(first);
	REQUIRE(second);
	REQUIRE(first->termination() == IsolationTermination::Partial);
	REQUIRE(first->statistics().work_order().size() > 31);
	REQUIRE(first->statistics().work_order() ==
	        second->statistics().work_order());
	REQUIRE(ordered_signature(*first) == ordered_signature(*second));

	auto work_order = first->statistics().work_order();
	std::ranges::sort(work_order);
	REQUIRE(std::ranges::adjacent_find(work_order) == work_order.end());

	auto const deep_branch =
			std::ranges::find_if(first->unresolved_regions(), [](auto const& region) {
				return region.depth() == 40 && contains(region.interval(), 0.0);
			});
	REQUIRE(deep_branch != first->unresolved_regions().end());
	REQUIRE(deep_branch->reason() == UnresolvedReason::DepthBudget);
	REQUIRE_FALSE(deep_branch->provenance().empty());
}
