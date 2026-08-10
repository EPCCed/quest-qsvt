#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cfenv>
#include <cmath>
#include <limits>
#include <ranges>
#include <vector>

#include "remez.hpp"

namespace {
using qsp_tools::critical_point::interval_t;
using qsp_tools::critical_point::IsolationTermination;
using qsp_tools::critical_point::RootIsolationConfig;
using namespace qsp_tools::remez;

class rounding_restore {
 public:
	explicit rounding_restore(int mode) : mode_{mode} {}
	~rounding_restore() { static_cast<void>(std::fesetround(mode_)); }
	rounding_restore(rounding_restore const&) = delete;
	auto operator=(rounding_restore const&) -> rounding_restore& = delete;

 private:
	int mode_{};
};

template <typename Function>
auto target(Function function) {
	return make_certified_target<double>(std::move(function));
}

auto config(RemezOptions<double> options = {}) -> RemezConfig<double> {
	auto result = RemezConfig<double>::create(std::move(options));
	REQUIRE(result);
	return *result;
}

auto witness(double point,
             double lower,
             double upper,
             double sample,
             bool endpoint = false) -> AlternationWitness<double> {
	auto result = AlternationWitness<double>::create(
			point, interval_t<double>{lower, upper}, sample, endpoint);
	REQUIRE(result);
	return *result;
}

auto strictly_alternates(std::vector<AlternationWitness<double>> const& points)
		-> bool {
	return std::ranges::adjacent_find(
						 points, [](auto const& lhs, auto const& rhs) {
							 return lhs.sign() == ErrorSign::Inconclusive ||
		                  rhs.sign() == ErrorSign::Inconclusive ||
		                  lhs.sign() == rhs.sign();
						 }) == points.end();
}

template <typename Scalar>
auto dependency_aware_square(Scalar const& value) -> Scalar {
	if constexpr (qsp_tools::critical_point::qi::is_interval_v<Scalar>) {
		return qsp_tools::critical_point::qi::square(value);
	} else if constexpr (qsp_tools::autodiff_expr<Scalar>) {
		auto squared = Scalar{autodiff::detail::pow(value, 2)};
		squared.val.val = qsp_tools::critical_point::qi::square(value.val.val);
		return squared;
	} else {
		return Scalar{value * value};
	}
}
}  // namespace

static_assert(
		CertifyingRemezFunction<decltype([]<typename Scalar>(Scalar x) -> Scalar {
															return Scalar{x * x};
														}),
                            double>);
static_assert(
		!CertifyingRemezFunction<decltype([](double x) { return x * x; }), double>);

TEST_CASE("Remez certifies the degree-zero minimax approximation of x squared",
          "[unit][remez][degree-zero][certification]") {
	auto const square =
			target([]<typename Scalar>(Scalar x) -> Scalar { return Scalar{x * x}; });
	auto result =
			remez_approximation(square, 0, interval_t<double>{-1.0, 1.0}, config());

	REQUIRE(result);
	auto const& report = *result;
	REQUIRE(report.termination() == RemezTermination::Certified);
	REQUIRE(report.proof_kind() == RemezProofKind::StrictAlternation);
	REQUIRE(report.rigor() == RemezRigor::Rigorous);
	REQUIRE_THAT(report.polynomial().evaluate(-0.75),
	             Catch::Matchers::WithinAbs(0.5, 1e-10));
	REQUIRE_THAT(report.polynomial().evaluate(0.0),
	             Catch::Matchers::WithinAbs(0.5, 1e-10));
	REQUIRE_THAT(report.polynomial().evaluate(0.75),
	             Catch::Matchers::WithinAbs(0.5, 1e-10));
	REQUIRE(report.lower_bound() <= 0.5);
	REQUIRE(report.upper_bound() >= 0.5);
	REQUIRE(report.gap() <=
	        report.config().absolute_tolerance() +
	            report.config().relative_tolerance() * report.upper_bound());
	REQUIRE(report.alternation().size() == 2);
	REQUIRE(strictly_alternates(report.alternation()));
	REQUIRE(report.iterations() >= 2);
	REQUIRE(report.root_isolation());
	REQUIRE(report.root_isolation()->termination() ==
	        IsolationTermination::Complete);
}

