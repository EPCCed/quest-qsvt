#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <cfenv>
#include <complex>
#include <cstddef>
#include <expected>
#include <limits>
#include <optional>
#include <ranges>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

#include "detail/nlft_workspace.hpp"

namespace workspace = qsp_tools::nlft::details;

namespace {

using Scalar = std::complex<double>;
using Workspace = workspace::NlftWorkspace<Scalar>;
using FailureKind = workspace::NlftWorkspaceFailureKind;

constexpr auto lane_bytes(std::size_t length) noexcept -> std::size_t {
	return 4U * length * sizeof(Scalar);
}

constexpr auto expected_warmed_plan_count(std::size_t requested) noexcept
		-> std::size_t {
#if defined(EIGEN_FFTW_DEFAULT)
	return requested;
#else
	static_cast<void>(requested);
	return 0;
#endif
}

#if defined(EIGEN_FFTW_DEFAULT)
struct FloatingEnvironmentObservation final {
	int rounding{};
	int flags{};
#if defined(__SSE__)
	unsigned int mxcsr{};
#endif
	auto operator==(FloatingEnvironmentObservation const&) const
			-> bool = default;
};

class FloatingEnvironmentOwner final {
 public:
	FloatingEnvironmentOwner() : valid_{std::fegetenv(&environment_) == 0} {
#if defined(__SSE__)
		mxcsr_ = _mm_getcsr();
#endif
	}
	FloatingEnvironmentOwner(FloatingEnvironmentOwner const&) = delete;
	auto operator=(FloatingEnvironmentOwner const&)
			-> FloatingEnvironmentOwner& = delete;
	~FloatingEnvironmentOwner() {
		if (valid_) {
			static_cast<void>(std::fesetenv(&environment_));
#if defined(__SSE__)
			_mm_setcsr(mxcsr_);
#endif
		}
	}

 private:
	std::fenv_t environment_{};
#if defined(__SSE__)
	unsigned int mxcsr_{};
#endif
	bool valid_{};
};

[[nodiscard]] auto observe_floating_environment() noexcept
		-> FloatingEnvironmentObservation {
	return {
			.rounding = std::fegetround(),
			.flags = std::fetestexcept(FE_ALL_EXCEPT),
#if defined(__SSE__)
			.mxcsr = _mm_getcsr(),
#endif
	};
}
#endif

[[nodiscard]] auto request(std::size_t maximum,
                           std::vector<std::size_t> lengths)
		-> workspace::NlftLaneRequest {
	return {.maximum_transform_length = maximum,
	        .required_transform_lengths = std::move(lengths)};
}

static_assert(!std::copy_constructible<Workspace::LaneLease>);
static_assert(!std::is_copy_assignable_v<Workspace::LaneLease>);
static_assert(std::move_constructible<Workspace::LaneLease>);
static_assert(std::is_nothrow_destructible_v<Workspace::LaneLease>);
static_assert(!std::copy_constructible<Workspace::CoefficientLease>);
static_assert(!std::is_copy_assignable_v<Workspace::CoefficientLease>);
static_assert(std::move_constructible<Workspace::CoefficientLease>);
static_assert(std::is_nothrow_destructible_v<Workspace::CoefficientLease>);
static_assert(
		noexcept(std::declval<Workspace::CoefficientLease&>().shrink_to(0)));
static_assert(std::same_as<decltype(std::declval<Workspace const&>()
                                        .reserve_coefficients(0)),
                           std::expected<Workspace::CoefficientLease,
                                         workspace::NlftWorkspaceFailure>>);

}  // namespace

TEST_CASE("NLFT FFT plan warm-up uses one representative buffer per cache key",
          "[unit][qsp][nlft][workspace][fft][performance]") {
	STATIC_REQUIRE(
			workspace::nlft_workspace_implementation::warmup_buffers_per_plan == 1U);
}

