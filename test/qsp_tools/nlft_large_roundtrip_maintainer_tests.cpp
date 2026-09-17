#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <numeric>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

#include "detail/nlft_plan.hpp"
#include "nlft.hpp"

namespace {

namespace nlft = qsp_tools::nlft;
namespace nlft_detail = qsp_tools::nlft::details;

using Real = double;
using Scalar = std::complex<Real>;

struct LargeRoundtripCase final {
	std::size_t coefficient_count;
	std::size_t forward_work;
	std::size_t inverse_work;
	std::size_t forward_workspace_bytes;
	std::size_t inverse_workspace_bytes;
};

[[nodiscard]] auto deterministic_reflections(std::size_t count)
		-> std::vector<Scalar> {
	constexpr auto scale = Real{0x1p-18};
	auto result = std::vector<Scalar>(count);
	std::ranges::transform(
			std::views::iota(std::size_t{}, count), result.begin(), [](auto index) {
				auto const real = static_cast<int>((17U * index + 3U) % 31U) - 15;
				auto const imaginary = static_cast<int>((29U * index + 5U) % 37U) - 18;
				return Scalar{static_cast<Real>(real) * scale,
		                  static_cast<Real>(imaginary) * scale};
			});
	return result;
}

[[nodiscard]] auto dense_span(auto const& polynomial)
		-> std::span<Scalar const> {
	auto const& coefficients = polynomial.coeffs_dense();
	return {coefficients.data(), static_cast<std::size_t>(coefficients.size())};
}

[[nodiscard]] auto maximum_error(std::span<Scalar const> lhs,
                                 std::span<Scalar const> rhs) -> Real {
	REQUIRE(lhs.size() == rhs.size());
	return std::transform_reduce(
			lhs.begin(), lhs.end(), rhs.begin(), Real{},
			[](Real left, Real right) { return std::max(left, right); },
			[](Scalar left, Scalar right) { return std::abs(left - right); });
}

[[nodiscard]] auto roundoff_scale(std::size_t count) -> Real {
	// Each coefficient crosses a logarithmic product tree. Multiplication by N
	// additionally covers the accumulated layer-peeling sensitivity; the small
	// deterministic input below keeps the mathematical condition close to one.
	return std::numeric_limits<Real>::epsilon() * static_cast<Real>(count) *
	       static_cast<Real>(std::bit_width(count));
}

auto check_support(auto const& polynomial, int first, int last) -> void {
	CHECK(polynomial.allocated_range() == std::pair{first, last});
	CHECK(polynomial.size() == last - first + 1);
	CHECK(nlft_detail::finite_polynomial(polynomial));
}

}  // namespace

TEST_CASE(
		"Large committed NLFT sizes retain finite resource-admitted roundtrips",
		"[.nlft-large-roundtrip][unit][qsp][nlft][maintainer]") {
	constexpr auto cases = std::array{
			LargeRoundtripCase{.coefficient_count = 3884U,
	                       .forward_work = 2108516U,
	                       .inverse_work = 6667076U,
	                       .forward_workspace_bytes = 1491456U,
	                       .inverse_workspace_bytes = 2237184U},
			LargeRoundtripCase{.coefficient_count = 8106U,
	                       .forward_work = 4903138U,
	                       .inverse_work = 15483356U,
	                       .forward_workspace_bytes = 3112704U,
	                       .inverse_workspace_bytes = 4669056U},
	};

	for (auto const& test : cases) {
		DYNAMIC_SECTION("coefficient_count=" << test.coefficient_count) {
			auto const defaults = nlft::Options{};
			auto const last = static_cast<int>(test.coefficient_count - 1U);
			auto const forward_plan = nlft_detail::make_forward_plan(
					test.coefficient_count, 0, sizeof(Scalar));
			auto const inverse_plan = nlft_detail::make_inverse_plan(
					test.coefficient_count, -last, 0, sizeof(Scalar));
			REQUIRE(forward_plan.has_value());
			REQUIRE(inverse_plan.has_value());
			CHECK(forward_plan->work() == test.forward_work);
			CHECK(inverse_plan->work() == test.inverse_work);
			CHECK(forward_plan->requested_workspace_bytes() ==
			      test.forward_workspace_bytes);
			CHECK(inverse_plan->requested_workspace_bytes() ==
			      test.inverse_workspace_bytes);
			CHECK(forward_plan->admitted_workspace_bytes() ==
			      forward_plan->requested_workspace_bytes());
			CHECK(inverse_plan->admitted_workspace_bytes() ==
			      inverse_plan->requested_workspace_bytes());
			CHECK(forward_plan->work() <= defaults.max_work);
			CHECK(inverse_plan->work() <= defaults.max_work);
			CHECK(forward_plan->requested_workspace_bytes() <=
			      defaults.max_resident_bytes);
			CHECK(inverse_plan->requested_workspace_bytes() <=
			      defaults.max_resident_bytes);

			auto const reflections =
					deterministic_reflections(test.coefficient_count);
			auto const reflection_energy = std::transform_reduce(
					reflections.begin(), reflections.end(), Real{}, std::plus<>{},
					[](Scalar value) { return std::norm(value); });
			REQUIRE(reflection_energy < Real{0x1p-8});

			auto const forward = nlft::forward_transform(reflections);
			REQUIRE(forward.has_value());
			check_support(forward->a, -last, 0);
			check_support(forward->b, 0, last);

			auto const inverse = nlft::inverse_transform(forward->a, forward->b);
			REQUIRE(inverse.has_value());
			REQUIRE(inverse->reflection_coefficients.size() == reflections.size());
			CHECK(nlft_detail::finite_inverse_state(*inverse));
			check_support(inverse->xi, 0, last);
			check_support(inverse->eta, 0, last);

			auto const recovered =
					std::span<Scalar const>{inverse->reflection_coefficients.data(),
			                            inverse->reflection_coefficients.size()};
			auto const original =
					std::span<Scalar const>{reflections.data(), reflections.size()};
			auto const gamma_error = maximum_error(original, recovered);
			// Six FFTs plus pointwise products occur at each tree level. Sixteen is
			// a conservative per-tree operation factor; recovering gamma crosses the
			// forward and inverse trees.
			constexpr auto per_tree_operation_factor = Real{16};
			auto const gamma_bound = Real{2} * per_tree_operation_factor *
			                         roundoff_scale(test.coefficient_count);
			INFO("maximum reflection-coefficient error=" << gamma_error);
			INFO("reflection-coefficient error bound=" << gamma_bound);
			CHECK(gamma_error <= gamma_bound);

			auto const reconstructed =
					nlft::forward_transform(inverse->reflection_coefficients);
			REQUIRE(reconstructed.has_value());
			check_support(reconstructed->a, -last, 0);
			check_support(reconstructed->b, 0, last);
			auto const a_error =
					maximum_error(dense_span(forward->a), dense_span(reconstructed->a));
			auto const b_error =
					maximum_error(dense_span(forward->b), dense_span(reconstructed->b));
			// Comparing the two scattering pairs adds the reconstruction tree to the
			// original forward and inverse traversals.
			auto const scattering_bound = Real{3} * per_tree_operation_factor *
			                              roundoff_scale(test.coefficient_count);
			INFO("maximum reconstructed a error=" << a_error);
			INFO("maximum reconstructed b error=" << b_error);
			INFO("reconstructed scattering error bound=" << scattering_bound);
			CHECK(a_error <= scattering_bound);
			CHECK(b_error <= scattering_bound);
		}
	}
}
