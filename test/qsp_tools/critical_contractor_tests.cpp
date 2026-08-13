#include <critical_points/contractors.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <concepts>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

namespace {

namespace qi = quest_qsvt::intervals;
using qsp_tools::critical_point::ContractorOutcome;
using qsp_tools::critical_point::ContractorProvenance;
using qsp_tools::critical_point::CriticalPointError;
using qsp_tools::critical_point::RootExistenceEvidence;
using qsp_tools::critical_point::RootUniquenessEvidence;

using interval_type = qi::interval<double>;
using evaluation = std::expected<interval_type, CriticalPointError>;

using interval_box = qsp_tools::critical_point::IntervalBox<double, 2>;
using point_vector = qsp_tools::critical_point::PointVector<double, 2>;
using point_matrix = qsp_tools::critical_point::PointMatrix<double, 2>;
using vector_evaluation =
		qsp_tools::critical_point::VectorContractorEvaluation<double, 2>;
using jacobian_evaluation =
		qsp_tools::critical_point::JacobianContractorEvaluation<double, 2>;

auto quadratic_minus_one(interval_type const& x) -> evaluation {
	return qi::square(x) - 1.0;
}

auto quadratic_derivative(interval_type const& x) -> evaluation {
	return 2.0 * x;
}

auto quadratic(interval_type const& x) -> evaluation {
	return qi::square(x);
}

auto quadratic_zero_derivative(interval_type const& x) -> evaluation {
	return 2.0 * x;
}

auto cubic(interval_type const& x) -> evaluation {
	return qi::cube(x);
}

auto cubic_derivative(interval_type const& x) -> evaluation {
	return 3.0 * qi::square(x);
}

auto root_free(interval_type const& x) -> evaluation {
	return qi::square(x) + 1.0;
}

auto coupled_system(interval_box const& x) -> vector_evaluation {
	return interval_box{x[0] + x[1] - 1.0, x[0] - x[1]};
}

auto coupled_jacobian(interval_box const&) -> jacobian_evaluation {
	return qsp_tools::critical_point::IntervalMatrix<double, 2>{
			std::array{interval_type::point(1.0), interval_type::point(1.0)},
			std::array{interval_type::point(1.0), interval_type::point(-1.0)}};
}

auto box_contains(interval_box const& box, point_vector const& point) -> bool {
	return box[0].contains(point[0]) && box[1].contains(point[1]);
}

struct PolynomialRootFamily final {
	std::string_view name;
	interval_type parent;
	std::vector<double> factors;
	std::vector<double> exact_roots;
	std::vector<double> centers;
	std::vector<double> preconditioners;
};

auto factored_polynomial(interval_type const& x,
                         std::span<double const> factors) -> evaluation {
	auto image = interval_type::point(1.0);
	for (auto const root : factors) {
		image *= x - root;
	}
	return image;
}

auto factored_polynomial_derivative(interval_type const& x,
                                    std::span<double const> factors)
		-> evaluation {
	auto image = interval_type::point(0.0);
	for (auto omitted = std::size_t{}; omitted < factors.size(); ++omitted) {
		auto term = interval_type::point(1.0);
		for (auto factor = std::size_t{}; factor < factors.size(); ++factor) {
			if (factor != omitted) {
				term *= x - factors[factor];
			}
		}
		image += term;
	}
	return image;
}

auto polynomial_root_families() -> std::vector<PolynomialRootFamily> {
	return {
			{"simple",
	     interval_type{-1.0, 1.0},
	     {0.25},
	     {0.25},
	     {-0.75, 0.0, 0.75},
	     {0.25, 1.0, 2.0}},
			{"repeated",
	     interval_type{-1.0, 1.0},
	     {0.0, 0.0},
	     {0.0},
	     {-0.5, 0.0, 0.5},
	     {0.25, 0.5, 1.0}},
			{"endpoint",
	     interval_type{-1.0, 1.0},
	     {-1.0},
	     {-1.0},
	     {-1.0, 0.0, 1.0},
	     {0.5, 1.0, 1.5}},
			{"close",
	     interval_type{0.124, 0.126},
	     {0.125, 0.12500001},
	     {0.125, 0.12500001},
	     {0.124, 0.125000005, 0.126},
	     {0.25, 1.0, 500.0}},
			{"symmetric",
	     interval_type{-2.0, 2.0},
	     {-1.0, 1.0},
	     {-1.0, 1.0},
	     {-1.5, 0.0, 1.5},
	     {0.25, 0.5, 1.0}},
			{"flat",
	     interval_type{-1.0, 1.0},
	     {0.0, 0.0, 0.0, 0.0},
	     {0.0},
	     {-0.5, 0.0, 0.5},
	     {0.25, 0.5, 1.0}},
	};
}

}  // namespace

