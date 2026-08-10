#include <catch2/catch_test_macros.hpp>

#include <type_traits>
#include <utility>

#include <intervals.hpp>

#include "interval_derivative.hpp"

namespace {

namespace qi = quest_qsvt::intervals;
using interval_type = qsp_tools::critical_point::interval_t<double>;

struct polynomial_function {
	template <typename Scalar>
	[[nodiscard]] auto operator()(Scalar const& x) const -> Scalar {
		return Scalar{x * x * x};
	}
};

template <std::size_t... Orders>
concept can_generate_derivatives = requires(polynomial_function function) {
	qsp_tools::critical_point::make_interval_derivatives<Orders...>(
			std::move(function));
};

template <typename Bundle, std::size_t Order>
concept can_evaluate = requires(Bundle const& bundle, interval_type const& x) {
	bundle.template evaluate<Order>(x);
};

struct fifth_power {
	template <typename Scalar>
	[[nodiscard]] auto operator()(Scalar const& x) const -> Scalar {
		return Scalar{x * x * x * x * x};
	}
};

struct cubic {
	template <typename Scalar>
	[[nodiscard]] auto operator()(Scalar const& x) const -> Scalar {
		return Scalar{x * x * x};
	}
};

struct move_only_square {
	move_only_square() = default;
	move_only_square(move_only_square&&) = default;
	move_only_square(move_only_square const&) = delete;
	auto operator=(move_only_square&&) -> move_only_square& = default;
	auto operator=(move_only_square const&) -> move_only_square& = delete;

	template <typename Scalar>
	[[nodiscard]] auto operator()(Scalar const& x) const -> Scalar {
		return Scalar{x * x};
	}
};

}  // namespace

TEST_CASE(
		"generated interval derivative order packs are compile-time contracts",
		"[interval_derivative][generated]") {
	STATIC_REQUIRE(can_generate_derivatives<1>);
	STATIC_REQUIRE(can_generate_derivatives<1, 2, 3>);
	STATIC_REQUIRE(can_generate_derivatives<1, 2, 3, 4, 5>);
	STATIC_REQUIRE_FALSE(can_generate_derivatives<0>);
	STATIC_REQUIRE_FALSE(can_generate_derivatives<1, 1>);
	STATIC_REQUIRE_FALSE(can_generate_derivatives<2, 1>);

	using one_three =
			decltype(qsp_tools::critical_point::make_interval_derivatives<1, 3>(
					polynomial_function{}));
	STATIC_REQUIRE(one_three::template supports<1>);
	STATIC_REQUIRE_FALSE(one_three::template supports<2>);
	STATIC_REQUIRE(one_three::template supports<3>);
	STATIC_REQUIRE(can_evaluate<one_three, 1>);
	STATIC_REQUIRE_FALSE(can_evaluate<one_three, 2>);
}

TEST_CASE("generated interval derivatives evaluate orders one through five",
          "[interval_derivative][generated]") {
	auto derivatives =
			qsp_tools::critical_point::make_interval_derivatives<1, 2, 3, 4, 5>(
					fifth_power{});
	auto const x = interval_type::point(2.0);

	REQUIRE(derivatives.template evaluate<1>(x));
	CHECK(derivatives.template evaluate<1>(x)->contains(80.0));
	CHECK(derivatives.template evaluate<2>(x)->contains(160.0));
	CHECK(derivatives.template evaluate<3>(x)->contains(240.0));
	CHECK(derivatives.template evaluate<4>(x)->contains(240.0));
	CHECK(derivatives.template evaluate<5>(x)->contains(120.0));

	auto const scalar_image = derivatives.template evaluate<1>(2.0);
	auto const interval_image = derivatives.template evaluate<1>(x);
	REQUIRE(scalar_image);
	REQUIRE(interval_image);
	CHECK(qi::same_interval(*scalar_image, *interval_image));
}

TEST_CASE("generated interval derivatives enclose a non-singleton cubic",
          "[interval_derivative][generated]") {
	auto derivatives =
			qsp_tools::critical_point::make_interval_derivatives<1, 2, 3>(cubic{});
	auto const x = interval_type{-0.25, 0.5};

	auto const first = derivatives.template evaluate<1>(x);
	auto const second = derivatives.template evaluate<2>(x);
	auto const third = derivatives.template evaluate<3>(x);
	REQUIRE(first);
	REQUIRE(second);
	REQUIRE(third);
	CHECK(first->contains(0.0));
	CHECK(first->contains(0.75));
	CHECK(second->contains(-1.5));
	CHECK(second->contains(3.0));
	CHECK(third->contains(6.0));
}

TEST_CASE("generated interval derivatives retain move-only functions",
          "[interval_derivative][generated]") {
	auto derivatives = qsp_tools::critical_point::make_interval_derivatives<1>(
			move_only_square{});
	using derivative_type = decltype(derivatives);
	STATIC_REQUIRE(std::movable<derivative_type>);
	STATIC_REQUIRE_FALSE(std::copyable<derivative_type>);

	auto const image =
			derivatives.template evaluate<1>(interval_type::point(2.0));
	REQUIRE(image);
	CHECK(image->contains(4.0));
}
