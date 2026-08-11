#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

#include <boost/multiprecision/cpp_dec_float.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "disc_norm_spectral.hpp"

namespace {

namespace polynomial = qsp_tools::polynomial;
namespace spectral = qsp_tools::polynomial::detail::spectral;

using High = boost::multiprecision::cpp_dec_float_100;

struct HighComplex {
	High real{};
	High imaginary{};
};

[[nodiscard]] auto add(HighComplex const& left, HighComplex const& right)
		-> HighComplex {
	return {left.real + right.real, left.imaginary + right.imaginary};
}

[[nodiscard]] auto multiply(HighComplex const& left, HighComplex const& right)
		-> HighComplex {
	return {(left.real * right.real) - (left.imaginary * right.imaginary),
	        (left.real * right.imaginary) + (left.imaginary * right.real)};
}

template <typename Real>
using Rectangle = polynomial::ComplexRectangle<Real>;

template <typename Real>
[[nodiscard]] auto rectangle_contains(Rectangle<Real> const& rectangle,
                                      HighComplex const& value) -> bool {
	return High{rectangle.real().lower_unchecked()} <= value.real &&
	       value.real <= High{rectangle.real().upper_unchecked()} &&
	       High{rectangle.imaginary().lower_unchecked()} <= value.imaginary &&
	       value.imaginary <= High{rectangle.imaginary().upper_unchecked()};
}

template <typename Real>
[[nodiscard]] auto rectangle_contains(Rectangle<Real> const& rectangle,
                                      std::complex<Real> value) -> bool {
	return rectangle.real().contains(value.real()) &&
	       rectangle.imaginary().contains(value.imag());
}

template <typename Bundle>
concept has_runtime_derivative_selector =
		requires(Bundle const& bundle, std::size_t order) { bundle.values(order); };

template <typename Bundle, std::size_t Order>
concept has_compile_time_derivative =
		requires(Bundle const& bundle) { bundle.template values<Order>(); };

using DoubleBundle = spectral::SpectralBundle<double, 0, 1>;
static_assert(!has_runtime_derivative_selector<DoubleBundle>);
static_assert(has_compile_time_derivative<DoubleBundle, 0>);
static_assert(has_compile_time_derivative<DoubleBundle, 1>);
static_assert(!has_compile_time_derivative<DoubleBundle, 2>);
static_assert(std::same_as<decltype(std::declval<DoubleBundle const&>()
                                        .template values<0>()),
                           std::span<Rectangle<double> const>>);
static_assert(std::same_as<decltype(std::declval<DoubleBundle const&>()
                                        .template values<1>()),
                           std::span<Rectangle<double> const>>);

class rounding_restore final {
 public:
	rounding_restore() noexcept : mode_{std::fegetround()} {}
	~rounding_restore() noexcept {
		if (mode_ >= 0) {
			static_cast<void>(std::fesetround(mode_));
		}
	}

	rounding_restore(rounding_restore const&) = delete;
	auto operator=(rounding_restore const&) -> rounding_restore& = delete;

 private:
	int mode_{};
};

struct injected_rounding_state {
	int mode{FE_TONEAREST};
	int set_calls{};
	bool fail_current{};
	bool fail_upward{};
	bool fail_restore{};
};

struct injected_rounding_control {
	injected_rounding_state* state{};

	[[nodiscard]] auto current() const noexcept -> int {
		return state->fail_current ? -1 : state->mode;
	}