TEST_CASE(
		"the dimension-neutral contractor protocol admits scalar and vector models",
		"[unit][critical_point][contractor][protocol][vector]") {
	using qsp_tools::critical_point::RootContractor;
	using qsp_tools::critical_point::RootContractorResult;
	using qsp_tools::critical_point::VectorHansenSenguptaContractor;
	using qsp_tools::critical_point::VectorRootContractor;

	using function_type = decltype(&coupled_system);
	using jacobian_type = decltype(&coupled_jacobian);
	using contractor_type =
			VectorHansenSenguptaContractor<double, 2, function_type, jacobian_type>;
	using result_type =
			qsp_tools::critical_point::VectorContractorResult<double, 2>;
	using scalar_type =
			decltype(qsp_tools::critical_point::make_extended_newton_contractor<
							 double>(quadratic_minus_one, quadratic_derivative));

	STATIC_REQUIRE(RootContractorResult<
								 qsp_tools::critical_point::ContractorResult<double>>);
	STATIC_REQUIRE(RootContractorResult<result_type>);
	STATIC_REQUIRE(RootContractor<scalar_type>);
	STATIC_REQUIRE(RootContractor<contractor_type>);
	STATIC_REQUIRE(VectorRootContractor<contractor_type, double, 2>);
	STATIC_REQUIRE_FALSE(
			std::constructible_from<result_type, std::vector<interval_box>,
	                            ContractorOutcome, ContractorProvenance,
	                            qsp_tools::critical_point::RootEvidence>);
}

TEST_CASE(
		"two-dimensional Hansen-Sengupta uses sequential Gauss-Seidel contraction",
		"[unit][critical_point][contractor][hansen_sengupta][vector]") {
	using qsp_tools::critical_point::make_vector_hansen_sengupta_contractor;

	auto const parent =
			interval_box{interval_type{-2.0, 2.0}, interval_type{-2.0, 2.0}};
	auto const center = point_vector{0.0, 0.0};
	auto contractor = make_vector_hansen_sengupta_contractor<double, 2>(
			coupled_system, coupled_jacobian,
			point_matrix{std::array{1.0, 0.0}, std::array{0.0, 1.0}});
	auto result = contractor(parent, center);

	REQUIRE(result);
	REQUIRE(result->contractor() == ContractorProvenance::VectorHansenSengupta);
	REQUIRE(result->outcome() == ContractorOutcome::Contracted);
	REQUIRE(result->images().size() == 1);
	CHECK(
			qi::same_interval(result->images().front()[0], interval_type{-1.0, 2.0}));
	CHECK(
			qi::same_interval(result->images().front()[1], interval_type{-1.0, 2.0}));
	CHECK(box_contains(result->images().front(), point_vector{0.5, 0.5}));
	CHECK_FALSE(result->evidence().existence());
	CHECK_FALSE(result->evidence().uniqueness());
}

