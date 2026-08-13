#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cfenv>
#include <cmath>
#include <limits>
#include <new>
#include <numeric>
#include <ranges>
#include <stdexcept>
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

auto simulated_get_round() -> int {
	return FE_UPWARD;
}
auto simulated_restore_failure(int mode) -> int {
	return mode == FE_TONEAREST ? 0 : 1;
}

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

template <typename Report>
concept PublicCreateAvailable =
		requires(RemezPolynomial<double> polynomial,
             std::vector<AlternationWitness<double>> alternation,
             RemezConfig<double> configured) {
			Report::create(std::move(polynomial), std::move(alternation), 0.0, 0.0,
	                   RemezTermination::Certified,
	                   RemezProofKind::ExactZeroGlobalBound, 1,
	                   RemezWork{1, 1, 1}, std::nullopt, std::move(configured));
		};

template <typename Report>
concept PublicCheckedBuilderAvailable =
		requires(RemezPolynomial<double> polynomial,
             std::vector<AlternationWitness<double>> alternation,
             RemezConfig<double> configured) {
			Report::create_checked(
					std::move(polynomial), std::move(alternation), 0.0, 0.0,
					RemezTermination::Certified, RemezProofKind::ExactZeroGlobalBound, 1,
					RemezWork{1, 1, 1}, std::nullopt, std::move(configured));
		};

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
using CertifiedSquare =
		decltype([]<typename Scalar>(Scalar x) -> Scalar { return Scalar{x * x}; });
static_assert(std::same_as<decltype(make_certified_target<double>(
															 std::declval<CertifiedSquare>())),
                           CertifiedRemezTarget<double>>);
template <typename Real>
using RemezApproximationOverload =
		std::expected<RemezReport<Real>, RemezFailure> (*)(
				CertifiedRemezTarget<Real> const&,
				int,
				interval_t<Real> const&,
				RemezConfig<Real> const&);
static_assert(
		std::same_as<decltype(static_cast<RemezApproximationOverload<float>>(
										 &remez_approximation)),
                 RemezApproximationOverload<float>>);
static_assert(
		std::same_as<decltype(static_cast<RemezApproximationOverload<double>>(
										 &remez_approximation)),
                 RemezApproximationOverload<double>>);
static_assert(
		std::same_as<decltype(static_cast<RemezApproximationOverload<long double>>(
										 &remez_approximation)),
                 RemezApproximationOverload<long double>>);
static_assert(!std::constructible_from<RemezPolynomial<double>,
                                       Eigen::VectorXd,
                                       detail::RemezDomainMap<double>>);
static_assert(
		!std::constructible_from<
				RemezReport<double>,
				RemezPolynomial<double>,
				std::vector<AlternationWitness<double>>,
				double,
				double,
				RemezGapCertificate<double>,
				RemezTermination,
				std::optional<RemezProofKind>,
				std::size_t,
				RemezWork,
				std::optional<qsp_tools::critical_point::RootIsolationReport<double>>,
				RemezConfig<double>>);
static_assert(!PublicCreateAvailable<RemezReport<double>>);
static_assert(!PublicCheckedBuilderAvailable<RemezReport<double>>);

TEST_CASE("Remez exposes fixed production endpoint overloads",
          "[unit][remez][fixed-overloads]") {
	auto check_constant = []<typename Real>() {
		auto configured = RemezConfig<Real>::create({});
		REQUIRE(configured);
		auto constant = make_certified_target<Real>(
				[]<typename Scalar>(Scalar const&) -> Scalar {
					return Scalar{Real{}};
				});

		auto result = remez_approximation(
				constant, 0, interval_t<Real>{Real{-1}, Real{1}}, *configured);

		auto const failure = result ? -1 : static_cast<int>(result.error());
		CAPTURE(sizeof(Real), failure);
		REQUIRE(result);
		REQUIRE(result->termination() == RemezTermination::Certified);
		REQUIRE(result->proof_kind() == RemezProofKind::ExactZeroGlobalBound);
		REQUIRE(result->polynomial().evaluate(Real{}) == Real{});
	};

	check_constant.template operator()<float>();
	check_constant.template operator()<double>();
	check_constant.template operator()<long double>();
}