#if defined(EIGEN_FFTW_DEFAULT)
TEST_CASE("FFTW lanes use one planning environment and preserve the submitter",
          "[unit][qsp][nlft][workspace][fftw][fenv]") {
	auto environment_owner = FloatingEnvironmentOwner{};
	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	REQUIRE(std::feraiseexcept(FE_INEXACT) == 0);
#if defined(__SSE__)
	constexpr auto flush_to_zero = 1U << 15U;
	_mm_setcsr(_mm_getcsr() & ~flush_to_zero);
#endif
	auto submitter = std::optional<FloatingEnvironmentObservation>{};
	{
		constexpr auto maximum = std::size_t{64};
		auto created =
				Workspace::create({.max_resident_bytes = lane_bytes(maximum)});
		REQUIRE(created.has_value());
		auto pool = std::move(*created);

		// Planning is rooted in the workspace environment, while admission can
		// later drain synchronously on a caller or worker with different state.
		REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
		REQUIRE(std::fesetround(FE_UPWARD) == 0);
		REQUIRE(std::feraiseexcept(FE_DIVBYZERO) == 0);
#if defined(__SSE__)
		_mm_setcsr(_mm_getcsr() | flush_to_zero);
#endif
		submitter = observe_floating_environment();
		auto admitted = pool.acquire(request(maximum, {8, 16, 32, 64})).get();
		REQUIRE(admitted.has_value());
		CHECK(observe_floating_environment() == *submitter);
	}

	REQUIRE(submitter.has_value());
	CHECK(observe_floating_environment() == *submitter);
}
#endif

TEST_CASE(
		"NLFT workspace accounts live coefficients and lane storage under one "
		"exact cap",
		"[unit][qsp][nlft][workspace][coefficients][resource]") {
	constexpr auto transform_length = std::size_t{8};
	constexpr auto coefficient_bytes = std::size_t{64};
	constexpr auto physical_bytes = lane_bytes(transform_length);
	constexpr auto exact_cap = coefficient_bytes + physical_bytes;

	auto created = Workspace::create({.max_resident_bytes = exact_cap});
	REQUIRE(created.has_value());
	auto pool = std::move(*created);

	auto admitted_coefficients = pool.reserve_coefficients(coefficient_bytes);
	REQUIRE(admitted_coefficients.has_value());
	auto coefficients = std::optional<Workspace::CoefficientLease>{
			std::in_place, std::move(*admitted_coefficients)};
	auto const coefficients_only = pool.telemetry();
	CHECK(coefficients_only.resident_coefficients_bytes == coefficient_bytes);
	CHECK(coefficients_only.resident_coefficients_high_water_bytes ==
	      coefficient_bytes);
	CHECK(coefficients_only.known_resident_bytes == coefficient_bytes);
	CHECK(coefficients_only.known_high_water_bytes == coefficient_bytes);
	CHECK(coefficients_only.active_coefficient_leases == 1);

	auto admitted_lane = pool.acquire(transform_length).get();
	REQUIRE(admitted_lane.has_value());
	auto lane = std::optional<Workspace::LaneLease>{std::in_place,
	                                                std::move(*admitted_lane)};
	auto const exact = pool.telemetry();
	CHECK(exact.resident_coefficients_bytes == coefficient_bytes);
	CHECK(exact.leased_physical_bytes == physical_bytes);
	CHECK(exact.known_resident_bytes == exact_cap);
	CHECK(exact.known_high_water_bytes == exact_cap);
	CHECK(exact.active_coefficient_leases == 1);
	CHECK(exact.active_leases == 1);

	coefficients.reset();
	auto const coefficients_released = pool.telemetry();
	CHECK(coefficients_released.resident_coefficients_bytes == 0);
	CHECK(coefficients_released.resident_coefficients_high_water_bytes ==
	      coefficient_bytes);
	CHECK(coefficients_released.leased_physical_bytes == physical_bytes);
	CHECK(coefficients_released.known_resident_bytes == physical_bytes);
	CHECK(coefficients_released.known_high_water_bytes == exact_cap);
	CHECK(coefficients_released.active_coefficient_leases == 0);

	lane.reset();
	auto const all_released = pool.telemetry();
	CHECK(all_released.resident_coefficients_bytes == 0);
	CHECK(all_released.cached_idle_bytes == physical_bytes);
	CHECK(all_released.known_resident_bytes == physical_bytes);
	CHECK(all_released.active_coefficient_leases == 0);
	CHECK(all_released.active_leases == 0);
}