	[[nodiscard]] auto set(int mode) const noexcept -> bool {
		++state->set_calls;
		if ((mode == FE_UPWARD && state->fail_upward) ||
		    (mode != FE_UPWARD && state->fail_restore)) {
			return false;
		}
		state->mode = mode;
		return true;
	}
};

[[nodiscard]] auto signed_residue(std::int64_t exponent, std::size_t size)
		-> std::size_t {
	if (exponent >= 0) {
		return static_cast<std::uint64_t>(exponent) % size;
	}
	auto const magnitude = static_cast<std::uint64_t>(-(exponent + 1)) + 1U;
	auto const residue = magnitude % size;
	return residue == 0 ? 0 : size - residue;
}

[[nodiscard]] auto exact_small_root(std::size_t size, std::size_t index)
		-> HighComplex {
	if (size == 1) {
		return {High{1}, High{0}};
	}
	if (size == 2) {
		return index == 0 ? HighComplex{High{1}, High{0}}
		                  : HighComplex{High{-1}, High{0}};
	}
	switch (index % 4) {
		case 0:
			return {High{1}, High{0}};
		case 1:
			return {High{0}, High{1}};
		case 2:
			return {High{-1}, High{0}};
		default:
			return {High{0}, High{-1}};
	}
}

[[nodiscard]] auto high_root(std::size_t size, std::size_t index)
		-> HighComplex {
	if (size <= 4) {
		return exact_small_root(size, index);
	}
	index %= size;
	if (index == 0) {
		return {High{1}, High{0}};
	}
	if (index == size / 4) {
		return {High{0}, High{1}};
	}
	if (index == size / 2) {
		return {High{-1}, High{0}};
	}
	if (index == 3 * (size / 4)) {
		return {High{0}, High{-1}};
	}
	auto const pi = High{"3.1415926535897932384626433832795028841971693993751"};
	auto const theta = High{2} * pi * High{index} / High{size};
	return {cos(theta), sin(theta)};
}

template <typename Real>
[[nodiscard]] auto direct_dft(std::span<std::complex<Real> const> coefficients,
                              std::int64_t first_exponent,
                              std::size_t grid_index,
                              std::size_t grid_size,
                              bool derivative) -> HighComplex {
	auto result = HighComplex{};
	for (auto index = std::size_t{}; index < coefficients.size(); ++index) {
		auto const exponent = first_exponent + static_cast<std::int64_t>(index);
		auto factor =
				grid_size <= 4
						? exact_small_root(grid_size, (signed_residue(exponent, grid_size) *
		                                       grid_index) %
		                                          grid_size)
						: high_root(grid_size,
		                    (signed_residue(exponent, grid_size) * grid_index) %
		                        grid_size);
		if (derivative) {
			auto const exponent_value = High{std::to_string(exponent)};
			factor = {-exponent_value * factor.imaginary,
			          exponent_value * factor.real};
		}
		auto const coefficient = HighComplex{High{coefficients[index].real()},
		                                     High{coefficients[index].imag()}};
		result = add(result, multiply(coefficient, factor));
	}
	return result;
}

template <typename Expected>
auto require_failure(Expected result, spectral::Failure expected) -> void {
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == expected);
}

}  // namespace

TEMPLATE_TEST_CASE("Machin pi encloses mathematical pi without a libm seed",
                   "[unit][supnorm][disc][spectral][pi]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	auto const pi = spectral::rigorous_pi<Real>();
	REQUIRE(pi.has_value());
	auto const reference =
			High{"3.1415926535897932384626433832795028841971693993751"};
	CHECK(High{3} < High{pi->lower_unchecked()});
	CHECK(High{pi->lower_unchecked()} <= reference);
	CHECK(reference <= High{pi->upper_unchecked()});
	CHECK(High{pi->upper_unchecked()} < High{4});
	CHECK(pi->width() <= Real{128} * std::numeric_limits<Real>::epsilon());
}

TEMPLATE_TEST_CASE("Dyadic roots contain independent high precision roots",
                   "[unit][supnorm][disc][spectral][roots]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	for (auto const size : std::array<std::size_t, 6>{1, 2, 4, 8, 16, 32}) {
		auto roots = spectral::dyadic_roots_of_unity<Real>(size);
		REQUIRE(roots.has_value());
		REQUIRE(roots->size() == size);
		for (auto index = std::size_t{}; index < size; ++index) {
			CAPTURE(size, index);
			CHECK(rectangle_contains((*roots)[index], high_root(size, index)));
		}
	}
}

TEST_CASE("Dyadic root quadrant seeds remain exact",
          "[unit][supnorm][disc][spectral][roots][seeds]") {
	auto roots = spectral::dyadic_roots_of_unity<double>(4);
	REQUIRE(roots.has_value());
	REQUIRE(roots->size() == 4);
	for (auto index = std::size_t{}; index < 4; ++index) {
		CAPTURE(index);
		CHECK(rectangle_contains((*roots)[index], exact_small_root(4, index)));
		CHECK((*roots)[index].real().singleton());
		CHECK((*roots)[index].imaginary().singleton());
	}
}