TEST_CASE(
		"vector Hansen-Sengupta re-intersects nonzero-center translations with the "
		"parent",
		"[unit][critical_point][contractor][hansen_sengupta][vector]["
		"containment]") {
	using box_type = qsp_tools::critical_point::IntervalBox<double, 1>;
	using point_type = qsp_tools::critical_point::PointVector<double, 1>;
	using matrix_type = qsp_tools::critical_point::PointMatrix<double, 1>;
	using vector_result =
			qsp_tools::critical_point::VectorContractorEvaluation<double, 1>;
	using jacobian_result =
			qsp_tools::critical_point::JacobianContractorEvaluation<double, 1>;
	using qsp_tools::critical_point::make_vector_hansen_sengupta_contractor;

	auto const square = [](box_type const& x) -> vector_result {
		return box_type{qi::square(x[0])};
	};
	auto const derivative = [](box_type const& x) -> jacobian_result {
		return qsp_tools::critical_point::IntervalMatrix<double, 1>{
				std::array{2.0 * x[0]}};
	};
	auto const parent = box_type{interval_type{-0.1, 0.3}};
	auto result = make_vector_hansen_sengupta_contractor<double, 1>(
			square, derivative, matrix_type{std::array{1.0}})(parent,
	                                                      point_type{0.2});

	REQUIRE(result);
	REQUIRE_FALSE(result->images().empty());
	auto root_retained = false;
	for (auto const& image : result->images()) {
		CHECK(parent[0].lower_unchecked() <= image[0].lower_unchecked());
		CHECK(image[0].upper_unchecked() <= parent[0].upper_unchecked());
		root_retained = root_retained || image[0].contains(0.0);
	}
	CHECK(root_retained);
}

TEST_CASE(
		"vector Hansen-Sengupta distinguishes rejection unchanged and strict "
		"inclusion",
		"[unit][critical_point][contractor][hansen_sengupta][vector][evidence]") {
	using qsp_tools::critical_point::make_vector_hansen_sengupta_contractor;

	auto const identity =
			point_matrix{std::array{1.0, 0.0}, std::array{0.0, 1.0}};
	auto const inverse =
			point_matrix{std::array{0.5, 0.5}, std::array{0.5, -0.5}};
	auto const zero = point_matrix{std::array{0.0, 0.0}, std::array{0.0, 0.0}};

	SECTION("a root-free component rejects the complete parent box") {
		auto const parent =
				interval_box{interval_type{2.0, 3.0}, interval_type{2.0, 3.0}};
		auto result = make_vector_hansen_sengupta_contractor<double, 2>(
				coupled_system, coupled_jacobian, identity)(parent,
		                                                point_vector{2.5, 2.5});
		REQUIRE(result);
		CHECK(result->outcome() == ContractorOutcome::Rejected);
		CHECK(result->images().empty());
		CHECK_FALSE(result->evidence().existence());
		CHECK_FALSE(result->evidence().uniqueness());
	}

	SECTION("a singular preconditioner is ordinary no progress") {
		auto const parent =
				interval_box{interval_type{-2.0, 2.0}, interval_type{-2.0, 2.0}};
		auto result = make_vector_hansen_sengupta_contractor<double, 2>(
				coupled_system, coupled_jacobian, zero)(parent, point_vector{0.0, 0.0});
		REQUIRE(result);
		REQUIRE(result->outcome() == ContractorOutcome::Unchanged);
		REQUIRE(result->images().size() == 1);
		CHECK(qi::same_interval(result->images().front()[0], parent[0]));
		CHECK(qi::same_interval(result->images().front()[1], parent[1]));
		CHECK_FALSE(result->evidence().existence());
		CHECK_FALSE(result->evidence().uniqueness());
	}

	SECTION("strict inclusion certifies the unique coupled-system root") {
		auto const parent =
				interval_box{interval_type{-2.0, 2.0}, interval_type{-2.0, 2.0}};
		auto result = make_vector_hansen_sengupta_contractor<double, 2>(
				coupled_system, coupled_jacobian, inverse)(parent,
		                                               point_vector{0.0, 0.0});
		REQUIRE(result);
		REQUIRE(result->outcome() == ContractorOutcome::CertifiedUnique);
		REQUIRE(result->images().size() == 1);
		CHECK(box_contains(result->images().front(), point_vector{0.5, 0.5}));
		CHECK(result->evidence().existence() ==
		      RootExistenceEvidence::StrictContractorInclusion);
		CHECK(result->evidence().uniqueness() ==
		      RootUniquenessEvidence::StrictContractorInclusion);
	}
}