TEST_CASE(
		"NLFT coefficient admission reports exact immediate availability without "
		"suspending",
		"[unit][qsp][nlft][workspace][coefficients][resource]") {
	constexpr auto transform_length = std::size_t{8};
	constexpr auto coefficient_bytes = std::size_t{64};
	constexpr auto physical_bytes = lane_bytes(transform_length);
	auto created = Workspace::create(
			{.max_resident_bytes = physical_bytes + coefficient_bytes});
	REQUIRE(created.has_value());
	auto pool = std::move(*created);

	auto lane_result = pool.acquire(transform_length).get();
	REQUIRE(lane_result.has_value());
	auto lane = std::optional<Workspace::LaneLease>{std::in_place,
	                                                std::move(*lane_result)};

	auto rejected = pool.reserve_coefficients(coefficient_bytes + 1U);
	REQUIRE_FALSE(rejected.has_value());
	CHECK(rejected.error().kind == FailureKind::ResourceLimit);
	CHECK(rejected.error().requested_bytes == coefficient_bytes + 1U);
	CHECK(rejected.error().available_bytes == coefficient_bytes);

	auto exact = pool.reserve_coefficients(coefficient_bytes);
	REQUIRE(exact.has_value());
	auto coefficients = std::optional<Workspace::CoefficientLease>{
			std::in_place, std::move(*exact)};
	CHECK(pool.telemetry().known_resident_bytes ==
	      physical_bytes + coefficient_bytes);

	auto no_room = pool.reserve_coefficients(1);
	REQUIRE_FALSE(no_room.has_value());
	CHECK(no_room.error().kind == FailureKind::ResourceLimit);
	CHECK(no_room.error().requested_bytes == 1);
	CHECK(no_room.error().available_bytes == 0);
	CHECK(pool.telemetry().active_coefficient_leases == 1);

	coefficients.reset();
	lane.reset();
	CHECK(pool.telemetry().active_coefficient_leases == 0);
}

TEST_CASE(
		"NLFT coefficient leases shrink live accounting without losing peak "
		"evidence",
		"[unit][qsp][nlft][workspace][coefficients][lifecycle]") {
	constexpr auto peak_bytes = std::size_t{96};
	constexpr auto shrunk_bytes = std::size_t{32};
	auto created = Workspace::create({.max_resident_bytes = peak_bytes});
	REQUIRE(created.has_value());
	auto pool = std::move(*created);

	auto admitted = pool.reserve_coefficients(peak_bytes);
	REQUIRE(admitted.has_value());
	auto coefficients = std::optional<Workspace::CoefficientLease>{
			std::in_place, std::move(*admitted)};
	REQUIRE(coefficients->bytes() == peak_bytes);

	coefficients->shrink_to(shrunk_bytes);
	auto const shrunk = pool.telemetry();
	CHECK(coefficients->bytes() == shrunk_bytes);
	CHECK(shrunk.resident_coefficients_bytes == shrunk_bytes);
	CHECK(shrunk.resident_coefficients_high_water_bytes == peak_bytes);
	CHECK(shrunk.known_resident_bytes == shrunk_bytes);
	CHECK(shrunk.known_high_water_bytes == peak_bytes);
	CHECK(shrunk.active_coefficient_leases == 1);

	coefficients.reset();
	auto const released = pool.telemetry();
	CHECK(released.resident_coefficients_bytes == 0);
	CHECK(released.resident_coefficients_high_water_bytes == peak_bytes);
	CHECK(released.known_resident_bytes == 0);
	CHECK(released.known_high_water_bytes == peak_bytes);
	CHECK(released.active_coefficient_leases == 0);
}