TEST_CASE(
		"Large dyadic root tables close the seam by exact conjugate mirroring",
		"[unit][supnorm][disc][spectral][roots][large][seam]") {
	for (auto const size : std::array<std::size_t, 2>{8192, 32768}) {
		auto roots = spectral::dyadic_roots_of_unity<double>(size);
		REQUIRE(roots.has_value());
		for (auto const index :
		     {std::size_t{1}, std::size_t{137}, size / 4, size - 137, size - 1}) {
			CAPTURE(size, index);
			CHECK(rectangle_contains((*roots)[index], high_root(size, index)));
		}
		CHECK((*roots)[1].imaginary().lower_unchecked() > 0.0);
		CHECK((*roots)[size - 1].imaginary().upper_unchecked() < 0.0);
		// The diagnostic table constructs only the closed upper half and mirrors
		// it exactly. This avoids two independent outward histories for conjugate
		// roots and makes the 0/2-pi seam representation deterministic.
		CHECK((*roots)[1].real().lower_unchecked() ==
		      (*roots)[size - 1].real().lower_unchecked());
		CHECK((*roots)[1].real().upper_unchecked() ==
		      (*roots)[size - 1].real().upper_unchecked());
		CHECK((*roots)[1].imaginary().lower_unchecked() ==
		      -(*roots)[size - 1].imaginary().upper_unchecked());
		CHECK((*roots)[1].imaginary().upper_unchecked() ==
		      -(*roots)[size - 1].imaginary().lower_unchecked());
	}
}

TEST_CASE("Dyadic root topology rejects zero and non-powers-of-two",
          "[unit][supnorm][disc][spectral][roots][validation]") {
	require_failure(spectral::dyadic_roots_of_unity<double>(0),
	                spectral::Failure::InvalidGridSize);
	require_failure(spectral::dyadic_roots_of_unity<double>(3),
	                spectral::Failure::InvalidGridSize);
}

TEST_CASE("Spectral rounding guard reports acquisition setup body and restore",
          "[unit][supnorm][disc][spectral][rounding]") {
	auto state = injected_rounding_state{.fail_current = true};
	auto result = spectral::with_upward_rounding(
			injected_rounding_control{&state},
			[] { return std::expected<int, spectral::Failure>{17}; });
	require_failure(result, spectral::Failure::DirectedRoundingFailure);
	CHECK(state.set_calls == 0);

	state = injected_rounding_state{.fail_upward = true};
	result = spectral::with_upward_rounding(
			injected_rounding_control{&state},
			[] { return std::expected<int, spectral::Failure>{17}; });
	require_failure(result, spectral::Failure::DirectedRoundingFailure);
	CHECK(state.mode == FE_TONEAREST);
	CHECK(state.set_calls == 1);

	state = injected_rounding_state{};
	result =
			spectral::with_upward_rounding(injected_rounding_control{&state}, [] {
				return std::expected<int, spectral::Failure>{
						std::unexpected(spectral::Failure::NonFiniteCoefficient)};
			});
	require_failure(result, spectral::Failure::NonFiniteCoefficient);
	CHECK(state.mode == FE_TONEAREST);
	CHECK(state.set_calls == 2);

	state = injected_rounding_state{.fail_restore = true};
	result =
			spectral::with_upward_rounding(injected_rounding_control{&state}, [] {
				return std::expected<int, spectral::Failure>{
						std::unexpected(spectral::Failure::NonFiniteCoefficient)};
			});
	require_failure(result, spectral::Failure::DirectedRoundingFailure);
	CHECK(state.mode == FE_UPWARD);
	CHECK(state.set_calls == 2);

	state = injected_rounding_state{};
	result = spectral::with_upward_rounding(
			injected_rounding_control{&state},
			[]() -> std::expected<int, spectral::Failure> {
				throw std::bad_alloc{};
			});
	require_failure(result, spectral::Failure::AllocationFailure);
	CHECK(state.mode == FE_TONEAREST);
	CHECK(state.set_calls == 2);

	state = injected_rounding_state{};
	result = spectral::with_upward_rounding(
			injected_rounding_control{&state},
			[]() -> std::expected<int, spectral::Failure> {
				throw std::runtime_error{"injected body failure"};
			});
	require_failure(result, spectral::Failure::OutwardArithmeticFailure);
	CHECK(state.mode == FE_TONEAREST);
	CHECK(state.set_calls == 2);
}

TEST_CASE("Spectral kernels restore every standard ambient rounding mode",
          "[unit][supnorm][disc][spectral][rounding][ambient]") {
	using Complex = std::complex<double>;
	auto const coefficients = std::array{Complex{1.0, 0.0}, Complex{2.0, -0.25}};
	rounding_restore restore;
	for (auto const mode :
	     std::array{FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO}) {
		REQUIRE(std::fesetround(mode) == 0);
		auto pi = spectral::rigorous_pi<double>();
		REQUIRE(pi.has_value());
		CHECK(std::fegetround() == mode);
		auto roots = spectral::dyadic_roots_of_unity<double>(16);
		REQUIRE(roots.has_value());
		CHECK(std::fegetround() == mode);
		auto prepared = spectral::prepare_signed_spectrum<double>(
				coefficients, -1, 4, spectral::Limits{});
		REQUIRE(prepared.has_value());
		CHECK(std::fegetround() == mode);
	}
}