TEST_CASE("Certified Remez targets preserve their capability across moves",
          "[unit][remez][target-move]") {
	auto quarter = make_certified_target<double>(
			[]<typename Scalar>(Scalar const&) -> Scalar { return Scalar{0.25}; });
	auto moved = std::move(quarter);
	auto assigned = make_certified_target<double>(
			[]<typename Scalar>(Scalar const&) -> Scalar { return Scalar{0.75}; });
	assigned = std::move(moved);
	auto move_assign = [](auto& destination, auto& source) {
		destination = std::move(source);
	};
	move_assign(assigned, assigned);

	auto require_certifying_capability = [](auto const& candidate) {
		auto const point_image = candidate.evaluate_unchecked(0.5);
		auto const interval_image =
				candidate.evaluate_unchecked(interval_t<double>::point(0.5));
		typename std::remove_cvref_t<decltype(candidate)>::maximum_dual_type dual{
				interval_t<double>::point(0.5)};
		auto const dual_image = candidate.evaluate_unchecked(dual);
		auto const dual_value = autodiff::derivative<0>(dual_image);
		auto const dual_first = autodiff::derivative<1>(dual_image);
		auto const dual_second = autodiff::derivative<2>(dual_image);

		REQUIRE(point_image == 0.25);
		REQUIRE(interval_image.contains(point_image));
		REQUIRE(dual_value.contains(point_image));
		REQUIRE(dual_first.contains(0.0));
		REQUIRE(dual_second.contains(0.0));

		auto result = remez_approximation(candidate, 0,
		                                  interval_t<double>{-1.0, 1.0}, config());
		REQUIRE(result);
		REQUIRE(result->termination() == RemezTermination::Certified);
		REQUIRE(result->proof_kind() == RemezProofKind::ExactZeroGlobalBound);
		REQUIRE_THAT(result->polynomial().evaluate(0.0),
		             Catch::Matchers::WithinAbs(
										 0.25, std::numeric_limits<double>::epsilon()));
	};

	require_certifying_capability(quarter);
	require_certifying_capability(moved);
	require_certifying_capability(assigned);
}

TEST_CASE("Remez uses one coherent overflow-safe domain map",
          "[unit][remez][domain-map]") {
	auto linear_polynomial = [](interval_t<double> const& domain) {
		auto coefficients = Eigen::VectorXd{2};
		coefficients << 0.0, 1.0;
		auto polynomial =
				RemezPolynomial<double>::create(std::move(coefficients), domain);
		REQUIRE(polynomial);
		return *polynomial;
	};

	SECTION("singleton interval and scalar evaluation use identical constants") {
		auto const domain = interval_t<double>{std::ldexp(1.0, -53), 1.0};
		auto const polynomial = linear_polynomial(domain);
		auto const scalar = polynomial.evaluate(0.5);
		auto enclosure = interval_t<double>::empty();
		{
			auto rounding = qsp_tools::critical_point::qi::scoped_rounding::create();
			REQUIRE(rounding);
			enclosure = polynomial.evaluate(interval_t<double>::point(0.5));
		}

		REQUIRE(enclosure.contains(scalar));
	}

	SECTION("symmetric maximum domain retains both exact endpoint images") {
		auto const maximum = std::numeric_limits<double>::max();
		auto const polynomial =
				linear_polynomial(interval_t<double>{-maximum, maximum});

		REQUIRE(polynomial.evaluate(-maximum) == -1.0);
		REQUIRE(polynomial.evaluate(maximum) == 1.0);
	}

	SECTION("near-one-sided maximum domain is finite and coherent through QR") {
		auto const maximum = std::numeric_limits<double>::max();
		auto const domain = interval_t<double>{maximum / 2.0, maximum};
		auto const center =
				std::midpoint(domain.lower_unchecked(), domain.upper_unchecked());
		auto const scale = std::max(center - domain.lower_unchecked(),
		                            domain.upper_unchecked() - center);
		auto const mapped =
				target([center, scale]<typename Scalar>(Scalar x) -> Scalar {
					return Scalar{(x - Scalar{center}) / Scalar{scale}};
				});

		auto result = remez_approximation(mapped, 1, domain, config());

		REQUIRE(result);
		REQUIRE(result->termination() == RemezTermination::Certified);
		REQUIRE_THAT(
				result->polynomial().evaluate(domain.lower_unchecked()),
				Catch::Matchers::WithinAbs(
						mapped.evaluate_unchecked(domain.lower_unchecked()), 1e-14));
		REQUIRE_THAT(
				result->polynomial().evaluate(domain.upper_unchecked()),
				Catch::Matchers::WithinAbs(
						mapped.evaluate_unchecked(domain.upper_unchecked()), 1e-14));
	}

	SECTION("unresolvable reference geometry fails before QR") {
		auto const lower = 1.0;
		auto const upper = std::nextafter(lower, 2.0);
		auto result = remez_approximation(
				target([]<typename Scalar>(Scalar) -> Scalar { return Scalar{1.0}; }),
				1, interval_t<double>{lower, upper}, config());

		REQUIRE_FALSE(result);
		REQUIRE(result.error() == RemezFailure::InvalidReferenceSet);
	}
}