TEST_CASE("Remez uses a separate exact-zero global-bound proof",
          "[unit][remez][exact-zero][certification]") {
	SECTION("constant target") {
		auto const constant =
				target([]<typename Scalar>(Scalar const&) { return Scalar{3.0}; });
		auto result = remez_approximation(constant, 0,
		                                  interval_t<double>{-2.0, 4.0}, config());

		REQUIRE(result);
		REQUIRE(result->termination() == RemezTermination::Certified);
		REQUIRE(result->proof_kind() == RemezProofKind::ExactZeroGlobalBound);
		REQUIRE(result->lower_bound() == 0.0);
		REQUIRE(result->upper_bound() <=
		        result->config().absolute_tolerance() +
		            result->config().relative_tolerance() * result->upper_bound());
		REQUIRE(result->alternation().empty());
		REQUIRE_THAT(result->polynomial().evaluate(-2.0),
		             Catch::Matchers::WithinAbs(3.0, 1e-12));
		REQUIRE_THAT(result->polynomial().evaluate(4.0),
		             Catch::Matchers::WithinAbs(3.0, 1e-12));
	}

	SECTION("exactly representable quadratic target") {
		auto const polynomial = target([]<typename Scalar>(Scalar x) -> Scalar {
			return Scalar{x * x + Scalar{2.0} * x - Scalar{1.0}};
		});
		auto result = remez_approximation(polynomial, 2,
		                                  interval_t<double>{-1.0, 1.0}, config());

		REQUIRE(result);
		REQUIRE(result->termination() == RemezTermination::Certified);
		REQUIRE(result->proof_kind() == RemezProofKind::ExactZeroGlobalBound);
		for (double const x : {-1.0, -0.25, 0.5, 1.0}) {
			REQUIRE_THAT(result->polynomial().evaluate(x),
			             Catch::Matchers::WithinAbs(x * x + 2.0 * x - 1.0, 1e-11));
		}
	}
}

TEST_CASE("Remez retains rigorous bounds when stationary isolation is partial",
          "[unit][remez][partial][certification]") {
	auto root_config = RootIsolationConfig<double>::create({.target_width = 1e-8,
	                                                        .max_work_items = 0,
	                                                        .max_depth = 8,
	                                                        .max_iterations = 8,
	                                                        .max_queue_size = 8});
	REQUIRE(root_config);
	auto options = RemezOptions<double>{};
	options.max_iterations = 3;
	options.root_isolation = *root_config;

	auto result = remez_approximation(
			target([]<typename Scalar>(Scalar x) -> Scalar { return Scalar{x * x}; }),
			0, interval_t<double>{-1.0, 1.0}, config(options));

	REQUIRE(result);
	REQUIRE(result->termination() != RemezTermination::Certified);
	REQUIRE(result->rigor() == RemezRigor::Rigorous);
	REQUIRE(result->root_isolation());
	REQUIRE(result->root_isolation()->termination() ==
	        IsolationTermination::Partial);
	REQUIRE(std::isfinite(result->upper_bound()));
	REQUIRE(result->upper_bound() >= 0.5);
}

TEST_CASE("Remez iteration exhaustion returns evidence, never false success",
          "[unit][remez][runge][exhaustion]") {
	auto options = RemezOptions<double>{};
	options.max_iterations = 1;
	auto const runge = target([]<typename Scalar>(Scalar x) -> Scalar {
		return Scalar{Scalar{1.0} /
		              (Scalar{1.0} + Scalar{25.0} * dependency_aware_square(x))};
	});

	auto result = remez_approximation(runge, 4, interval_t<double>{-1.0, 1.0},
	                                  config(options));

	REQUIRE(result);
	REQUIRE(result->termination() == RemezTermination::IterationLimit);
	REQUIRE_FALSE(result->proof_kind().has_value());
	REQUIRE(result->iterations() == 1);
	REQUIRE(result->upper_bound() >= result->lower_bound());
}