TEST_CASE("Signed bundled FFT matches exact size one two and four transforms",
          "[unit][supnorm][disc][spectral][fft][small]") {
	using Complex = std::complex<double>;
	auto const rectangle_bytes = sizeof(Rectangle<double>);

	SECTION("size one retains signed derivative provenance") {
		auto const coefficients = std::array{Complex{2.0, 3.0}};
		auto prepared = spectral::prepare_signed_spectrum<double>(
				coefficients, -7, 1, spectral::Limits{});
		REQUIRE(prepared.has_value());
		CHECK(rectangle_contains(prepared->bundle().template values<0>()[0],
		                         Complex{2.0, 3.0}));
		CHECK(rectangle_contains(prepared->bundle().template values<1>()[0],
		                         Complex{21.0, -14.0}));
		CHECK(prepared->accounting().fft_twiddles == 0);
		CHECK(prepared->accounting().fft_butterflies == 0);
		CHECK(prepared->accounting().total_work_units == 1);
		CHECK(prepared->accounting().prepared_coefficient_bytes == rectangle_bytes);
		CHECK(prepared->accounting().fft_buffer_bytes == 2 * rectangle_bytes);
		CHECK(prepared->accounting().twiddle_table_bytes == 0);
		CHECK(prepared->accounting().logical_workspace_peak_bytes ==
		      3 * rectangle_bytes);
	}

	SECTION("size two uses the positive angular convention") {
		auto const coefficients = std::array{Complex{1.0, 0.0}, Complex{2.0, 0.0}};
		auto prepared = spectral::prepare_signed_spectrum<double>(
				coefficients, 0, 2, spectral::Limits{});
		REQUIRE(prepared.has_value());
		CHECK(rectangle_contains(prepared->bundle().template values<0>()[0],
		                         Complex{3.0, 0.0}));
		CHECK(rectangle_contains(prepared->bundle().template values<0>()[1],
		                         Complex{-1.0, 0.0}));
		CHECK(rectangle_contains(prepared->bundle().template values<1>()[0],
		                         Complex{0.0, 2.0}));
		CHECK(rectangle_contains(prepared->bundle().template values<1>()[1],
		                         Complex{0.0, -2.0}));
		CHECK(prepared->accounting().fft_twiddles == 1);
		CHECK(prepared->accounting().fft_butterflies == 2);
		CHECK(prepared->accounting().total_work_units == 5);
	}

	SECTION("size four rotates odd signed support by residue") {
		auto const coefficients =
				std::array{Complex{1.0, 0.0}, Complex{2.0, 0.0}, Complex{-1.0, 0.0}};
		auto prepared = spectral::prepare_signed_spectrum<double>(
				coefficients, -1, 4, spectral::Limits{});
		REQUIRE(prepared.has_value());
		for (auto sample = std::size_t{}; sample < 4; ++sample) {
			CAPTURE(sample);
			CHECK(rectangle_contains(
					prepared->bundle().template values<0>()[sample],
					direct_dft<double>(coefficients, -1, sample, 4, false)));
			CHECK(rectangle_contains(
					prepared->bundle().template values<1>()[sample],
					direct_dft<double>(coefficients, -1, sample, 4, true)));
		}
		CHECK(prepared->accounting().fft_twiddles == 2);
		CHECK(prepared->accounting().fft_butterflies == 8);
		CHECK(prepared->accounting().total_work_units == 13);
	}
}

TEST_CASE("Signed bundled FFT contains an independent direct DFT",
          "[unit][supnorm][disc][spectral][fft][oracle]") {
	using Complex = std::complex<double>;
	auto const coefficients = std::array{
			Complex{0.25, -0.125}, Complex{-0.75, 0.5},  Complex{0.0, 0.25},
			Complex{1.25, -0.375}, Complex{-0.5, -0.25}, Complex{0.125, 0.75},
			Complex{-0.625, 0.0}};
	auto prepared = spectral::prepare_signed_spectrum<double>(
			coefficients, -3, 16, spectral::Limits{});
	REQUIRE(prepared.has_value());
	for (auto sample = std::size_t{}; sample < 16; ++sample) {
		CAPTURE(sample);
		CHECK(rectangle_contains(
				prepared->bundle().template values<0>()[sample],
				direct_dft<double>(coefficients, -3, sample, 16, false)));
		CHECK(rectangle_contains(
				prepared->bundle().template values<1>()[sample],
				direct_dft<double>(coefficients, -3, sample, 16, true)));
	}
}

