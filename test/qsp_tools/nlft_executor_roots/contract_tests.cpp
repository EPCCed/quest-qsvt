#include "test_support.hpp"

#include <hpx/modules/executors.hpp>

#include <array>
#include <complex>
#include <concepts>
#include <cstddef>
#include <expected>
#include <memory>
#include <ranges>
#include <type_traits>
#include <utility>
#include <vector>

#include <unsupported/Eigen/FFT>

#include <boost/multiprecision/cpp_dec_float.hpp>

namespace graph = qsp_tools::detail::graph_execution;
namespace nlft = qsp_tools::nlft;
namespace nlft_detail = qsp_tools::nlft::details;
namespace nlft_graph = qsp_tools::nlft::details::nlft_graph_implementation;

namespace {

using nlft_executor_root_test::Scalar;
using nlft_executor_root_test::check_forward_exact;
using nlft_executor_root_test::check_inverse_exact;
using nlft_executor_root_test::check_polynomial_exact;
using nlft_executor_root_test::input;

template <typename Candidate>
concept ExecutorForwardInvocable = requires(Candidate value) {
	nlft::submit_forward_transform(hpx::execution::sequenced_executor{},
	                               std::vector<Candidate>{value}, 0,
	                               nlft::Options{});
};

template <typename Candidate>
concept SequencedForwardInvocable = requires(std::vector<Candidate> values) {
	nlft::forward_transform(values);
};

template <typename Candidate>
concept ExecutorInverseInvocable =
		requires(qsp_tools::polynomial::Laurent<Candidate> value) {
			nlft::submit_inverse_transform(hpx::execution::sequenced_executor{},
		                                   value, value, nlft::Options{});
		};

template <typename Candidate>
concept SequencedInverseInvocable =
		requires(qsp_tools::polynomial::Laurent<Candidate> value) {
			nlft::inverse_transform(value, value);
		};

using MultiprecisionReal = boost::multiprecision::cpp_dec_float_50;
using MultiprecisionScalar = std::complex<MultiprecisionReal>;

static_assert(ExecutorForwardInvocable<std::complex<float>>);
static_assert(ExecutorForwardInvocable<std::complex<double>>);
static_assert(ExecutorForwardInvocable<std::complex<long double>>);
static_assert(SequencedForwardInvocable<std::complex<float>>);
static_assert(SequencedForwardInvocable<std::complex<double>>);
static_assert(SequencedForwardInvocable<std::complex<long double>>);
static_assert(ExecutorInverseInvocable<std::complex<float>>);
static_assert(ExecutorInverseInvocable<std::complex<double>>);
static_assert(ExecutorInverseInvocable<std::complex<long double>>);
static_assert(SequencedInverseInvocable<std::complex<float>>);
static_assert(SequencedInverseInvocable<std::complex<double>>);
static_assert(SequencedInverseInvocable<std::complex<long double>>);
static_assert(!ExecutorForwardInvocable<std::complex<int>>);
static_assert(!ExecutorForwardInvocable<MultiprecisionScalar>);
static_assert(!SequencedForwardInvocable<MultiprecisionScalar>);
static_assert(!ExecutorInverseInvocable<MultiprecisionScalar>);
static_assert(!SequencedInverseInvocable<MultiprecisionScalar>);

struct TestLane final {
	TestLane() { fft_engine.SetFlag(Eigen::FFT<double>::Unscaled); }

	[[nodiscard]] auto fft() noexcept -> Eigen::FFT<double>& {
		return fft_engine;
	}
	[[nodiscard]] auto resize_buffers(std::size_t size)
			-> std::expected<void, qsp_tools::polynomial::PolynomialError> {
		std::ranges::for_each(storage,
		                      [size](auto& buffer) { buffer.resize(size); });
		return {};
	}
	[[nodiscard]] auto buffers() noexcept -> std::array<std::vector<Scalar>, 4>& {
		return storage;
	}