TEST_CASE("Extended Newton retains the full point image and every split branch",
          "[unit][critical_point][contractor][extended_newton]") {
	using qsp_tools::critical_point::make_extended_newton_contractor;
	using qsp_tools::critical_point::make_krawczyk_contractor;
	using qsp_tools::critical_point::make_scalar_hansen_sengupta_contractor;

	auto full_point_image = [](interval_type const& x) -> evaluation {
		return x + interval_type{-1.0, -0.5};
	};
	auto unit_derivative = [](interval_type const&) -> evaluation {
		return interval_type::point(1.0);
	};
	auto full_point = make_extended_newton_contractor<double>(full_point_image,
	                                                          unit_derivative);
	STATIC_REQUIRE(
			qsp_tools::critical_point::ScalarRootContractor<decltype(full_point),
	                                                    double>);

	auto check_full_point_image = [](auto const& contractor) {
		auto result = contractor(interval_type{-2.0, 2.0}, 0.0);
		REQUIRE(result);
		REQUIRE(result->images().size() == 1);
		REQUIRE(
				qi::same_interval(*result->images().begin(), interval_type{0.5, 1.0}));
	};
	check_full_point_image(full_point);
	check_full_point_image(
			make_krawczyk_contractor<double>(full_point_image, unit_derivative, 1.0));
	check_full_point_image(make_scalar_hansen_sengupta_contractor<double>(
			full_point_image, unit_derivative));

	auto split = make_extended_newton_contractor<double>(quadratic_minus_one,
	                                                     quadratic_derivative);
	auto split_result = split(interval_type{-2.0, 2.0}, 0.0);
	REQUIRE(split_result);
	REQUIRE(split_result->outcome() == ContractorOutcome::Split);
	REQUIRE(split_result->contractor() == ContractorProvenance::ExtendedNewton);
	REQUIRE(split_result->images().size() == 2);
	REQUIRE(split_result->images().contains(-1.0));
	REQUIRE(split_result->images().contains(1.0));
	auto component = split_result->images().begin();
	REQUIRE(component->lower() == -2.0);
	REQUIRE(component->upper() <= -0.25);
	++component;
	REQUIRE(component->lower() >= 0.25);
	REQUIRE(component->upper() == 2.0);
}

TEST_CASE("generated scalar-contractor families preserve every exact root",
          "[unit][critical_point][contractor][root_preservation][property]") {
	using qsp_tools::critical_point::make_extended_newton_contractor;
	using qsp_tools::critical_point::make_krawczyk_contractor;
	using qsp_tools::critical_point::make_scalar_hansen_sengupta_contractor;

	auto example_function = [](interval_type const& x) -> evaluation {
		return x;
	};
	auto example_derivative = [](interval_type const&) -> evaluation {
		return interval_type::point(1.0);
	};
	auto extended = make_extended_newton_contractor<double>(example_function,
	                                                        example_derivative);
	auto krawczyk = make_krawczyk_contractor<double>(example_function,
	                                                 example_derivative, 1.0);
	auto hansen = make_scalar_hansen_sengupta_contractor<double>(
			example_function, example_derivative);
	STATIC_REQUIRE(
			qsp_tools::critical_point::ScalarRootContractor<decltype(extended),
	                                                    double>);
	STATIC_REQUIRE(
			qsp_tools::critical_point::ScalarRootContractor<decltype(krawczyk),
	                                                    double>);
	STATIC_REQUIRE(
			qsp_tools::critical_point::ScalarRootContractor<decltype(hansen),
	                                                    double>);

	auto contractor_passes = std::size_t{};
	for (auto const& family : polynomial_root_families()) {
		auto function = [factors = family.factors](interval_type const& x) {
			return factored_polynomial(x, factors);
		};
		auto derivative = [factors = family.factors](interval_type const& x) {
			return factored_polynomial_derivative(x, factors);
		};
		auto check = [&](auto const& contractor, ContractorProvenance provenance,
		                 double center, double preconditioner) {
			++contractor_passes;
			INFO("family=" << family.name << " center=" << center
			               << " preconditioner=" << preconditioner);
			auto result = contractor(family.parent, center);
			REQUIRE(result);
			REQUIRE(result->contractor() == provenance);
			for (auto const root : family.exact_roots) {
				REQUIRE(result->images().contains(root));
			}
		};

		for (auto const center : family.centers) {
			check(make_extended_newton_contractor<double>(function, derivative),
			      ContractorProvenance::ExtendedNewton, center, 0.0);
			check(
					make_scalar_hansen_sengupta_contractor<double>(function, derivative),
					ContractorProvenance::ScalarHansenSengupta, center, 0.0);
			for (auto const preconditioner : family.preconditioners) {
				check(make_krawczyk_contractor<double>(function, derivative,
				                                       preconditioner),
				      ContractorProvenance::Krawczyk, center, preconditioner);
			}
		}
	}
	CHECK(contractor_passes == 90);
}

