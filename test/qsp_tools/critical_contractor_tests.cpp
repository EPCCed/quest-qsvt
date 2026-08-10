#include <critical_points/contractors.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <expected>
#include <limits>

namespace {

namespace qi = quest_qsvt::intervals;
using qsp_tools::critical_point::ContractorOutcome;
using qsp_tools::critical_point::ContractorProvenance;
using qsp_tools::critical_point::CriticalPointError;
using qsp_tools::critical_point::RootExistenceEvidence;
using qsp_tools::critical_point::RootUniquenessEvidence;

using interval_type = qi::interval<double>;
using evaluation = std::expected<interval_type, CriticalPointError>;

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

auto contains_both_quadratic_roots(auto const& result) -> bool {
	return result.images().contains(-1.0) && result.images().contains(1.0);
}

}  // namespace

TEST_CASE("Extended Newton retains the full point image and every split branch",
          "[unit][critical_point][contractor][extended_newton]") {
	using qsp_tools::critical_point::make_extended_newton_contractor;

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

	auto full_result = full_point(interval_type{-2.0, 2.0}, 0.0);
	REQUIRE(full_result);
	REQUIRE(full_result->images().size() == 1);
	auto const full_component = *full_result->images().begin();
	REQUIRE(qi::same_interval(full_component, interval_type{0.5, 1.0}));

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

TEST_CASE("all scalar contractors preserve known exact roots",
          "[unit][critical_point][contractor][root_preservation]") {
	using qsp_tools::critical_point::make_extended_newton_contractor;
	using qsp_tools::critical_point::make_krawczyk_contractor;
	using qsp_tools::critical_point::make_scalar_hansen_sengupta_contractor;

	auto extended = make_extended_newton_contractor<double>(quadratic_minus_one,
	                                                        quadratic_derivative);
	auto krawczyk = make_krawczyk_contractor<double>(quadratic_minus_one,
	                                                 quadratic_derivative, 0.25);
	auto hansen = make_scalar_hansen_sengupta_contractor<double>(
			quadratic_minus_one, quadratic_derivative);
	STATIC_REQUIRE(
			qsp_tools::critical_point::ScalarRootContractor<decltype(extended),
	                                                    double>);
	STATIC_REQUIRE(
			qsp_tools::critical_point::ScalarRootContractor<decltype(krawczyk),
	                                                    double>);
	STATIC_REQUIRE(
			qsp_tools::critical_point::ScalarRootContractor<decltype(hansen),
	                                                    double>);

	auto check = [](auto const& contractor, ContractorProvenance provenance) {
		auto result = contractor(interval_type{-2.0, 2.0}, 0.0);
		REQUIRE(result);
		REQUIRE(result->contractor() == provenance);
		REQUIRE(contains_both_quadratic_roots(*result));
	};
	check(extended, ContractorProvenance::ExtendedNewton);
	check(krawczyk, ContractorProvenance::Krawczyk);
	check(hansen, ContractorProvenance::ScalarHansenSengupta);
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
	              CriticalPointError::IntervalArithmeticFailure);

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