	Eigen::FFT<double> fft_engine;
	std::array<std::vector<Scalar>, 4> storage;
};

[[nodiscard]] auto lifetime_safe_midpoint_inputs()
		-> std::expected<std::array<nlft_detail::LaurentCoefficientView<Scalar>, 4>,
                     nlft::Error> {
	using Laurent = qsp_tools::polynomial::Laurent<Scalar>;
	auto upper = nlft_detail::make_inverse_problem(
			Laurent{{Scalar{0.75, 0.0}, Scalar{0.125, -0.25}, Scalar{-0.5, 0.0}}, 0},
			Laurent{{Scalar{0.25, 0.125}, Scalar{-0.375, 0.0}, Scalar{0.0625, 0.0}},
	            0});
	auto whole = nlft_detail::make_inverse_problem(
			Laurent{{Scalar{0.5, 0.0}, Scalar{0.25, -0.125}, Scalar{-0.125, 0.25},
	             Scalar{0.0625, 0.0}, Scalar{-0.03125, 0.015625}},
	            0},
			Laurent{{Scalar{-0.125, 0.25}, Scalar{0.375, 0.0}, Scalar{0.125, -0.0625},
	             Scalar{-0.25, 0.125}, Scalar{0.015625, 0.0}},
	            0});
	if (!upper || !whole) {
		return std::unexpected(nlft::Error::InvalidInput);
	}
	return std::array{upper->a_star, upper->b, whole->a_star, whole->b};
}

}  // namespace

TEST_CASE(
		"NLFT inverse coefficient views retain backing and preserve exact support",
		"[unit][nlft][graph][view][lifetime][support]") {
	auto views = lifetime_safe_midpoint_inputs();
	REQUIRE(views.has_value());
	CHECK((*views)[0].allocated_range() == std::pair{0, 2});
	CHECK((*views)[2].allocated_range() == std::pair{0, 4});
	CHECK((*views)[0].coeffs_dense()[1] == Scalar{0.125, -0.25});
	CHECK((*views)[3].coeffs_dense()[4] == Scalar{0.015625, 0.0});
	CHECK((*views)[0].owns_lifetime());
	CHECK((*views)[1].owns_lifetime());
	CHECK((*views)[2].owns_lifetime());
	CHECK((*views)[3].owns_lifetime());

	auto const prefix = (*views)[2].prefix(3U);
	REQUIRE(prefix.has_value());
	CHECK(prefix->allocated_range() == std::pair{0, 2});
	CHECK(prefix->coeffs_dense().data() == (*views)[2].coeffs_dense().data());
	CHECK(prefix->params()
	          .template compatible_with<qsp_tools::polynomial::Basis::Laurent>(
								(*views)[2].params()));

	auto lane = TestLane{};
	auto const result =
			nlft_detail::structured_convolution<nlft_detail::InverseMidpoint>(
					lane, *views, nlft_detail::FullOutputSupport{});
	REQUIRE(result.has_value());
	CHECK(result->outputs[0].allocated_range() == std::pair{-2, 4});
	CHECK(result->outputs[1].allocated_range() == std::pair{0, 6});

	using Laurent = qsp_tools::polynomial::Laurent<Scalar>;
	auto const owned_inputs = std::array{
			Laurent{{Scalar{0.75, 0.0}, Scalar{0.125, -0.25}, Scalar{-0.5, 0.0}}, 0},
			Laurent{{Scalar{0.25, 0.125}, Scalar{-0.375, 0.0}, Scalar{0.0625, 0.0}},
	            0},
			Laurent{{Scalar{0.5, 0.0}, Scalar{0.25, -0.125}, Scalar{-0.125, 0.25},
	             Scalar{0.0625, 0.0}, Scalar{-0.03125, 0.015625}},
	            0},
			Laurent{{Scalar{-0.125, 0.25}, Scalar{0.375, 0.0}, Scalar{0.125, -0.0625},
	             Scalar{-0.25, 0.125}, Scalar{0.015625, 0.0}},
	            0}};
	auto owned_lane = TestLane{};
	auto const owned =
			nlft_detail::structured_convolution<nlft_detail::InverseMidpoint>(
					owned_lane, owned_inputs, nlft_detail::FullOutputSupport{});
	REQUIRE(owned.has_value());
	check_polynomial_exact(result->outputs[0], owned->outputs[0]);
	check_polynomial_exact(result->outputs[1], owned->outputs[1]);
}