TEST_CASE(
		"NLFT coefficient admission evicts idle lanes before rejecting live "
		"storage",
		"[unit][qsp][nlft][workspace][coefficients][cache]") {
	constexpr auto transform_length = std::size_t{8};
	constexpr auto coefficient_bytes = std::size_t{64};
	constexpr auto physical_bytes = lane_bytes(transform_length);
	auto created = Workspace::create({.max_resident_bytes = physical_bytes});
	REQUIRE(created.has_value());
	auto pool = std::move(*created);

	{
		auto admitted = pool.acquire(transform_length).get();
		REQUIRE(admitted.has_value());
		auto lane = std::move(*admitted);
	}
	REQUIRE(pool.telemetry().cached_idle_bytes == physical_bytes);

	auto admitted_coefficients = pool.reserve_coefficients(coefficient_bytes);
	REQUIRE(admitted_coefficients.has_value());
	auto coefficients = std::optional<Workspace::CoefficientLease>{
			std::in_place, std::move(*admitted_coefficients)};
	auto const after_eviction = pool.telemetry();
	CHECK(after_eviction.resident_coefficients_bytes == coefficient_bytes);
	CHECK(after_eviction.cached_idle_bytes == 0);
	CHECK(after_eviction.known_resident_bytes == coefficient_bytes);
	CHECK(after_eviction.active_coefficient_leases == 1);
	CHECK(after_eviction.cached_lanes == 0);
	CHECK(after_eviction.idle_evictions == 1);

	coefficients.reset();
	CHECK(pool.telemetry().resident_coefficients_bytes == 0);
}

TEST_CASE("Releasing NLFT coefficient storage restarts queued lane admission",
          "[unit][qsp][nlft][workspace][coefficients][async]") {
	constexpr auto transform_length = std::size_t{8};
	constexpr auto coefficient_bytes = std::size_t{64};
	constexpr auto physical_bytes = lane_bytes(transform_length);
	auto created = Workspace::create({.max_resident_bytes = physical_bytes});
	REQUIRE(created.has_value());
	auto pool = std::move(*created);

	auto admitted_coefficients = pool.reserve_coefficients(coefficient_bytes);
	REQUIRE(admitted_coefficients.has_value());
	auto coefficients = std::optional<Workspace::CoefficientLease>{
			std::in_place, std::move(*admitted_coefficients)};
	auto waiting = pool.acquire(transform_length);
	CHECK_FALSE(waiting.is_ready());
	CHECK(pool.telemetry().pending_requests == 1);

	coefficients.reset();
	REQUIRE(waiting.is_ready());
	auto admitted_lane = waiting.get();
	REQUIRE(admitted_lane.has_value());
	auto lane = std::optional<Workspace::LaneLease>{std::in_place,
	                                                std::move(*admitted_lane)};
	auto const active = pool.telemetry();
	CHECK(active.resident_coefficients_bytes == 0);
	CHECK(active.leased_physical_bytes == physical_bytes);
	CHECK(active.known_high_water_bytes == physical_bytes);
	CHECK(active.active_coefficient_leases == 0);
	CHECK(active.active_leases == 1);
	CHECK(active.pending_requests == 0);

	lane.reset();
}

TEST_CASE("NLFT coefficient accounting remains exact at the size limit",
          "[unit][qsp][nlft][workspace][coefficients][overflow]") {
	constexpr auto maximum = std::numeric_limits<std::size_t>::max();
	auto created = Workspace::create({.max_resident_bytes = maximum});
	REQUIRE(created.has_value());
	auto pool = std::move(*created);

	auto admitted = pool.reserve_coefficients(maximum);
	REQUIRE(admitted.has_value());
	auto coefficients = std::optional<Workspace::CoefficientLease>{
			std::in_place, std::move(*admitted)};
	auto const full = pool.telemetry();
	CHECK(full.resident_coefficients_bytes == maximum);
	CHECK(full.resident_coefficients_high_water_bytes == maximum);
	CHECK(full.known_resident_bytes == maximum);
	CHECK(full.known_high_water_bytes == maximum);
	CHECK(full.active_coefficient_leases == 1);

	auto rejected = pool.reserve_coefficients(1);
	REQUIRE_FALSE(rejected.has_value());
	CHECK(rejected.error().kind == FailureKind::ResourceLimit);
	CHECK(rejected.error().requested_bytes == 1);
	CHECK(rejected.error().available_bytes == 0);

	coefficients.reset();
	auto const empty = pool.telemetry();
	CHECK(empty.resident_coefficients_bytes == 0);
	CHECK(empty.resident_coefficients_high_water_bytes == maximum);
	CHECK(empty.known_resident_bytes == 0);
	CHECK(empty.active_coefficient_leases == 0);
	CHECK(empty.known_high_water_bytes == maximum);
}

