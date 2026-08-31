#pragma once

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <optional>
#include <ranges>
#include <type_traits>
#include <utility>

#include <boost/multiprecision/cpp_bin_float.hpp>
#include <boost/multiprecision/cpp_complex.hpp>
#include <boost/multiprecision/cpp_dec_float.hpp>

#include "polynomial.hpp"
#include "polynomial/disc_norm.hpp"

namespace qsp_disc_norm_foundation_test {

namespace polynomial = qsp_tools::polynomial;
template <typename Value>
concept DirectlyDiscCertifiable =
		requires(Value value,
             polynomial::SupNormConfig<typename Value::real_type> config) {
			polynomial::certify_sup_norm_on_disc(value, config);
		};

template <typename Report>
concept HasPublicBoundsFactory = requires {
	Report::create(typename Report::real_type{}, typename Report::real_type{});
};

template <typename Real>
concept ExposesDiscNormStorage =
		requires(polynomial::SupNormEnclosure<Real>& report) {
			static_cast<polynomial::detail::SupNormEnclosureStorage<Real>&>(report);
		};

template <typename Value, typename Error>
auto require_value(std::expected<Value, Error> result) -> Value {
	REQUIRE(result.has_value());
	return std::move(*result);
}

template <typename Real, polynomial::Basis B>
auto certify(polynomial::Polynomial<std::complex<Real>, B> const& value,
             std::complex<Real> center,
             Real radius,
             polynomial::SupNormConfig<Real> const& config = {})
		-> std::expected<polynomial::SupNormEnclosure<Real>,
                     polynomial::SupNormFailure> {
	return polynomial::make_certified_disc_norm_input(value, center, radius)
	    .and_then([&](auto input) {
				return polynomial::certify_sup_norm_on_disc(std::move(input), config);
			});
}

template <typename Real>
auto contains(polynomial::SupNormEnclosure<Real> const& report, Real value)
		-> bool {
	return report.lower_bound() <= value && value <= report.upper_bound();
}

using HighPrecision = boost::multiprecision::cpp_bin_float_100;
using HighComplex = boost::multiprecision::cpp_complex_100;

[[nodiscard]] inline auto high_magnitude(HighComplex const& value) -> HighPrecision {
	return sqrt((value.real() * value.real()) + (value.imag() * value.imag()));
}

template <typename Evaluator>
[[nodiscard]] inline auto independent_boundary_sample(Evaluator const& evaluate,
                                               std::complex<double> center,
                                               double radius) -> HighPrecision {
	auto best = HighPrecision{};
	auto const interior_radius = radius * (1.0 - 1.0e-12);
	for (auto index = 0; index < 4096; ++index) {
		auto const theta = (2.0 * std::numbers::pi * index) / 4096.0;
		auto const point = HighComplex{
				HighPrecision{center.real()} +
						HighPrecision{interior_radius} * HighPrecision{std::cos(theta)},
				HighPrecision{center.imag()} +
						HighPrecision{interior_radius} * HighPrecision{std::sin(theta)}};
		best = std::max(best, high_magnitude(evaluate(point)));
	}
	return best;
}

[[nodiscard]] inline auto no_grid_config() -> polynomial::SupNormConfig<double> {
	auto result = polynomial::SupNormConfig<double>::create(
			{.maximum_grid_size = 0,
	     .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()});
	REQUIRE(result.has_value());
	return *result;
}
}  // namespace qsp_disc_norm_foundation_test