TEST_CASE("Sequenced NLFT sources borrow existing coefficient storage",
          "[unit][nlft][graph][view][borrowed][allocation]") {
	using Laurent = qsp_tools::polynomial::Laurent<Scalar>;
	auto const gamma = input(9U);
	auto const coefficients = nlft_graph::borrow_reflection_coefficients(gamma);
	REQUIRE(coefficients != nullptr);
	CHECK(coefficients.get() == std::addressof(gamma));
	CHECK(coefficients.use_count() == 0);

	auto const displaced =
			Laurent{{Scalar{0.75, 0.0}, Scalar{0.125, -0.25}, Scalar{-0.5, 0.0}}, -7};
	auto const rebased =
			nlft_detail::LaurentCoefficientView<Scalar>::borrowed_rebased(displaced,
	                                                                  0);
	REQUIRE(rebased.has_value());
	CHECK_FALSE(rebased->owns_lifetime());
	CHECK(rebased->allocated_range() == std::pair{0, 2});
	CHECK(rebased->coeffs_dense().data() == displaced.coeffs_dense().data());
	CHECK(rebased->coeffs_dense()[1] == Scalar{0.125, -0.25});

	auto const tail = rebased->subview(1, 2U);
	REQUIRE(tail.has_value());
	CHECK(tail->allocated_range() == std::pair{1, 2});
	CHECK(tail->coeffs_dense().data() == displaced.coeffs_dense().data() + 1);
}

TEST_CASE("NLFT executor roots own their inputs and match sequenced results",
          "[unit][nlft][graph][executor][ownership][parity]") {
	auto const gamma = input(17);
	auto const expected_forward = nlft::forward_transform(gamma, -7);
	REQUIRE(expected_forward.has_value());
	auto const expected_inverse =
			nlft::inverse_transform(expected_forward->a, expected_forward->b);
	REQUIRE(expected_inverse.has_value());

	auto forward = nlft::submit_forward_transform(
			hpx::execution::sequenced_executor{}, std::vector<Scalar>{gamma}, -7,
			nlft::Options{});
	auto inverse = nlft::submit_inverse_transform(
			hpx::execution::sequenced_executor{},
			qsp_tools::polynomial::Laurent<Scalar>{expected_forward->a},
			qsp_tools::polynomial::Laurent<Scalar>{expected_forward->b},
			nlft::Options{});

	check_forward_exact(forward.get(), expected_forward);
	check_inverse_exact(inverse.get(), expected_inverse);
}

TEST_CASE(
		"Owned inverse input is conjugate-reflected without replacement storage",
		"[unit][nlft][graph][executor][ownership][inverse]") {
	auto source = qsp_tools::polynomial::Laurent<Scalar>{
			{Scalar{1.0, 2.0}, Scalar{3.0, 4.0}, Scalar{5.0, 6.0}}, -2};
	auto const storage = source.coeffs_dense().data();
	auto transformed = nlft_detail::conjugate_owned(std::move(source));
	REQUIRE(transformed.has_value());
	CHECK(transformed->coeffs_dense().data() == storage);
	CHECK(transformed->allocated_range() == std::pair{0, 2});
	check_polynomial_exact(
			*transformed,
			qsp_tools::polynomial::Laurent<Scalar>{
					{Scalar{5.0, -6.0}, Scalar{3.0, -4.0}, Scalar{1.0, -2.0}}, 0});
}