TEST_CASE("Signed residues handle both extreme exponents without narrowing",
          "[unit][supnorm][disc][spectral][fft][signed-origin]") {
	using Complex = std::complex<double>;
	auto const coefficients = std::array{Complex{1.0, 0.0}};
	auto minimum = spectral::prepare_signed_spectrum<double>(
			coefficients, std::numeric_limits<std::int64_t>::min(), 4,
			spectral::Limits{});
	REQUIRE(minimum.has_value());
	auto const minimum_high =
			High{std::to_string(std::numeric_limits<std::int64_t>::min())};
	for (auto const& value : minimum->bundle().template values<0>()) {
		CHECK(rectangle_contains(value, Complex{1.0, 0.0}));
	}
	for (auto const& value : minimum->bundle().template values<1>()) {
		CHECK(value.real().contains(0.0));
		CHECK(High{value.imaginary().lower_unchecked()} <= minimum_high);
		CHECK(minimum_high <= High{value.imaginary().upper_unchecked()});
	}

	auto maximum = spectral::prepare_signed_spectrum<double>(
			coefficients, std::numeric_limits<std::int64_t>::max(), 4,
			spectral::Limits{});
	REQUIRE(maximum.has_value());
	auto const maximum_high =
			High{std::to_string(std::numeric_limits<std::int64_t>::max())};
	CHECK(rectangle_contains(maximum->bundle().template values<0>()[1],
	                         HighComplex{High{0}, High{-1}}));
	auto const& derivative = maximum->bundle().template values<1>()[1];
	CHECK(High{derivative.real().lower_unchecked()} <= maximum_high);
	CHECK(maximum_high <= High{derivative.real().upper_unchecked()});
	CHECK(derivative.imaginary().contains(0.0));
}

TEST_CASE("Angular derivative overflow is rejected as broken arithmetic",
          "[unit][supnorm][disc][spectral][fft][overflow]") {
	using Complex = std::complex<double>;
	auto const coefficients =
			std::array{Complex{std::numeric_limits<double>::max(), 0.0}};
	require_failure(spectral::prepare_signed_spectrum<double>(coefficients, 2, 4,
	                                                          spectral::Limits{}),
	                spectral::Failure::OutwardArithmeticFailure);
}

TEST_CASE("Spectral preflight validates exact caps and locked precedence",
          "[unit][supnorm][disc][spectral][preflight]") {
	auto const unrestricted = spectral::Limits{};
	require_failure(
			spectral::preflight_signed_spectrum<double>(1, 0, 0, unrestricted),
			spectral::Failure::InvalidGridSize);
	require_failure(
			spectral::preflight_signed_spectrum<double>(1, 0, 3, unrestricted),
			spectral::Failure::InvalidGridSize);
	require_failure(
			spectral::preflight_signed_spectrum<double>(0, 0, 4, unrestricted),
			spectral::Failure::InvalidSupport);
	require_failure(
			spectral::preflight_signed_spectrum<double>(
					2, std::numeric_limits<std::int64_t>::max(), 4, unrestricted),
			spectral::Failure::InvalidSupport);

	auto reference =
			spectral::preflight_signed_spectrum<double>(7, -3, 16, unrestricted);
	REQUIRE(reference.has_value());
	CHECK(reference->fft_twiddles == 8);
	CHECK(reference->fft_butterflies == 64);
	CHECK(reference->total_work_units == 79);

	auto exact = unrestricted;
	exact.maximum_grid_size = 16;
	exact.maximum_work_units = reference->total_work_units;
	exact.maximum_workspace_bytes = reference->logical_workspace_peak_bytes;
	auto exact_result =
			spectral::preflight_signed_spectrum<double>(7, -3, 16, exact);
	REQUIRE(exact_result.has_value());
	CHECK(*exact_result == *reference);

	auto simultaneous = exact;
	REQUIRE(simultaneous.maximum_workspace_bytes > 0);
	REQUIRE(simultaneous.maximum_grid_size > 0);
	REQUIRE(simultaneous.maximum_work_units > 0);
	--simultaneous.maximum_workspace_bytes;
	--simultaneous.maximum_grid_size;
	--simultaneous.maximum_work_units;
	require_failure(
			spectral::preflight_signed_spectrum<double>(7, -3, 16, simultaneous),
			spectral::Failure::MemoryLimit);

	auto grid_then_work = exact;
	REQUIRE(grid_then_work.maximum_grid_size > 0);
	REQUIRE(grid_then_work.maximum_work_units > 0);
	--grid_then_work.maximum_grid_size;
	--grid_then_work.maximum_work_units;
	require_failure(
			spectral::preflight_signed_spectrum<double>(7, -3, 16, grid_then_work),
			spectral::Failure::GridLimit);

	auto work_only = exact;
	REQUIRE(work_only.maximum_work_units > 0);
	--work_only.maximum_work_units;
	require_failure(
			spectral::preflight_signed_spectrum<double>(7, -3, 16, work_only),
			spectral::Failure::WorkLimit);
}