TEST_CASE("contractors reject root-free ranges without manufacturing evidence",
          "[unit][critical_point][contractor][rejected]") {
	using qsp_tools::critical_point::make_extended_newton_contractor;
	using qsp_tools::critical_point::make_krawczyk_contractor;
	using qsp_tools::critical_point::make_scalar_hansen_sengupta_contractor;

	auto derivative = [](interval_type const& x) -> evaluation {
		return 2.0 * x;
	};
	auto check = [](auto const& contractor) {
		auto result = contractor(interval_type{-2.0, 2.0}, 0.0);
		REQUIRE(result);
		REQUIRE(result->outcome() == ContractorOutcome::Rejected);
		REQUIRE(result->images().empty());
		REQUIRE_FALSE(result->evidence().existence());
		REQUIRE_FALSE(result->evidence().uniqueness());
	};
	check(make_extended_newton_contractor<double>(root_free, derivative));
	check(make_krawczyk_contractor<double>(root_free, derivative, 0.5));
	check(make_scalar_hansen_sengupta_contractor<double>(root_free, derivative));

	SECTION("empty parent intersections reject even for coarse parent images") {
		auto coarse_shifted = [](interval_type const& x) -> evaluation {
			if (x.singleton()) {
				return x + 10.0;
			}
			return interval_type{-100.0, 100.0};
		};
		auto unit_derivative = [](interval_type const&) -> evaluation {
			return interval_type::point(1.0);
		};
		check(make_extended_newton_contractor<double>(coarse_shifted,
		                                              unit_derivative));
		check(
				make_krawczyk_contractor<double>(coarse_shifted, unit_derivative, 1.0));
		check(make_scalar_hansen_sengupta_contractor<double>(coarse_shifted,
		                                                     unit_derivative));
	}
}

TEST_CASE("repeated and flat roots remain without false simple uniqueness",
          "[unit][critical_point][contractor][multiple_root]") {
	using qsp_tools::critical_point::make_extended_newton_contractor;
	using qsp_tools::critical_point::make_krawczyk_contractor;
	using qsp_tools::critical_point::make_scalar_hansen_sengupta_contractor;

	auto check = [](auto const& contractor) {
		auto result = contractor(interval_type{-1.0, 1.0}, 0.0);
		REQUIRE(result);
		REQUIRE(result->images().contains(0.0));
		REQUIRE(result->outcome() != ContractorOutcome::CertifiedUnique);
		REQUIRE(result->evidence().existence() ==
		        RootExistenceEvidence::ExactPointRoot);
		REQUIRE_FALSE(result->evidence().uniqueness());
	};

	check(make_extended_newton_contractor<double>(quadratic,
	                                              quadratic_zero_derivative));
	check(make_krawczyk_contractor<double>(quadratic, quadratic_zero_derivative,
	                                       0.5));
	check(make_scalar_hansen_sengupta_contractor<double>(
			quadratic, quadratic_zero_derivative));
	check(make_extended_newton_contractor<double>(cubic, cubic_derivative));
	check(make_krawczyk_contractor<double>(cubic, cubic_derivative, 0.5));
	check(
			make_scalar_hansen_sengupta_contractor<double>(cubic, cubic_derivative));
}