TEST_CASE("Remez gap certification uses outward interval evidence",
          "[unit][remez][gap]") {
	auto options = RemezOptions<double>{};
	options.absolute_tolerance = std::nextafter(1.0, 0.0);
	options.relative_tolerance = 0.0;
	auto configured = RemezConfig<double>::create(options);
	REQUIRE(configured);

	auto const upper = 1.0;
	auto const lower = std::ldexp(3.0, -55);
	REQUIRE(upper - lower <= options.absolute_tolerance);

	auto certificate =
			RemezGapCertificate<double>::create(lower, upper, *configured);
	REQUIRE(certificate);
	REQUIRE(certificate->gap_upper_bound() == 1.0);
	REQUIRE(certificate->tolerance_lower_bound() == options.absolute_tolerance);
	REQUIRE_FALSE(certificate->certified());
}

TEST_CASE("Remez evidence is constructed only by checked factories",
          "[unit][remez][report-invariants]") {
	SECTION("polynomial and witness values are validated") {
		auto empty = RemezPolynomial<double>::create(Eigen::VectorXd{},
		                                             interval_t<double>{-1.0, 1.0});
		REQUIRE_FALSE(empty);

		auto coefficients = Eigen::VectorXd{1};
		coefficients << std::numeric_limits<double>::infinity();
		auto non_finite = RemezPolynomial<double>::create(
				std::move(coefficients), interval_t<double>{-1.0, 1.0});
		REQUIRE_FALSE(non_finite);

		auto invalid_witness = AlternationWitness<double>::create(
				0.0, interval_t<double>{1.0, 2.0}, 0.5);
		REQUIRE_FALSE(invalid_witness);
		REQUIRE(invalid_witness.error() == RemezFailure::InvalidIntervalEnclosure);
	}

	SECTION(
			"inconsistent certified evidence is rejected without constructing a "
			"report") {
		auto coefficients = Eigen::VectorXd{1};
		coefficients << 0.0;
		auto polynomial = RemezPolynomial<double>::create(
				std::move(coefficients), interval_t<double>{-1.0, 1.0});
		REQUIRE(polynomial);
		auto const configured = config();
		auto const constant_one = [](interval_t<double> const&)
				-> qsp_tools::critical_point::ContractorEvaluation<double> {
			return interval_t<double>::point(1.0);
		};
		auto const zero_derivative = [](interval_t<double> const&)
				-> qsp_tools::critical_point::ContractorEvaluation<double> {
			return interval_t<double>::point(0.0);
		};
		auto complete_roots_result =
				qsp_tools::critical_point::isolate_roots<double>(
						interval_t<double>{-1.0, 1.0}, constant_one, zero_derivative);
		REQUIRE(complete_roots_result);
		auto const& complete_roots = *complete_roots_result;
		REQUIRE(complete_roots.termination() == IsolationTermination::Complete);

		auto fabricated_witnesses = std::vector{witness(0.0, 0.5, 0.5, 0.5)};
		auto fabricated_exact = detail::validate_report_evidence(
				*polynomial, fabricated_witnesses, 0.0, 0.0,
				RemezTermination::Certified, RemezProofKind::ExactZeroGlobalBound, 1,
				nullptr, configured);
		REQUIRE_FALSE(fabricated_exact);

		auto valid_witnesses = std::vector{witness(-1.0, -1.0, -1.0, -1.0),
		                                   witness(1.0, 1.0, 1.0, 1.0)};
		auto missing_roots = detail::validate_report_evidence(
				*polynomial, valid_witnesses, 1.0, 1.0, RemezTermination::Certified,
				RemezProofKind::StrictAlternation, 1, nullptr, configured);
		REQUIRE_FALSE(missing_roots);

		auto proof_without_certification = detail::validate_report_evidence(
				*polynomial, {}, 0.0, 0.0, RemezTermination::IterationLimit,
				RemezProofKind::ExactZeroGlobalBound, 1, nullptr, configured);
		REQUIRE_FALSE(proof_without_certification);

		auto unknown_proof = detail::validate_report_evidence(
				*polynomial, {}, 0.0, 0.0, RemezTermination::Certified,
				static_cast<RemezProofKind>(255), 1, nullptr, configured);
		REQUIRE_FALSE(unknown_proof);

		auto unknown_termination = detail::validate_report_evidence(
				*polynomial, {}, 0.0, 0.0, static_cast<RemezTermination>(255),
				std::nullopt, 1, nullptr, configured);
		REQUIRE_FALSE(unknown_termination);

		auto out_of_domain_witnesses = std::vector{witness(-2.0, -1.0, -1.0, -1.0),
		                                           witness(1.0, 1.0, 1.0, 1.0)};
		auto out_of_domain = detail::validate_report_evidence(
				*polynomial, out_of_domain_witnesses, 1.0, 1.0,
				RemezTermination::Certified, RemezProofKind::StrictAlternation, 1,
				&complete_roots, configured);
		REQUIRE_FALSE(out_of_domain);

		auto excessive_witnesses = std::vector{witness(-1.0, -2.0, -2.0, -2.0),
		                                       witness(1.0, 1.0, 1.0, 1.0)};
		auto excessive_magnitude = detail::validate_report_evidence(
				*polynomial, excessive_witnesses, 1.0, 1.0, RemezTermination::Certified,
				RemezProofKind::StrictAlternation, 1, &complete_roots, configured);
		REQUIRE_FALSE(excessive_magnitude);
	}
}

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
	REQUIRE(report.gap_certificate().certified());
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