TEST_CASE(
		"NLFT workspace admits the exact known-byte cap and reports every "
		"memory class separately",
		"[unit][qsp][nlft][workspace][resource]") {
	constexpr auto transform_length = std::size_t{8};
	constexpr auto resident_coefficients = std::size_t{64};
	constexpr auto physical_bytes = lane_bytes(transform_length);
	constexpr auto exact_cap = resident_coefficients + physical_bytes;

	auto created = Workspace::create({.max_resident_bytes = exact_cap});
	REQUIRE(created.has_value());
	auto pool = std::move(*created);

	auto const empty = pool.telemetry();
	CHECK(empty.resident_coefficients_bytes == 0);
	CHECK(empty.resident_coefficients_high_water_bytes == 0);
	CHECK(empty.leased_physical_bytes == 0);
	CHECK(empty.cached_idle_bytes == 0);
	CHECK(empty.known_resident_bytes == 0);
	CHECK(empty.known_high_water_bytes == 0);
	CHECK(empty.active_leases == 0);
	CHECK(empty.cached_lanes == 0);
	CHECK(empty.lane_constructions == 0);
	CHECK_FALSE(empty.backend_opaque_bytes.has_value());

	auto admitted_coefficients = pool.reserve_coefficients(resident_coefficients);
	REQUIRE(admitted_coefficients.has_value());
	auto coefficients = std::optional<Workspace::CoefficientLease>{
			std::in_place, std::move(*admitted_coefficients)};
	auto admitted = pool.acquire(request(transform_length, {2, 4, 8})).get();
	REQUIRE(admitted.has_value());
	auto lease =
			std::optional<Workspace::LaneLease>{std::in_place, std::move(*admitted)};
	CHECK(lease->maximum_transform_length() == transform_length);
	CHECK(lease->prepared(2));
	CHECK(lease->prepared(4));
	CHECK(lease->prepared(8));
	CHECK(std::ranges::all_of(lease->buffers(), [](auto const& buffer) {
		return buffer.size() == transform_length;
	}));

	auto const active = pool.telemetry();
	CHECK(active.resident_coefficients_bytes == resident_coefficients);
	CHECK(active.leased_physical_bytes == physical_bytes);
	CHECK(active.cached_idle_bytes == 0);
	CHECK(active.known_resident_bytes == exact_cap);
	CHECK(active.known_high_water_bytes == exact_cap);
	CHECK(active.active_leases == 1);
	CHECK(active.cached_lanes == 0);
	CHECK(active.lane_constructions == 1);
	CHECK(active.warmed_forward_plans == expected_warmed_plan_count(3));
	CHECK(active.warmed_inverse_plans == expected_warmed_plan_count(3));
	CHECK_FALSE(active.backend_opaque_bytes.has_value());

	lease.reset();
	auto const idle = pool.telemetry();
	CHECK(idle.leased_physical_bytes == 0);
	CHECK(idle.cached_idle_bytes == physical_bytes);
	CHECK(idle.known_resident_bytes == exact_cap);
	CHECK(idle.known_high_water_bytes == exact_cap);
	CHECK(idle.active_leases == 0);
	CHECK(idle.cached_lanes == 1);
	coefficients.reset();
	CHECK(pool.telemetry().resident_coefficients_bytes == 0);
}