TEST_CASE("Spectral preflight detects work and byte overflow before allocation",
          "[unit][supnorm][disc][spectral][preflight][overflow]") {
	auto limits = spectral::Limits{};
	limits.maximum_grid_size = std::numeric_limits<std::size_t>::max();
	limits.maximum_work_units = std::numeric_limits<std::size_t>::max();
	limits.maximum_workspace_bytes = std::numeric_limits<std::size_t>::max();

	auto const work_overflow_grid =
			std::bit_floor(std::numeric_limits<std::size_t>::max());
	require_failure(spectral::preflight_signed_spectrum<double>(
											1, 0, work_overflow_grid, limits),
	                spectral::Failure::ResourceOverflow);

	auto const maximum = std::numeric_limits<std::size_t>::max();
	auto const rectangle_bytes = sizeof(Rectangle<long double>);
	auto const peak_fits = [=](std::size_t grid) {
		if (grid > maximum / 2) {
			return false;
		}
		auto const fft_slots = 2 * grid;
		auto const twiddle_slots = grid / 2;
		if (twiddle_slots > maximum - fft_slots) {
			return false;
		}
		auto const simultaneous_slots = fft_slots + twiddle_slots;
		return simultaneous_slots <= (maximum - rectangle_bytes) / rectangle_bytes;
	};
	auto const work_fits = [=](std::size_t grid) {
		auto const levels = static_cast<std::size_t>(std::bit_width(grid) - 1);
		if (levels != 0 && grid > maximum / levels) {
			return false;
		}
		auto const butterflies = grid * levels;
		return butterflies < maximum && (grid / 2) <= maximum - butterflies - 1;
	};
	auto byte_overflow_grid = std::size_t{1};
	while ((peak_fits(byte_overflow_grid) || !work_fits(byte_overflow_grid)) &&
	       byte_overflow_grid <= maximum / 2) {
		byte_overflow_grid *= 2;
	}
	REQUIRE_FALSE(peak_fits(byte_overflow_grid));
	REQUIRE(work_fits(byte_overflow_grid));
	require_failure(spectral::preflight_signed_spectrum<long double>(
											1, 0, byte_overflow_grid, limits),
	                spectral::Failure::ResourceOverflow);
}

TEST_CASE("Spectral preparation rejects every non-finite coefficient component",
          "[unit][supnorm][disc][spectral][validation]") {
	using Complex = std::complex<double>;
	for (auto const value : {std::numeric_limits<double>::quiet_NaN(),
	                         std::numeric_limits<double>::infinity(),
	                         -std::numeric_limits<double>::infinity()}) {
		for (auto const imaginary : {false, true}) {
			auto coefficients = std::array{Complex{1.0, 0.0}, Complex{1.0, 0.0}};
			coefficients[1] = imaginary ? Complex{0.0, value} : Complex{value, 0.0};
			CAPTURE(value, imaginary);
			require_failure(spectral::prepare_signed_spectrum<double>(
													coefficients, 0, 4, spectral::Limits{}),
			                spectral::Failure::NonFiniteCoefficient);
		}
	}

	SECTION("malformed coefficients precede simultaneous resource limits") {
		auto const coefficients =
				std::array{Complex{1.0, 0.0},
		               Complex{std::numeric_limits<double>::quiet_NaN(), 0.0}};
		auto limits = spectral::Limits{.maximum_grid_size = 1,
		                               .maximum_work_units = 0,
		                               .maximum_workspace_bytes = 0};
		require_failure(
				spectral::prepare_signed_spectrum<double>(coefficients, 0, 4, limits),
				spectral::Failure::NonFiniteCoefficient);
	}
}
