#include <catch2/catch_test_macros.hpp>

#include <cfenv>
#include <expected>
#include <limits>
#include <stdexcept>
#include <tuple>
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

struct order_sensitive_cubic {
	template <typename Scalar>
	[[nodiscard]] auto operator()(Scalar const& x) const -> Scalar {
		using value_type = std::remove_cvref_t<Scalar>;
		if constexpr (std::same_as<value_type,
		                           autodiff::HigherOrderDual<3, interval_type>>) {
			return Scalar{x * x * x};
		} else if constexpr (std::same_as<value_type, autodiff::HigherOrderDual<
																											2, interval_type>>) {
			return Scalar{x * x};
		} else if constexpr (std::same_as<value_type, autodiff::HigherOrderDual<
																											1, interval_type>>) {
			return Scalar{x};
		} else {
			return Scalar{x * x * x * x};
		}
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

struct shared_constant_callback {
	[[nodiscard]] auto operator()(interval_type const&) const -> interval_type {
		return interval_type::point(1.0);
	}
};

template <std::size_t... Orders>
concept can_make_shared_with_one_callback =
		requires(shared_constant_callback callback) {
			qsp_tools::critical_point::make_shared_interval_derivatives<Orders...>(
					callback);
		};

enum struct foreign_error : std::uint8_t { Unavailable };

class restore_rounding_mode {
 public:
	restore_rounding_mode() noexcept : saved_mode_{std::fegetround()} {}

	~restore_rounding_mode() noexcept {
		if (saved_mode_ >= 0) {
			static_cast<void>(std::fesetround(saved_mode_));
		}
	}

	restore_rounding_mode(restore_rounding_mode const&) = delete;
	auto operator=(restore_rounding_mode const&)
			-> restore_rounding_mode& = delete;

 private:
	int saved_mode_{};
};

}  // namespace

TEST_CASE("shared interval derivatives dispatch declared callback orders",
          "[interval_derivative][shared]") {
	auto shared =
			qsp_tools::critical_point::make_shared_interval_derivatives<1, 3, 5>(
					[](interval_type const&) { return interval_type::point(1.0); },
					[](interval_type const&) { return interval_type::point(3.0); },
					[](interval_type const&) { return interval_type::point(5.0); });

	auto const first = shared.template evaluate<1>(interval_type::point(0.0));
	auto const third = shared.template evaluate<3>(interval_type::point(0.0));
	auto const fifth = shared.template evaluate<5>(interval_type::point(0.0));
	REQUIRE(first);
	REQUIRE(third);
	REQUIRE(fifth);
	CHECK(first->contains(1.0));
	CHECK(third->contains(3.0));
	CHECK(fifth->contains(5.0));
	STATIC_REQUIRE_FALSE(decltype(shared)::template supports<2>);
	STATIC_REQUIRE_FALSE(std::is_default_constructible_v<decltype(shared)>);
	STATIC_REQUIRE_FALSE(std::is_aggregate_v<decltype(shared)>);
}

TEST_CASE("shared interval derivative construction is factory-only",
          "[interval_derivative][shared]") {
	STATIC_REQUIRE(can_make_shared_with_one_callback<1>);
	STATIC_REQUIRE_FALSE(can_make_shared_with_one_callback<1, 2>);
	STATIC_REQUIRE_FALSE(can_make_shared_with_one_callback<0>);
	STATIC_REQUIRE_FALSE(can_make_shared_with_one_callback<1, 1>);
	STATIC_REQUIRE_FALSE(can_make_shared_with_one_callback<2, 1>);

	using shared_type =
			decltype(qsp_tools::critical_point::make_shared_interval_derivatives<1>(
					shared_constant_callback{}));
	STATIC_REQUIRE_FALSE(
			std::is_constructible_v<shared_type,
	                            std::tuple<shared_constant_callback>>);
}

TEST_CASE("shared interval derivatives normalize fallible callback failures",
          "[interval_derivative][shared]") {
	using error = qsp_tools::critical_point::IntervalDerivativeError;
	using result =
			qsp_tools::critical_point::IntervalDerivativeEvaluation<double>;

	auto fallible =
			qsp_tools::critical_point::make_shared_interval_derivatives<1>(
					[](interval_type const&) -> result {
						return std::unexpected(error::CallbackFailure);
					});
	auto const evaluation =
			fallible.template evaluate<1>(interval_type::point(0.0));
	REQUIRE_FALSE(evaluation);
	CHECK(evaluation.error() == error::CallbackFailure);

	auto empty = qsp_tools::critical_point::make_shared_interval_derivatives<1>(
			[](interval_type const&) { return interval_type::empty(); });
	auto const empty_evaluation =
			empty.template evaluate<1>(interval_type::point(0.0));
	REQUIRE_FALSE(empty_evaluation);
	CHECK(empty_evaluation.error() == error::InvalidEnclosure);

	auto infinite =
			qsp_tools::critical_point::make_shared_interval_derivatives<1>(
					[](interval_type const&) {
						return interval_type{-std::numeric_limits<double>::infinity(),
		                             std::numeric_limits<double>::infinity()};
					});
	auto const infinite_evaluation =
			infinite.template evaluate<1>(interval_type::point(0.0));
	REQUIRE_FALSE(infinite_evaluation);
	CHECK(infinite_evaluation.error() == error::NonFiniteEnclosure);

	auto throwing =
			qsp_tools::critical_point::make_shared_interval_derivatives<1>(
					[](interval_type const&) -> interval_type {
						throw std::runtime_error{"expected callback failure"};
					});
	auto const throwing_evaluation =
			throwing.template evaluate<1>(interval_type::point(0.0));
	REQUIRE_FALSE(throwing_evaluation);
	CHECK(throwing_evaluation.error() == error::CallbackFailure);
}

TEST_CASE(
		"shared interval derivatives restore rounding and require mapped errors",
		"[interval_derivative][shared]") {
	using error = qsp_tools::critical_point::IntervalDerivativeError;
	using result =
			qsp_tools::critical_point::IntervalDerivativeEvaluation<double>;
	restore_rounding_mode restore_mode;

	REQUIRE(std::fesetround(FE_TONEAREST) == 0);
	auto valid = qsp_tools::critical_point::make_shared_interval_derivatives<1>(
			[](interval_type const&) { return interval_type::point(1.0); });
	REQUIRE(valid.template evaluate<1>(interval_type::point(0.0)));
	CHECK(std::fegetround() == FE_TONEAREST);

	auto foreign =
			[](interval_type const&) -> std::expected<interval_type, foreign_error> {
		return interval_type::point(1.0);
	};
	using foreign_bundle =
			decltype(qsp_tools::critical_point::make_shared_interval_derivatives<1>(
					foreign));
	STATIC_REQUIRE_FALSE(
			qsp_tools::critical_point::interval_derivative_evaluator_for<
					foreign_bundle, 1, double>);

	auto mapped = [foreign](interval_type const& value) -> result {
		return foreign(value).transform_error(
				[](foreign_error) { return error::CallbackFailure; });
	};
	auto mapped_bundle =
			qsp_tools::critical_point::make_shared_interval_derivatives<1>(mapped);
	STATIC_REQUIRE(qsp_tools::critical_point::interval_derivative_evaluator_for<
								 decltype(mapped_bundle), 1, double>);
	REQUIRE(mapped_bundle.template evaluate<1>(interval_type::point(0.0)));
}

TEST_CASE("generated and shared bundles carry distinct accepted provenance",
          "[interval_derivative][shared]") {
	auto generated =
			qsp_tools::critical_point::make_interval_derivatives<1>(cubic{});
	auto shared = qsp_tools::critical_point::make_shared_interval_derivatives<1>(
			[](interval_type const&) { return interval_type::point(1.0); });

	STATIC_REQUIRE(qsp_tools::critical_point::interval_derivative_bundle_for<
								 decltype(generated), double, 1>);
	STATIC_REQUIRE(qsp_tools::critical_point::interval_derivative_bundle_for<
								 decltype(shared), double, 1>);
	STATIC_REQUIRE(
			qsp_tools::critical_point::shared_interval_derivative_bundle_for<
					decltype(generated), double, 1>);
	STATIC_REQUIRE(
			qsp_tools::critical_point::shared_interval_derivative_bundle_for<
					decltype(shared), double, 1>);
	STATIC_REQUIRE_FALSE(
			std::same_as<typename decltype(generated)::provenance_type,
	                 typename decltype(shared)::provenance_type>);
}

TEST_CASE(
		"generated interval derivative order packs are compile-time contracts",
		"[interval_derivative][generated]") {
	STATIC_REQUIRE_FALSE(can_generate_derivatives<>);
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

	auto const first = derivatives.template evaluate<1>(x);
	auto const second = derivatives.template evaluate<2>(x);
	auto const third = derivatives.template evaluate<3>(x);
	auto const fourth = derivatives.template evaluate<4>(x);
	auto const fifth = derivatives.template evaluate<5>(x);
	REQUIRE(first);
	REQUIRE(second);
	REQUIRE(third);
	REQUIRE(fourth);
	REQUIRE(fifth);
	CHECK(first->contains(80.0));
	CHECK(second->contains(160.0));
	CHECK(third->contains(240.0));
	CHECK(fourth->contains(240.0));
	CHECK(fifth->contains(120.0));

	auto const scalar_image = derivatives.template evaluate<1>(2.0);
	auto const interval_image = derivatives.template evaluate<1>(x);
	REQUIRE(scalar_image);
	REQUIRE(interval_image);
	CHECK(qi::same_interval(*scalar_image, *interval_image));
}

TEST_CASE("generated derivative orders share the maximum-order instantiation",
          "[interval_derivative][generated][coherence]") {
	auto derivatives =
			qsp_tools::critical_point::make_interval_derivatives<1, 2, 3>(
					order_sensitive_cubic{});
	auto const x = interval_type::point(2.0);
	auto const first = derivatives.template evaluate<1>(x);
	auto const second = derivatives.template evaluate<2>(x);
	auto const third = derivatives.template evaluate<3>(x);

	REQUIRE(first);
	REQUIRE(second);
	REQUIRE(third);
	CHECK(first->contains(12.0));
	CHECK(second->contains(12.0));
	CHECK(third->contains(6.0));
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
