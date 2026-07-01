module;

#include <catch2/catch_test_macros.hpp>
#include <iostream>

#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

#include <fmt/format.h>
#include <catch2/matchers/catch_matchers_templated.hpp>
#include <cmath>
#include <numbers>
#include <range/v3/all.hpp>
#include <type_traits>

export module quest.test.qsp.critical;

export import intervals;
export import qsp;

export struct adapted_endpoint_scalar {
	double value{};

	constexpr operator double() const
	{
		return value;
	}
};

export
template <>
struct quest_qsvt::intervals::custom_scalar_traits<adapted_endpoint_scalar> {
	using scalar_type = adapted_endpoint_scalar;
	using base_scalar_type = double;
	using endpoint_type = double;

	static constexpr bool is_supported = true;
	static constexpr bool is_production_endpoint = true;
	static constexpr bool supports_directed_rounding = true;
	static constexpr auto category = quest_qsvt::intervals::scalar_category::endpoint;
};

using namespace qsp_tools;
using namespace qsp_tools::critical_point;
using namespace Catch::Matchers;

export namespace test::qsp::critical {
inline constexpr bool verbose_testing = false;

// Helper functions for testing
template <floating_point T>
constexpr T tolerance = T{1e-12};

template <floating_point T>
class EqualsIntervalMatcher final : public Catch::Matchers::MatcherGenericBase {
 private:
	interval_t<T> range_;
	T tolerance_;

 public:
	explicit EqualsIntervalMatcher(interval_t<T> const& range,
	                               T tol = tolerance<T>)
			: range_{range}, tolerance_{tol} {}

	template <floating_point U>
		requires requires(T a, U b) {
			{ b } -> std::convertible_to<T>;
		}
	auto match(interval_t<U> const& other) const -> bool {
		auto lower_matcher = Catch::Matchers::WithinRel(range_.lower(), tolerance_);
		auto upper_matcher = Catch::Matchers::WithinRel(range_.upper(), tolerance_);

		return lower_matcher.match(other.lower()) &&
		       upper_matcher.match(other.upper());
	}
	std::string describe() const override {
		return std::format("interval matches within tolerance {}", tolerance_);
	}
};

template <floating_point T>
auto EqualsInterval(interval_t<T> const& range, T tol = tolerance<T>)
		-> EqualsIntervalMatcher<T> {
	return EqualsIntervalMatcher<T>{range, tol};
}

template <floating_point T>
bool contains_root(interval_t<T> const& interval,
                   T expected_root,
                   T tol = tolerance<T>) {
	return qi::lower(interval) <= expected_root + tol &&
	       expected_root - tol <= qi::upper(interval);
}

// Helper functions for critical point testing
template <floating_point T>
bool contains_critical_point(
		std::vector<CriticalPoint<T>> const& critical_points,
		T expected_location,
		CriticalPointType expected_type,
		T tol = tolerance<T>) {
	return ranges::any_of(critical_points, [=](auto const& cp) {
		return std::abs(qi::midpoint(cp.location) - expected_location) < tol &&
		       cp.type == expected_type;
	});
}

template <floating_point T>
auto sort_critical_points(std::vector<CriticalPoint<T>> critical_points) {
	ranges::sort(critical_points, [](auto const& a, auto const& b) {
		return qi::lower(a.location) < qi::lower(b.location);
	});
	return critical_points;
}

template <typename Solver, floating_point T>
auto require_roots(Solver& solver, interval_t<T> const& search_domain)
		-> std::vector<Solution<T>> {
	auto roots = solver.find_all_roots(search_domain);
	REQUIRE(roots.has_value());
	return roots.value();
}

template <floating_point T>
class CriticalPointMatcher final : public Catch::Matchers::MatcherGenericBase {
 private:
	interval_t<T> expected_location_;
	CriticalPointType expected_type_;
	T tolerance_;

 public:
	CriticalPointMatcher(T location, CriticalPointType type, T tol = tolerance<T>)
			: expected_location_{location}, expected_type_{type}, tolerance_{tol} {}

	template <floating_point U>
	auto match(CriticalPoint<U> const& cp) const -> bool {
		return std::abs(cp.location.lower() - expected_location_.lower()) <
		           tolerance_ &&
		       std::abs(cp.location.upper() - expected_location_.upper()) <
		           tolerance_ &&
		       cp.type == expected_type_;
	}

	std::string describe() const override {
		return fmt::format("critical point with type {} within tolerance {}",
		                   expected_type_, tolerance_);
	}
};

template <floating_point T>
auto IsCriticalPoint(T location, CriticalPointType type, T tol = tolerance<T>) {
	return CriticalPointMatcher<T>{location, type, tol};
}
}  // namespace test::qsp::critical