TEST_CASE(
		"strict contractor inclusion carries existence and uniqueness evidence",
		"[unit][critical_point][contractor][certified_unique]") {
	using qsp_tools::critical_point::make_extended_newton_contractor;
	using qsp_tools::critical_point::make_krawczyk_contractor;
	using qsp_tools::critical_point::make_scalar_hansen_sengupta_contractor;

	// A deliberately loose but inclusion-consistent enclosure of f(x)=x+1/4.
	// Endpoint images contain zero, so existence comes from the valid strict
	// contractor inclusion rather than a separately detected sign change.
	auto shifted_identity = [](interval_type const& x) -> evaluation {
		if (x.singleton() && x.lower_unchecked() == 0.0) {
			return interval_type::point(0.25);
		}
		return x + interval_type{-1.0, 1.0};
	};
	auto derivative = [](interval_type const&) -> evaluation {
		return interval_type::point(1.0);
	};
	auto check = [](auto const& contractor) {
		auto result = contractor(interval_type{-1.0, 1.0}, 0.0);
		REQUIRE(result);
		REQUIRE(result->outcome() == ContractorOutcome::CertifiedUnique);
		REQUIRE(result->images().contains(-0.25));
		REQUIRE(result->images().size() == 1);
		REQUIRE(qi::same_interval(*result->images().begin(),
		                          interval_type::point(-0.25)));
		REQUIRE(result->evidence().existence() ==
		        RootExistenceEvidence::StrictContractorInclusion);
		REQUIRE(result->evidence().uniqueness() ==
		        RootUniquenessEvidence::StrictContractorInclusion);
	};
	check(make_extended_newton_contractor<double>(shifted_identity, derivative));
	check(make_krawczyk_contractor<double>(shifted_identity, derivative, 1.0));
	check(make_scalar_hansen_sengupta_contractor<double>(shifted_identity,
	                                                     derivative));
}

TEST_CASE("contractors distinguish proper contraction from certification",
          "[unit][critical_point][contractor][contracted]") {
	using qsp_tools::critical_point::make_extended_newton_contractor;
	using qsp_tools::critical_point::make_krawczyk_contractor;
	using qsp_tools::critical_point::make_scalar_hansen_sengupta_contractor;

	auto uncertain_function = [](interval_type const& x) -> evaluation {
		if (!x.singleton()) {
			return interval_type{-1.0, 1.0};
		}
		return interval_type::point(1.0);
	};
	auto singular_derivative = [](interval_type const&) -> evaluation {
		return interval_type{0.0, 1.0};
	};
	auto check = [](auto const& contractor) {
		auto result = contractor(interval_type{-2.0, 2.0}, 0.0);
		REQUIRE(result);
		REQUIRE(result->outcome() == ContractorOutcome::Contracted);
		REQUIRE(result->images().size() == 1);
		REQUIRE_FALSE(result->evidence().existence());
		REQUIRE_FALSE(result->evidence().uniqueness());
	};
	check(make_extended_newton_contractor<double>(uncertain_function,
	                                              singular_derivative));
	check(make_krawczyk_contractor<double>(uncertain_function,
	                                       singular_derivative, 1.0));
	check(make_scalar_hansen_sengupta_contractor<double>(uncertain_function,
	                                                     singular_derivative));
}

TEST_CASE("root evidence keeps exact and at-most-one claims independent",
          "[unit][critical_point][contractor][evidence]") {
	using qsp_tools::critical_point::make_extended_newton_contractor;
	using qsp_tools::critical_point::make_krawczyk_contractor;
	using qsp_tools::critical_point::make_scalar_hansen_sengupta_contractor;

	auto identity = [](interval_type const& x) -> evaluation { return x; };
	auto derivative = [](interval_type const&) -> evaluation {
		return interval_type::point(1.0);
	};

	auto endpoint = make_extended_newton_contractor<double>(identity, derivative)(
			interval_type{0.0, 2.0}, 1.0);
	REQUIRE(endpoint);
	REQUIRE(endpoint->evidence().existence() ==
	        RootExistenceEvidence::ExactEndpointRoot);
	REQUIRE(endpoint->evidence().uniqueness() ==
	        RootUniquenessEvidence::DerivativeExcludesZero);

	auto point = make_scalar_hansen_sengupta_contractor<double>(
			identity, derivative)(interval_type{-1.0, 1.0}, 0.0);
	REQUIRE(point);
	REQUIRE(point->evidence().existence() ==
	        RootExistenceEvidence::ExactPointRoot);
	REQUIRE(point->evidence().uniqueness());

	auto sign_change = make_krawczyk_contractor<double>(
			identity, derivative, 1.0)(interval_type{-1.0, 1.0}, 0.5);
	REQUIRE(sign_change);
	REQUIRE(sign_change->evidence().existence() ==
	        RootExistenceEvidence::EndpointSignChange);
}

