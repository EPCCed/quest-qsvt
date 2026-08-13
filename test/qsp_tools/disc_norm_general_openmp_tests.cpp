#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <utility>

#include <Eigen/Core>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "detail/task_runtime.hpp"
#include "disc_norm_impl.hpp"
#include "disc_norm_report_test_utils.hpp"
#include "polynomial.hpp"
#include "polynomial/disc_norm.hpp"

namespace polynomial = qsp_tools::polynomial;
namespace indexed_engine = qsp_tools::polynomial::detail;
namespace report_test = qsp_tools::test::disc_norm_report;
namespace task_runtime = qsp_tools::detail::task_runtime;

namespace {

using Real = double;
using Complex = std::complex<Real>;

auto general_config() -> polynomial::SupNormConfig<Real> {
	auto configured = polynomial::SupNormConfig<Real>::create(
			{.absolute_tolerance = 1.0e-8,
	     .relative_tolerance = 0.0,
	     .minimum_grid_size = 16,
	     .maximum_grid_size = std::size_t{1} << 12,
	     .maximum_arc_count = std::size_t{1} << 13,
	     .maximum_refinements = std::size_t{1} << 12,
	     .maximum_adaptive_work = std::numeric_limits<std::size_t>::max(),
	     .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()});
	REQUIRE(configured.has_value());
	return *configured;
}

auto certify_with_threads(int threads) -> polynomial::SupNormEnclosure<Real> {
#ifdef _OPENMP
	omp_set_dynamic(0);
	omp_set_num_threads(threads);
#else
	(void)threads;
#endif
	using Polynomial =
			polynomial::Polynomial<Complex, polynomial::Basis::Chebyshev>;
	auto const value = Polynomial{{Complex{0.25, -0.5}, Complex{1.0, 0.25}}};
	auto input = polynomial::make_certified_disc_norm_input(
			value, Complex{0.25, 0.5}, Real{0.25});
	REQUIRE(input.has_value());
	auto report =
			polynomial::certify_sup_norm_on_disc(std::move(*input), general_config());
	REQUIRE(report.has_value());
	return std::move(*report);
}

auto centered_config() -> polynomial::SupNormConfig<Real> {
	auto configured = polynomial::SupNormConfig<Real>::create(
			{.absolute_tolerance = 0.0,
	     .relative_tolerance = 0.0,
	     .tail_policy = polynomial::CoefficientTailPolicy::Threshold,
	     .coefficient_threshold = std::ldexp(Real{1}, -50),
	     .minimum_grid_size = 16,
	     .maximum_grid_size = 512,
	     .maximum_arc_count = 1024,
	     .maximum_refinements = 14,
	     .maximum_adaptive_work = std::numeric_limits<std::size_t>::max(),
	     .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()});
	REQUIRE(configured.has_value());
	return *configured;
}

auto centered_gaussian_kernel() -> polynomial::Monomial<Complex> {
	Eigen::VectorX<Complex> coefficients = Eigen::VectorX<Complex>::Zero(81);
	auto real_numerator = std::int64_t{1};
	auto imaginary_numerator = std::int64_t{};
	for (auto term = std::size_t{}; term < 17; ++term) {
		auto const exponent = -3 * static_cast<int>(term);
		coefficients[static_cast<Eigen::Index>(5 * term)] =
				Complex{std::ldexp(static_cast<Real>(real_numerator), exponent),
		            std::ldexp(static_cast<Real>(imaginary_numerator), exponent)};
		auto const next_real = (3 * real_numerator) + (4 * imaginary_numerator);
		auto const next_imaginary =
				(-4 * real_numerator) + (3 * imaginary_numerator);
		real_numerator = next_real;
		imaginary_numerator = next_imaginary;
	}
	// This nonzero is classified into the separate discarded tail while the
	// retained support remains the full centered high-degree span.
	coefficients[1] = Complex{std::ldexp(Real{1}, -55), 0.0};
	return polynomial::Monomial<Complex>{std::move(coefficients)};
}

auto certify_centered_with_threads(int threads)
		-> polynomial::SupNormEnclosure<Real> {
#ifdef _OPENMP
	omp_set_dynamic(0);
	omp_set_num_threads(threads);
#else
	(void)threads;
#endif
	auto const value = centered_gaussian_kernel();
	auto input =
			polynomial::make_certified_disc_norm_input(value, Complex{}, Real{1});
	REQUIRE(input.has_value());
	auto report = polynomial::certify_sup_norm_on_disc(std::move(*input),
	                                                   centered_config());
	REQUIRE(report.has_value());
	return std::move(*report);
}

struct TrackedResult {
	std::atomic_int* live{};
	std::size_t index{};