TEST_CASE("Runge-family Remez performs multiple deterministic exchanges",
          "[unit][remez][runge][exchange]") {
	auto options = RemezOptions<double>{};
	options.max_iterations = 4;
	auto const runge = target([]<typename Scalar>(Scalar x) -> Scalar {
		return Scalar{Scalar{1.0} /
		              (Scalar{1.0} + Scalar{25.0} * dependency_aware_square(x))};
	});

	auto first = remez_approximation(runge, 4, interval_t<double>{-1.0, 1.0},
	                                 config(options));
	auto second = remez_approximation(runge, 4, interval_t<double>{-1.0, 1.0},
	                                  config(options));

	REQUIRE(first);
	REQUIRE(second);
	REQUIRE(first->iterations() > 1);
	REQUIRE(first->iterations() == second->iterations());
	REQUIRE(first->termination() == second->termination());
	REQUIRE(first->root_isolation());
	REQUIRE(second->root_isolation());
	REQUIRE(std::ranges::equal(first->alternation(), second->alternation(), {},
	                           &AlternationWitness<double>::point,
	                           &AlternationWitness<double>::point));
}

TEST_CASE("Remez rejects malformed systems and target evaluations",
          "[unit][remez][failure]") {
	SECTION("duplicate references") {
		auto const square = target(
				[]<typename Scalar>(Scalar x) -> Scalar { return Scalar{x * x}; });
		auto result = solve_alternation_system(
				square, 1, interval_t<double>{-1.0, 1.0},
				std::vector<double>{-1.0, -1.0, 1.0}, config());
		REQUIRE_FALSE(result);
		REQUIRE(result.error() == RemezFailure::InvalidReferenceSet);
	}

	SECTION("non-finite point target") {
		auto const non_finite = target([]<typename Scalar>(Scalar x) -> Scalar {
			if constexpr (std::same_as<std::remove_cvref_t<Scalar>, double>) {
				return std::numeric_limits<double>::quiet_NaN();
			} else {
				return Scalar{x * Scalar{0.0}};
			}
		});
		auto result = remez_approximation(non_finite, 1,
		                                  interval_t<double>{-1.0, 1.0}, config());
		REQUIRE_FALSE(result);
		REQUIRE(result.error() == RemezFailure::NonFiniteTargetValue);
	}

	SECTION("malformed configuration") {
		auto options = RemezOptions<double>{};
		options.absolute_tolerance = -1.0;
		auto result = RemezConfig<double>::create(options);
		REQUIRE_FALSE(result);
		REQUIRE(result.error() == RemezFailure::InvalidConfiguration);
	}
}

TEST_CASE("Remez linear solves use round-to-nearest and restore the caller",
          "[unit][remez][rounding]") {
	auto observed_mode = -1;
	auto const square =
			target([&observed_mode]<typename Scalar>(Scalar x) -> Scalar {
				if constexpr (std::same_as<Scalar, double>) {
					observed_mode = std::fegetround();
				}
				return Scalar{x * x};
			});
	auto const previous_mode = std::fegetround();
	REQUIRE(previous_mode != -1);
	auto restore = rounding_restore{previous_mode};
	REQUIRE(std::fesetround(FE_UPWARD) == 0);

	auto result =
			solve_alternation_system(square, 1, interval_t<double>{-1.0, 1.0},
	                             std::vector<double>{-1.0, 0.0, 1.0}, config());

	REQUIRE(result);
	REQUIRE(observed_mode == FE_TONEAREST);
	REQUIRE(std::fegetround() == FE_UPWARD);
}