TEST_CASE(
		"ordinary no-progress and unusable Krawczyk preconditioners are unchanged",
		"[unit][critical_point][contractor][unchanged]") {
	using qsp_tools::critical_point::make_krawczyk_contractor;

	auto const parent = interval_type{-1.0, 1.0};
	for (auto const preconditioner :
	     {0.0, std::numeric_limits<double>::denorm_min(),
	      std::numeric_limits<double>::epsilon(),
	      std::numeric_limits<double>::infinity(),
	      std::numeric_limits<double>::quiet_NaN()}) {
		auto contractor = make_krawczyk_contractor<double>(
				quadratic_minus_one, quadratic_derivative, preconditioner);
		auto result = contractor(parent, 0.0);
		REQUIRE(result);
		REQUIRE(result->outcome() == ContractorOutcome::Unchanged);
		REQUIRE(result->images().size() == 1);
		REQUIRE(qi::same_interval(*result->images().begin(), parent));
	}

	auto no_progress = make_krawczyk_contractor<double>(
			quadratic_minus_one, quadratic_derivative, 0.25)(interval_type{-2.0, 2.0},
	                                                     0.0);
	REQUIRE(no_progress);
	REQUIRE(no_progress->outcome() == ContractorOutcome::Unchanged);
	REQUIRE(no_progress->images().size() == 1);
	REQUIRE(qi::same_interval(*no_progress->images().begin(),
	                          interval_type{-2.0, 2.0}));
}

TEST_CASE("contractor callback and broken-arithmetic failures are unexpected",
          "[unit][critical_point][contractor][error]") {
	using qsp_tools::critical_point::make_extended_newton_contractor;
	using qsp_tools::critical_point::make_krawczyk_contractor;
	using qsp_tools::critical_point::make_scalar_hansen_sengupta_contractor;

	auto failure = [](interval_type const&) -> evaluation {
		return std::unexpected(CriticalPointError::NumericalInstability);
	};
	auto empty = [](interval_type const&) -> evaluation {
		return interval_type::empty();
	};
	auto derivative = [](interval_type const&) -> evaluation {
		return interval_type::point(1.0);
	};
	auto require_error = [](auto const& contractor,
	                        CriticalPointError expected_error) {
		auto result = contractor(interval_type{-1.0, 1.0}, 0.0);
		REQUIRE_FALSE(result);
		REQUIRE(result.error() == expected_error);
	};
	require_error(make_extended_newton_contractor<double>(failure, derivative),
	              CriticalPointError::NumericalInstability);
	require_error(make_krawczyk_contractor<double>(failure, derivative, 1.0),
	              CriticalPointError::NumericalInstability);
	require_error(
			make_scalar_hansen_sengupta_contractor<double>(failure, derivative),
			CriticalPointError::NumericalInstability);
	require_error(make_extended_newton_contractor<double>(empty, derivative),
	              CriticalPointError::CallbackFailure);

	auto derivative_failure = [](interval_type const&) -> evaluation {
		return std::unexpected(CriticalPointError::DerivativeUndefined);
	};
	require_error(
			make_extended_newton_contractor<double>(quadratic, derivative_failure),
			CriticalPointError::DerivativeUndefined);
	require_error(
			make_krawczyk_contractor<double>(quadratic, derivative_failure, 1.0),
			CriticalPointError::DerivativeUndefined);
	auto hansen_derivative_failure =
			make_scalar_hansen_sengupta_contractor<double>(quadratic,
	                                                   derivative_failure);
	require_error(hansen_derivative_failure,
	              CriticalPointError::DerivativeUndefined);

	auto endpoint_failure = [](interval_type const& x) -> evaluation {
		if (x.singleton() && x.lower_unchecked() != 0.0) {
			return std::unexpected(CriticalPointError::NumericalInstability);
		}
		return interval_type{-1.0, 1.0};
	};
	require_error(
			make_extended_newton_contractor<double>(endpoint_failure, derivative),
			CriticalPointError::NumericalInstability);
}