	TrackedResult(std::atomic_int& count, std::size_t slot) noexcept
			: live{&count}, index{slot} {
		live->fetch_add(1, std::memory_order_relaxed);
	}
	TrackedResult(TrackedResult const&) = delete;
	auto operator=(TrackedResult const&) -> TrackedResult& = delete;
	TrackedResult(TrackedResult&& other) noexcept
			: live{std::exchange(other.live, nullptr)}, index{other.index} {}
	auto operator=(TrackedResult&& other) noexcept -> TrackedResult& {
		if (this != &other) {
			if (live) {
				live->fetch_sub(1, std::memory_order_relaxed);
			}
			live = std::exchange(other.live, nullptr);
			index = other.index;
		}
		return *this;
	}
	~TrackedResult() {
		if (live) {
			live->fetch_sub(1, std::memory_order_relaxed);
		}
	}
};

}  // namespace

TEST_CASE("Disc-norm indexed tasks write every fixed slot exactly once",
          "[unit][supnorm][disc][certified][general][openmp][tasks]") {
	constexpr auto count = std::size_t{64};
	auto visits = std::array<std::atomic_uint, count>{};
	auto values = std::array<std::size_t, count>{};
	auto body = [&](std::size_t index) noexcept {
		visits[index].fetch_add(1U, std::memory_order_relaxed);
		values[index] = (index * index) + 3U;
	};

	auto blocks = [&](std::size_t begin, std::size_t end) noexcept {
		for (auto index = begin; index < end; ++index) {
			body(index);
		}
	};
	task_runtime::for_each_block(count, 1, blocks);

	for (auto index = std::size_t{}; index < count; ++index) {
		CHECK(visits[index].load(std::memory_order_relaxed) == 1U);
		CHECK(values[index] == (index * index) + 3U);
	}
#ifdef _OPENMP
	CHECK(task_runtime::uses_openmp());

	auto nested_visits = std::array<std::atomic_uint, count>{};
	auto nested_values = std::array<std::size_t, count>{};
	auto nested_body = [&](std::size_t index) noexcept {
		nested_visits[index].fetch_add(1U, std::memory_order_relaxed);
		nested_values[index] = index + 11U;
	};
#pragma omp parallel default(none) shared(nested_body)
	{
#pragma omp single
		{
			auto nested_blocks = [&](std::size_t begin, std::size_t end) noexcept {
				for (auto index = begin; index < end; ++index) {
					nested_body(index);
				}
			};
			task_runtime::for_each_block(count, 1, nested_blocks);
		}
	}
	for (auto index = std::size_t{}; index < count; ++index) {
		CHECK(nested_visits[index].load(std::memory_order_relaxed) == 1U);
		CHECK(nested_values[index] == index + 11U);
	}
#else
	CHECK_FALSE(task_runtime::uses_openmp());
#endif
}

TEST_CASE(
		"Indexed result batches select the lowest failure and clean successes",
		"[unit][supnorm][disc][certified][openmp][tasks][failure]") {
	constexpr auto count = std::size_t{32};
	auto visits = std::array<std::atomic_uint, count>{};
	auto live = std::atomic_int{};
	{
		auto evaluate = [&](std::size_t index) noexcept
				-> std::expected<TrackedResult, polynomial::SupNormFailure> {
			visits[index].fetch_add(1U, std::memory_order_relaxed);
			if (index == 3) {
				return std::unexpected(
						polynomial::SupNormFailure::OutwardArithmeticFailure);
			}
			if (index == 17) {
				return std::unexpected(polynomial::SupNormFailure::AllocationFailure);
			}
			return TrackedResult{live, index};
		};
		auto batch =
				indexed_engine::ResultBatch<TrackedResult,
		                                polynomial::SupNormFailure>::run(count,
		                                                                 evaluate);
		REQUIRE(batch.has_value());
		REQUIRE(batch->first_failure().has_value());
		CHECK(*batch->first_failure() ==
		      polynomial::SupNormFailure::OutwardArithmeticFailure);
		CHECK(live.load(std::memory_order_relaxed) == static_cast<int>(count - 2));
		for (auto index = std::size_t{}; index < count; ++index) {
			CHECK(visits[index].load(std::memory_order_relaxed) == 1U);
		}
	}
	CHECK(live.load(std::memory_order_relaxed) == 0);
}

TEST_CASE("General disc-norm reports are invariant across OpenMP thread counts",
          "[unit][supnorm][disc][certified][general][openmp][determinism]") {
	auto const serial = certify_with_threads(1);
	auto const parallel = certify_with_threads(4);
	CHECK(report_test::same_report(serial, parallel));
}

TEST_CASE(
		"Centered Threshold direct batches are invariant across thread counts",
		"[unit][supnorm][disc][certified][centered][threshold][openmp]"
		"[determinism]") {
	auto const serial = certify_centered_with_threads(1);
	auto const parallel = certify_centered_with_threads(4);
	CHECK(serial.tail().policy() == polynomial::CoefficientTailPolicy::Threshold);
	CHECK(serial.tail().discarded_l1_upper_bound() > 0.0);
	CHECK(serial.work().arc_refinements() == 14);
	CHECK(report_test::same_report(serial, parallel));
}