TEST_CASE(
		"NLFT workspace rejects one byte below the lane requirement without "
		"constructing or leasing a lane",
		"[unit][qsp][nlft][workspace][resource]") {
	constexpr auto transform_length = std::size_t{8};
	constexpr auto physical_bytes = lane_bytes(transform_length);
	constexpr auto under_cap = physical_bytes - 1U;

	auto created = Workspace::create({.max_resident_bytes = under_cap});
	REQUIRE(created.has_value());
	auto pool = std::move(*created);
	auto rejected = pool.acquire(transform_length).get();
	REQUIRE_FALSE(rejected.has_value());
	CHECK(rejected.error().kind == FailureKind::ResourceLimit);
	CHECK(rejected.error().requested_bytes == physical_bytes);
	CHECK(rejected.error().available_bytes == physical_bytes - 1U);

	auto const evidence = pool.telemetry();
	CHECK(evidence.active_leases == 0);
	CHECK(evidence.cached_lanes == 0);
	CHECK(evidence.leased_physical_bytes == 0);
	CHECK(evidence.cached_idle_bytes == 0);
	CHECK(evidence.known_resident_bytes == 0);
	CHECK(evidence.lane_constructions == 0);
	CHECK(evidence.pending_requests == 0);
}

TEST_CASE(
		"NLFT workspace admission waits asynchronously and reuses the exact "
		"idle size class",
		"[unit][qsp][nlft][workspace][async]") {
	constexpr auto transform_length = std::size_t{4};
	auto created =
			Workspace::create({.max_resident_bytes = lane_bytes(transform_length)});
	REQUIRE(created.has_value());
	auto pool = std::move(*created);

	auto first_result = pool.acquire(transform_length).get();
	REQUIRE(first_result.has_value());
	auto first = std::optional<Workspace::LaneLease>{std::in_place,
	                                                 std::move(*first_result)};
	auto waiting = pool.acquire(transform_length);
	CHECK_FALSE(waiting.is_ready());
	CHECK(pool.telemetry().pending_requests == 1);

	first.reset();
	REQUIRE(waiting.is_ready());
	auto second_result = waiting.get();
	REQUIRE(second_result.has_value());
	auto second = std::optional<Workspace::LaneLease>{std::in_place,
	                                                  std::move(*second_result)};
	auto const reused = pool.telemetry();
	CHECK(reused.active_leases == 1);
	CHECK(reused.cached_lanes == 0);
	CHECK(reused.pending_requests == 0);
	CHECK(reused.lane_constructions == 1);
	CHECK(reused.cache_hits == 1);

	second.reset();
	CHECK(pool.telemetry().active_leases == 0);
}

TEST_CASE(
		"NLFT workspace evicts an incompatible idle size class before "
		"admitting an otherwise valid request",
		"[unit][qsp][nlft][workspace][cache]") {
	constexpr auto large_length = std::size_t{8};
	constexpr auto small_length = std::size_t{4};
	auto created =
			Workspace::create({.max_resident_bytes = lane_bytes(large_length)});
	REQUIRE(created.has_value());
	auto pool = std::move(*created);

	{
		auto result = pool.acquire(large_length).get();
		REQUIRE(result.has_value());
		auto lease = std::move(*result);
	}
	REQUIRE(pool.telemetry().cached_idle_bytes == lane_bytes(large_length));

	auto smaller_result = pool.acquire(small_length).get();
	REQUIRE(smaller_result.has_value());
	auto smaller = std::optional<Workspace::LaneLease>{
			std::in_place, std::move(*smaller_result)};
	auto const after_eviction = pool.telemetry();
	CHECK(after_eviction.active_leases == 1);
	CHECK(after_eviction.leased_physical_bytes == lane_bytes(small_length));
	CHECK(after_eviction.cached_idle_bytes == 0);
	CHECK(after_eviction.lane_constructions == 2);
	CHECK(after_eviction.idle_evictions == 1);

	smaller.reset();
	auto reused_result = pool.acquire(small_length).get();
	REQUIRE(reused_result.has_value());
	auto reused = std::optional<Workspace::LaneLease>{std::in_place,
	                                                  std::move(*reused_result)};
	CHECK(pool.telemetry().lane_constructions == 2);
	CHECK(pool.telemetry().cache_hits == 1);
	reused.reset();
	CHECK(pool.telemetry().active_leases == 0);
}

