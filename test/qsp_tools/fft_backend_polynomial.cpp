#include "fft_backend_test_prelude.hpp"

#include "polynomial.hpp"

#include "fft_backend_test_support.hpp"

static_assert(
		test::support::fft_backend::selected_for_all_v<float, double, long double>);

#if !defined(QUEST_QSVT_FFT_HEADER_ORDER_PROBE)

#include <algorithm>
#include <array>
#include <complex>
#include <cstddef>
#include <limits>
#include <ranges>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

TEMPLATE_TEST_CASE("Configured FFT preserves exact Laurent cardinal phases",
                   "[polynomial][fft][backend][fft-offset]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	using Scalar = std::complex<Real>;
	constexpr int grid = 32768;
	struct CardinalCase {
		int offset;
		bool alternating;
	};
	std::array const cases{
			CardinalCase{0, false},
			CardinalCase{grid, false},
			CardinalCase{-grid, false},
			CardinalCase{grid / 2, true},
			CardinalCase{-grid / 2, true},
			CardinalCase{std::numeric_limits<int>::min(), false},
			CardinalCase{std::numeric_limits<int>::min() + grid / 2, true}};
	for (auto const& example : cases) {
		CAPTURE(example.offset);
		qsp_tools::polynomial::Laurent<Scalar> const p({Scalar{1, 0}},
		                                               example.offset);
		auto const values = p.try_evaluate_at_roots_of_unity(grid);
		REQUIRE(values.has_value());
		REQUIRE(values->size() == static_cast<std::size_t>(grid));
		// These values are exactly +/-1, independently of trigonometry.
		CHECK(std::ranges::all_of(
				std::views::iota(std::size_t{0}, values->size()),
				[&](std::size_t index) {
					Scalar const expected{
							example.alternating && index % 2 != 0 ? Real{-1} : Real{1}, 0};
					return std::abs((*values)[index] - expected) <=
					       Real{64} * std::numeric_limits<Real>::epsilon();
				}));
	}
}

TEMPLATE_TEST_CASE(
		"Configured FFT folds Laurent aliases across residue wraparound",
		"[polynomial][fft][backend][fft-offset]",
		float,
		double,
		long double) {
	using Real = TestType;
	using Scalar = std::complex<Real>;
	// On fourth roots these polynomials equal 6*z^-1 + 8 + 3*z + 4*z^2.
	std::array const expected{Scalar{21, 0}, Scalar{4, -3}, Scalar{3, 0},
	                          Scalar{4, 3}};
	for (int const offset : {3, -1, -5, std::numeric_limits<int>::min() + 3,
	                         std::numeric_limits<int>::max() - 8}) {
		CAPTURE(offset);
		qsp_tools::polynomial::Laurent<Scalar> const p(
				{Scalar{1}, Scalar{2}, Scalar{3}, Scalar{4}, Scalar{5}, Scalar{6}},
				offset);
		auto const values = p.try_evaluate_at_roots_of_unity(expected.size());
		REQUIRE(values.has_value());
		REQUIRE(values->size() == expected.size());
		for (std::size_t index = 0; index < expected.size(); ++index) {
			CAPTURE(index);
			CHECK(std::abs((*values)[index] - expected[index]) <=
			      Real{256} * std::numeric_limits<Real>::epsilon());
		}
	}
}

#endif