TEST_CASE("Partial stationary isolation cannot certify a tight value image",
          "[unit][remez][partial-exact-zero][certification]") {
	auto root_config = RootIsolationConfig<double>::create({.target_width = 1e-8,
	                                                        .max_work_items = 0,
	                                                        .max_depth = 8,
	                                                        .max_iterations = 8,
	                                                        .max_queue_size = 8});
	REQUIRE(root_config);
	auto options = RemezOptions<double>{};
	options.max_iterations = 1;
	options.root_isolation = *root_config;
	auto const tight_value_loose_derivative =
			target([]<typename Scalar>(Scalar x) -> Scalar {
				if constexpr (qsp_tools::autodiff_expr<Scalar>) {
					auto image = Scalar{x * x};
					image.val.val = interval_t<double>::point(0.0);
					return image;
				}
				return Scalar{0.0};
			});

	auto result =
			remez_approximation(tight_value_loose_derivative, 0,
	                        interval_t<double>{-1.0, 1.0}, config(options));

	REQUIRE(result);
	REQUIRE(result->termination() ==
	        RemezTermination::StationaryIsolationIncomplete);
	REQUIRE_FALSE(result->proof_kind());
	REQUIRE(result->root_isolation());
	REQUIRE(result->root_isolation()->termination() ==
	        IsolationTermination::Partial);
	REQUIRE(result->upper_bound() <= 1e-12);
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
	REQUIRE(first->iterations() >= 3);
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

TEST_CASE("Remez appends and validates its workspace admission cap",
          "[unit][remez][resource][config]") {
	auto const legacy_options = RemezOptions<double>{
			1e-9, 1e-8, 7, 1e-6, 1e-7, 33, RootIsolationConfig<double>{}, true,
	};
	CHECK(legacy_options.absolute_tolerance == 1e-9);
	CHECK(legacy_options.relative_tolerance == 1e-8);
	CHECK(legacy_options.max_iterations == 7);
	CHECK(legacy_options.exchange_grid_size == 33);
	CHECK(legacy_options.verbose);
	CHECK(legacy_options.max_workspace_bytes == (std::size_t{1} << 30U));

	auto legacy_config = RemezConfig<double>::create(legacy_options);
	REQUIRE(legacy_config);
	CHECK(legacy_config->max_workspace_bytes() == (std::size_t{1} << 30U));

	auto invalid_options = RemezOptions<double>{};
	invalid_options.max_workspace_bytes = 0;
	auto invalid = RemezConfig<double>::create(invalid_options);
	REQUIRE_FALSE(invalid);
	CHECK(invalid.error() == RemezFailure::InvalidConfiguration);
}

TEST_CASE("Remez admits dense workspace before allocation or target evaluation",
          "[unit][remez][resource][cap]") {
	// degree 1 has n = 3 references and requires
	// (n*n + 2*n) * sizeof(double) = 120 modeled bytes.
	auto calls = std::size_t{};
	auto const zero = target([&calls]<typename Scalar>(Scalar x) -> Scalar {
		++calls;
		return Scalar{x * Scalar{0.0}};
	});

	SECTION("one byte below the exact requirement") {
		auto options = RemezOptions<double>{};
		options.max_workspace_bytes = 119;
		auto configured = RemezConfig<double>::create(options);
		REQUIRE(configured);
		auto const previous_mode = std::fegetround();
		REQUIRE(previous_mode != -1);
		auto restore = rounding_restore{previous_mode};
		REQUIRE(std::fesetround(FE_UPWARD) == 0);

		auto result = remez_approximation(zero, 1, interval_t<double>{-1.0, 1.0},
		                                  *configured);

		REQUIRE_FALSE(result);
		CHECK(result.error() == RemezFailure::ResourceLimit);
		CHECK(calls == 0);
		CHECK(std::fegetround() == FE_UPWARD);
	}

	SECTION("the exact requirement is admitted") {
		auto options = RemezOptions<double>{};
		options.max_workspace_bytes = 120;
		auto configured = RemezConfig<double>::create(options);
		REQUIRE(configured);
		auto const previous_mode = std::fegetround();
		REQUIRE(previous_mode != -1);
		auto restore = rounding_restore{previous_mode};
		REQUIRE(std::fesetround(FE_UPWARD) == 0);

		auto result = remez_approximation(zero, 1, interval_t<double>{-1.0, 1.0},
		                                  *configured);

		REQUIRE(result);
		CHECK(calls > 0);
		CHECK(std::fegetround() == FE_UPWARD);
	}
}

TEST_CASE("Remez rejects unrepresentable dense systems before evaluation",
          "[unit][remez][resource][overflow]") {
	auto calls = std::size_t{};
	auto const zero = target([&calls]<typename Scalar>(Scalar x) -> Scalar {
		++calls;
		return Scalar{x * Scalar{0.0}};
	});
	auto const previous_mode = std::fegetround();
	REQUIRE(previous_mode != -1);
	auto restore = rounding_restore{previous_mode};
	REQUIRE(std::fesetround(FE_UPWARD) == 0);

	auto result = remez_approximation(zero, std::numeric_limits<int>::max(),
	                                  interval_t<double>{-1.0, 1.0}, config());

	REQUIRE_FALSE(result);
	CHECK(result.error() == RemezFailure::ResourceOverflow);
	CHECK(calls == 0);
	CHECK(std::fegetround() == FE_UPWARD);
}

TEST_CASE(
		"Remez translates endpoint allocation exceptions and restores rounding",
		"[unit][remez][resource][allocation]") {
	auto check = []<typename Exception>() {
		auto const throwing = target([]<typename Scalar>(Scalar x) -> Scalar {
			if constexpr (std::same_as<std::remove_cvref_t<Scalar>, double>) {
				if constexpr (std::same_as<Exception, std::length_error>) {
					throw Exception{"injected length error"};
				} else {
					throw Exception{};
				}
			}
			return Scalar{x};
		});
		auto const previous_mode = std::fegetround();
		REQUIRE(previous_mode != -1);
		auto restore = rounding_restore{previous_mode};
		REQUIRE(std::fesetround(FE_UPWARD) == 0);

		auto result = remez_approximation(throwing, 0,
		                                  interval_t<double>{-1.0, 1.0}, config());

		REQUIRE_FALSE(result);
		CHECK(result.error() == RemezFailure::AllocationFailure);
		CHECK(std::fegetround() == FE_UPWARD);
	};

	SECTION("bad_alloc") {
		check.template operator()<std::bad_alloc>();
	}
	SECTION("length_error") {
		check.template operator()<std::length_error>();
	}
}

TEST_CASE("Remez public alternation solve maps allocation exceptions",
          "[unit][remez][resource][allocation][alternation]") {
	auto check = []<typename Exception>() {
		auto const throwing = target([]<typename Scalar>(Scalar x) -> Scalar {
			if constexpr (std::same_as<std::remove_cvref_t<Scalar>, double>) {
				if constexpr (std::same_as<Exception, std::length_error>) {
					throw Exception{"injected length error"};
				} else {
					throw Exception{};
				}
			}
			return Scalar{x};
		});
		auto const previous_mode = std::fegetround();
		REQUIRE(previous_mode != -1);
		auto restore = rounding_restore{previous_mode};
		REQUIRE(std::fesetround(FE_UPWARD) == 0);

		auto result = solve_alternation_system(
				throwing, 0, interval_t<double>{-1.0, 1.0}, {-1.0, 1.0}, config());

		REQUIRE_FALSE(result);
		CHECK(result.error() == RemezFailure::AllocationFailure);
		CHECK(std::fegetround() == FE_UPWARD);
	};

	SECTION("bad_alloc") {
		check.template operator()<std::bad_alloc>();
	}
	SECTION("length_error") {
		check.template operator()<std::length_error>();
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

TEST_CASE("Remez preserves root causes and detects failed rounding restoration",
          "[unit][remez][cause-mapping][rounding]") {
	using qsp_tools::critical_point::CriticalPointError;
	REQUIRE(detail::root_failure(CriticalPointError::DirectedRoundingFailure) ==
	        RemezFailure::DirectedRoundingFailure);
	REQUIRE(detail::root_failure(CriticalPointError::CallbackFailure) ==
	        RemezFailure::RootCallbackFailure);
	REQUIRE(detail::root_failure(CriticalPointError::InvalidConfiguration) ==
	        RemezFailure::RootInvalidConfiguration);
	REQUIRE(
			detail::root_failure(CriticalPointError::ArithmeticInvariantFailure) ==
			RemezFailure::RootArithmeticFailure);

	auto result = detail::with_nearest_rounding(
			[]() -> std::expected<int, RemezFailure> { return 7; },
			detail::RoundingOperations{.get_round = simulated_get_round,
	                               .set_round = simulated_restore_failure});
	REQUIRE_FALSE(result);
	REQUIRE(result.error() == RemezFailure::RoundingModeFailure);
}

TEST_CASE("Remez exchange is ordered, alternating, and deterministic",
          "[unit][remez][exchange]") {
	SECTION("first exchange replaces a zero-amplitude reference set") {
		auto exchanged = first_exchange(std::vector<double>{-1.0, 1.0}, 0.0, 2);

		REQUIRE(exchanged);
		REQUIRE(*exchanged == std::vector<double>{-1.0, 0.0});
	}

	SECTION("first exchange rejects non-finite references before sorting") {
		auto exchanged = first_exchange(
				std::vector<double>{-1.0, std::numeric_limits<double>::quiet_NaN(),
		                        1.0},
				0.0, 3);

		REQUIRE_FALSE(exchanged);
		REQUIRE(exchanged.error() == RemezFailure::ExchangeFailure);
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

	SECTION("ties retain the inserted exchange sample deterministically") {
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

	SECTION("same-sign duplicate coordinates collapse deterministically") {
		auto extrema = std::vector<AlternationWitness<double>>{
				witness(-1.0, -3.0, -3.0, -3.0, true), witness(0.0, 2.0, 2.0, 2.0),
				witness(0.0, 4.0, 4.0, 4.0), witness(1.0, -5.0, -5.0, -5.0, true)};
		auto exchanged =
				exchange_alternation(extrema, witness(0.5, -6.0, -6.0, -6.0), 3);

		REQUIRE(exchanged);
		REQUIRE(strictly_alternates(*exchanged));
		auto duplicate =
				std::ranges::find(*exchanged, 0.0, &AlternationWitness<double>::point);
		REQUIRE(duplicate != exchanged->end());
		REQUIRE(duplicate->sample_error() == 4.0);
	}

	SECTION("opposite-sign duplicate coordinates are rejected") {
		auto extrema = std::vector<AlternationWitness<double>>{
				witness(-1.0, -3.0, -3.0, -3.0, true), witness(0.0, 2.0, 2.0, 2.0),
				witness(0.0, -4.0, -4.0, -4.0), witness(1.0, 5.0, 5.0, 5.0, true)};
		auto exchanged =
				exchange_alternation(extrema, witness(0.5, -6.0, -6.0, -6.0), 3);

		REQUIRE_FALSE(exchanged);
		REQUIRE(exchanged.error() == RemezFailure::ExchangeFailure);
	}

	SECTION(
			"exchange guidance follows point samples rather than enclosure width") {
		auto const candidates = std::vector<AlternationWitness<double>>{
				witness(-0.5, 1.0, 100.0, 1.0), witness(0.5, 2.0, 2.0, 2.0)};
		auto strongest = detail::strongest_candidate<double>(candidates);

		REQUIRE(strongest);
		REQUIRE(strongest->point() == 0.5);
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
		REQUIRE(result->gap() == result->gap_certificate().gap_upper_bound());
		REQUIRE(result->gap_certificate().certified());
		REQUIRE(result->gap_certificate().gap_upper_bound() <=
		        result->gap_certificate().tolerance_lower_bound());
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