TEST_CASE(
		"One max-sized NLFT lane runs a serial subtree without nested "
		"admission or buffer allocation",
		"[unit][qsp][nlft][workspace][serial]") {
	constexpr auto maximum = std::size_t{16};
	auto created = Workspace::create({.max_resident_bytes = lane_bytes(maximum)});
	REQUIRE(created.has_value());
	auto pool = std::move(*created);
	auto admitted = pool.acquire(request(maximum, {2, 4, 8, 16})).get();
	REQUIRE(admitted.has_value());
	auto lease =
			std::optional<Workspace::LaneLease>{std::in_place, std::move(*admitted)};

	auto const original_storage =
			std::array{lease->buffers()[0].data(), lease->buffers()[1].data(),
	               lease->buffers()[2].data(), lease->buffers()[3].data()};
	auto const original_capacity = std::array{
			lease->buffers()[0].capacity(), lease->buffers()[1].capacity(),
			lease->buffers()[2].capacity(), lease->buffers()[3].capacity()};
	CHECK(std::ranges::all_of(original_capacity,
	                          [](auto capacity) { return capacity == maximum; }));
	auto const unprepared = lease->resize_buffers(1);
	REQUIRE_FALSE(unprepared.has_value());
	CHECK(unprepared.error() ==
	      qsp_tools::polynomial::PolynomialError::InvalidArgument);

	for (auto const length : std::array{maximum, std::size_t{8}, std::size_t{4},
	                                    std::size_t{2}, maximum}) {
		REQUIRE(lease->prepared(length));
		REQUIRE(lease->resize_buffers(length).has_value());
		auto& values = lease->buffers()[0];
		auto const source = std::vector<Scalar>(length, Scalar{0.125, -0.375});
		std::ranges::copy(source, values.begin());
		lease->fft().fwd(values.data(), values.data(),
		                 static_cast<Eigen::Index>(length));
		lease->fft().inv(values.data(), values.data(),
		                 static_cast<Eigen::Index>(length));
		for (auto& value : values) {
			value /= static_cast<double>(length);
		}
		for (auto const index : std::views::iota(std::size_t{0}, length)) {
			CHECK(values[index].real() == Catch::Approx(source[index].real()));
			CHECK(values[index].imag() == Catch::Approx(source[index].imag()));
		}
	}

	CHECK(pool.telemetry().active_leases == 1);
	CHECK(pool.telemetry().lane_constructions == 1);
	for (auto const index : std::views::iota(std::size_t{0}, std::size_t{4})) {
		CHECK(lease->buffers()[index].data() == original_storage[index]);
		CHECK(lease->buffers()[index].capacity() == original_capacity[index]);
	}

	lease.reset();
	CHECK(pool.telemetry().active_leases == 0);
}

TEST_CASE(
		"NLFT workspace rejects invalid size classes and overflowing byte "
		"weights without active leases",
		"[unit][qsp][nlft][workspace][validation]") {
	auto created = Workspace::create({.max_resident_bytes = 1024});
	REQUIRE(created.has_value());
	auto pool = std::move(*created);

	for (auto const invalid : std::array{std::size_t{0}, std::size_t{3}}) {
		auto result = pool.acquire(invalid).get();
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().kind == FailureKind::InvalidTransformLength);
	}
	auto overflow =
			pool.acquire(std::bit_floor(std::numeric_limits<std::size_t>::max()))
					.get();
	REQUIRE_FALSE(overflow.has_value());
	CHECK((overflow.error().kind == FailureKind::ResourceOverflow ||
	       overflow.error().kind == FailureKind::InvalidTransformLength));
	CHECK(pool.telemetry().active_leases == 0);
	CHECK(pool.telemetry().lane_constructions == 0);
}