TEST_CASE("Remez exchange is ordered, alternating, and deterministic",
          "[unit][remez][exchange]") {
	SECTION("first exchange replaces a zero-amplitude reference set") {
		auto exchanged = first_exchange(std::vector<double>{-1.0, 1.0}, 0.0, 2);

		REQUIRE(exchanged);
		REQUIRE(*exchanged == std::vector<double>{-1.0, 0.0});
	}

	SECTION("insertion, same-sign collapse, global inclusion, and endpoints") {
		auto extrema = std::vector<AlternationWitness<double>>{
				witness(-1.0, 4.0, 4.0, 4.0, true), witness(-0.75, 5.0, 5.0, 5.0),
				witness(-0.25, -6.0, -6.0, -6.0),   witness(0.25, 7.0, 7.0, 7.0),
				witness(0.75, -8.0, -8.0, -8.0),    witness(1.0, 9.0, 9.0, 9.0, true)};
		auto const global = witness(0.5, -10.0, -10.0, -10.0);

		auto exchanged = exchange_alternation(extrema, global, 4);

		REQUIRE(exchanged);
		REQUIRE(exchanged->size() == 4);
		REQUIRE(std::ranges::is_sorted(*exchanged, {},
		                               &AlternationWitness<double>::point));
		REQUIRE(strictly_alternates(*exchanged));
		REQUIRE(std::ranges::find(*exchanged, 0.5,
		                          &AlternationWitness<double>::point) !=
		        exchanged->end());
		REQUIRE(exchanged->back().endpoint());
	}

	SECTION("ties retain the inserted global extremum deterministically") {
		auto extrema = std::vector<AlternationWitness<double>>{
				witness(-1.0, 3.0, 3.0, 3.0, true), witness(0.0, -4.0, -4.0, -4.0),
				witness(0.25, 5.0, 5.0, 5.0), witness(1.0, -6.0, -6.0, -6.0, true)};
		auto const global = witness(0.5, 5.0, 5.0, 5.0);

		auto first = exchange_alternation(extrema, global, 4);
		auto second = exchange_alternation(extrema, global, 4);

		REQUIRE(first);
		REQUIRE(second);
		REQUIRE(std::ranges::equal(*first, *second, {},
		                           &AlternationWitness<double>::point,
		                           &AlternationWitness<double>::point));
		REQUIRE(
				std::ranges::find(*first, 0.5, &AlternationWitness<double>::point) !=
				first->end());
		REQUIRE(first->front().endpoint());
		REQUIRE(first->back().endpoint());
	}
}

TEST_CASE("Every certified Remez report proves its public invariant",
          "[unit][remez][property][certification]") {
	auto check_report = [](auto const& function) {
		auto result = remez_approximation(function, 2,
		                                  interval_t<double>{-1.0, 1.0}, config());
		REQUIRE(result);
		if (result->termination() != RemezTermination::Certified) {
			return;
		}

		REQUIRE(result->lower_bound() <= result->upper_bound());
		REQUIRE(result->gap() == result->upper_bound() - result->lower_bound());
		REQUIRE(result->gap() <=
		        result->config().absolute_tolerance() +
		            result->config().relative_tolerance() * result->upper_bound());
		if (result->proof_kind() == RemezProofKind::StrictAlternation) {
			REQUIRE(std::ranges::is_sorted(result->alternation(), {},
			                               &AlternationWitness<double>::point));
			REQUIRE(strictly_alternates(result->alternation()));
			REQUIRE(result->alternation().size() == 4);
		} else {
			REQUIRE(result->proof_kind() == RemezProofKind::ExactZeroGlobalBound);
			REQUIRE(result->lower_bound() == 0.0);
		}
	};

	check_report(target(
			[]<typename Scalar>(Scalar x) -> Scalar { return Scalar{x * x}; }));
	check_report(target([]<typename Scalar>(Scalar x) -> Scalar {
		return Scalar{Scalar{1.0} /
		              (Scalar{1.0} + Scalar{4.0} * dependency_aware_square(x))};
	}));
}
