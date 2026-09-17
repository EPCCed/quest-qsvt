#pragma once

#if (defined(QSP_DISC_NORM_ADAPTIVE_PLANNING_KERNEL_TESTS) + \
     defined(QSP_DISC_NORM_ADAPTIVE_COMMIT_RESOURCE_TESTS) +  \
     defined(QSP_DISC_NORM_ADAPTIVE_DYADIC_REFINEMENT_TESTS)) != 1
#error "Select exactly one adaptive disc-norm test group"
#endif

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include <boost/math/constants/constants.hpp>
#include <boost/multiprecision/cpp_dec_float.hpp>
#include <Eigen/Core>

#include "disc_norm_adaptive.hpp"
#include "disc_norm_report_test_utils.hpp"
#include "disc_norm_spectral.hpp"
#include "polynomial.hpp"
#include "polynomial/disc_norm.hpp"

namespace polynomial = qsp_tools::polynomial;
namespace adaptive = qsp_tools::polynomial::detail::adaptive;
namespace report_test = qsp_tools::test::disc_norm_report;
namespace spectral = qsp_tools::polynomial::detail::spectral;

namespace {
using Real = double;
using Complex = std::complex<Real>;
using High = boost::multiprecision::cpp_dec_float_100;
using Interval = quest_qsvt::intervals::interval<Real>;

#if defined(QSP_DISC_NORM_ADAPTIVE_PLANNING_KERNEL_TESTS)
template <typename Origin>
concept OriginAwareTransition = requires(Origin origin) {
	adaptive::select_transition(std::size_t{2}, std::size_t{8}, std::size_t{7},
	                            adaptive::UpperEvidenceSource::Taylor, origin);
};
#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_COMMIT_RESOURCE_TESTS)
template <typename Certificate>
concept RawCommittedCertificateFactory =
		requires(adaptive::AdaptiveLedgerSnapshot snapshot) {
			Certificate::committed_transition(
					adaptive::AdaptiveTransitionAction::DirectBatch, snapshot, snapshot);
		};

static_assert(
		!RawCommittedCertificateFactory<adaptive::AdaptiveEvidenceCertificate>);
#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_DYADIC_REFINEMENT_TESTS)
struct HighComplex {
	High real{};
	High imaginary{};
};

auto operator+(HighComplex const& left, HighComplex const& right)
		-> HighComplex {
	return {left.real + right.real, left.imaginary + right.imaginary};
}

auto operator*(HighComplex const& left, HighComplex const& right)
		-> HighComplex {
	return {(left.real * right.real) - (left.imaginary * right.imaginary),
	        (left.real * right.imaginary) + (left.imaginary * right.real)};
}
#endif

template <typename Value, typename Error>
auto require_value(std::expected<Value, Error> result) -> Value {
	auto const error_code = result ? -1 : static_cast<int>(result.error());
	INFO("unexpected error code: " << error_code);
	REQUIRE(result.has_value());
	return std::move(*result);
}

auto make_config(polynomial::SupNormOptions<Real> options)
		-> polynomial::SupNormConfig<Real> {
	return require_value(polynomial::SupNormConfig<Real>::create(options));
}

template <polynomial::Basis B>
auto certify(polynomial::Polynomial<Complex, B> const& value,
             polynomial::SupNormConfig<Real> const& config)
		-> std::expected<polynomial::SupNormEnclosure<Real>,
                     polynomial::SupNormFailure> {
	return polynomial::make_certified_disc_norm_input(value, Complex{}, Real{1})
	    .and_then([&](auto input) {
				return polynomial::certify_sup_norm_on_disc(std::move(input), config);
			});
}

#if defined(QSP_DISC_NORM_ADAPTIVE_COMMIT_RESOURCE_TESTS) || \
		defined(QSP_DISC_NORM_ADAPTIVE_DYADIC_REFINEMENT_TESTS)
auto gaussian_kernel() -> polynomial::Monomial<Complex> {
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
	return polynomial::Monomial<Complex>{std::move(coefficients)};
}
#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_COMMIT_RESOURCE_TESTS) || \
		defined(QSP_DISC_NORM_ADAPTIVE_DYADIC_REFINEMENT_TESTS)
auto exact_gaussian_norm() -> High {
	return (pow(High{8}, 17) - pow(High{5}, 17)) / (High{3} * pow(High{8}, 16));
}
#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_DYADIC_REFINEMENT_TESTS)
auto unique_grid_peak() -> polynomial::Monomial<Complex> {
	Eigen::VectorX<Complex> coefficients =
			Eigen::VectorX<Complex>::Constant(65, Complex{1.0, 0.0});
	return polynomial::Monomial<Complex>{std::move(coefficients)};
}
#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_COMMIT_RESOURCE_TESTS)
auto test_arc(adaptive::DyadicCell cell, Real sample_lower)
		-> adaptive::Arc<Real> {
	auto const zero = polynomial::ComplexRectangle<Real>{Interval::point(0.0),
	                                                     Interval::point(0.0)};
	return adaptive::Arc<Real>{cell,
	                           zero,
	                           zero,
	                           Interval::point(sample_lower + 1.0),
	                           sample_lower,
	                           sample_lower,
	                           adaptive::UpperEvidenceSource::Taylor};
}
#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_DYADIC_REFINEMENT_TESTS)
auto independent_stored_sample(polynomial::Monomial<Complex> const& value,
                               High theta) -> High {
	auto const point = HighComplex{cos(theta), sin(theta)};
	auto power = HighComplex{High{1}, High{}};
	auto sum = HighComplex{};
	for (auto const coefficient : value.coeffs_dense()) {
		sum =
				sum +
				HighComplex{High{coefficient.real()}, High{coefficient.imag()}} * power;
		power = power * point;
	}
	return sqrt((sum.real * sum.real) + (sum.imaginary * sum.imaginary));
}

auto independent_dyadic_sample(polynomial::Monomial<Complex> const& value,
                               polynomial::DyadicAngleProvenance angle)
		-> High {
	auto const theta =
			(High{2} * boost::math::constants::pi<High>() * High{angle.numerator()}) /
			pow(High{2}, angle.denominator_power());
	return independent_stored_sample(value, theta);
}

auto independent_uniform_grid_max(polynomial::Monomial<Complex> const& value,
                                  std::size_t grid_size) -> High {
	auto best = High{};
	for (auto index = std::size_t{}; index < grid_size; ++index) {
		auto const theta =
				(High{2} * boost::math::constants::pi<High>() * High{index}) /
				High{grid_size};
		best = std::max(best, independent_stored_sample(value, theta));
	}
	return best;
}
#endif

}  // namespace

#if defined(QSP_DISC_NORM_ADAPTIVE_PLANNING_KERNEL_TESTS)
TEST_CASE(
		"B2 uses signed exponents, handles extremes, and rejects floating overflow",
		"[unit][supnorm][disc][adaptive][b2]") {
	auto const coefficients =
			std::array{Complex{3.0, 4.0}, Complex{}, Complex{0.0, 2.0}};
	auto b2 = adaptive::second_derivative_bound<Real>(coefficients, -2);
	REQUIRE(b2.has_value());
	CHECK(b2->contains(20.0));

	auto const one = std::array{Complex{1.0, 0.0}};
	for (auto exponent : {std::numeric_limits<std::int64_t>::min(),
	                      std::numeric_limits<std::int64_t>::max()}) {
		auto extreme = adaptive::second_derivative_bound<Real>(one, exponent);
		REQUIRE(extreme.has_value());
		auto const magnitude =
				exponent < 0 ? High{std::numeric_limits<std::uint64_t>::max() / 2} + 1
										 : High{std::numeric_limits<std::int64_t>::max()};
		auto const reference = magnitude * magnitude;
		CHECK(High{extreme->lower_unchecked()} <= reference);
		CHECK(reference <= High{extreme->upper_unchecked()});

		auto const zero = std::array{Complex{}};
		auto zero_extreme = adaptive::second_derivative_bound<Real>(zero, exponent);
		REQUIRE(zero_extreme.has_value());
		CHECK(zero_extreme->contains(0.0));
	}

	auto const huge = std::array{Complex{std::numeric_limits<Real>::max(), 0.0}};
	auto skipped = adaptive::second_derivative_bound<Real>(huge, 0);
	REQUIRE(skipped.has_value());
	CHECK(skipped->contains(0.0));
	auto overflow = adaptive::second_derivative_bound<Real>(huge, 2);
	REQUIRE_FALSE(overflow.has_value());
	CHECK(overflow.error() == adaptive::Failure::OutwardArithmeticFailure);
}

TEST_CASE("Taylor arc evidence uses convex endpoint magnitudes plus remainder",
          "[unit][supnorm][disc][adaptive][taylor]") {
	auto const p = polynomial::ComplexRectangle<Real>{Interval::point(1.0),
	                                                  Interval::point(0.0)};
	auto const d1 = polynomial::ComplexRectangle<Real>{Interval::point(0.0),
	                                                   Interval::point(1.0)};
	auto bound = adaptive::taylor_arc_upper(p, d1, Interval::point(2.0),
	                                        Interval::point(0.5));
	REQUIRE(bound.has_value());
	auto const reference = sqrt(High{1.25}) + High{0.25};
	CHECK(High{bound->lower_unchecked()} <= reference);
	CHECK(reference <= High{bound->upper_unchecked()});
	CHECK(bound->upper_unchecked() < 1.5);
}

TEST_CASE("Bernstein evidence uses phase-normalized support span",
          "[unit][supnorm][disc][adaptive][bernstein]") {
	auto pi = spectral::rigorous_pi<Real>();
	REQUIRE(pi.has_value());
	auto const reference =
			High{1} / (High{1} - (boost::math::constants::pi<High>() / High{16}));
	auto first_upper = Real{};
	for (auto const [first, last] :
	     std::array{std::pair<std::int64_t, std::int64_t>{0, 1},
	                std::pair<std::int64_t, std::int64_t>{1000, 1001},
	                std::pair<std::int64_t, std::int64_t>{-1000, -999}}) {
		auto bound = adaptive::bernstein_global_upper(Interval::point(1.0), first,
		                                              last, 16, *pi);
		REQUIRE(bound.has_value());
		REQUIRE(bound->has_value());
		CHECK(High{(*bound)->lower_unchecked()} <= reference);
		CHECK(reference <= High{(*bound)->upper_unchecked()});
		if (first == 0) {
			first_upper = (*bound)->upper_unchecked();
		} else {
			CHECK((*bound)->upper_unchecked() == first_upper);
		}
	}
}

TEST_CASE("Discarded tail is subtracted from retained sample witnesses",
          "[unit][supnorm][disc][adaptive][tail][lower]") {
	auto corrected =
			adaptive::tail_corrected_sample_lower(Interval::point(1.0), 0.25);
	REQUIRE(corrected.has_value());
	CHECK(*corrected == 0.75);
	auto cancelled =
			adaptive::tail_corrected_sample_lower(Interval::point(1.0), 2.0);
	REQUIRE(cancelled.has_value());
	CHECK(*cancelled == 0.0);
}

TEST_CASE("Direct-versus-rebuild routing uses checked aggregate work",
          "[unit][supnorm][disc][adaptive][routing]") {
	auto direct = adaptive::select_transition(8106, 32768, 35);
	auto rebuild = adaptive::select_transition(8106, 32768, 36);
	REQUIRE(direct.has_value());
	REQUIRE(rebuild.has_value());
	CHECK(direct->direct_work_units() == 35 * 4 * 8106);
	CHECK(direct->rebuild_work_units() == 8106 + (65536 * 16) + 32768 + 65536);
	CHECK(direct->kind() == adaptive::TransitionKind::DirectSplit);
	CHECK(rebuild->direct_work_units() == 36 * 4 * 8106);
	CHECK(rebuild->rebuild_work_units() == direct->rebuild_work_units());
	CHECK(rebuild->kind() == adaptive::TransitionKind::UniformRebuild);

	auto tie = adaptive::select_transition(2, 2, 2);
	REQUIRE(tie.has_value());
	CHECK(tie->direct_work_units() == 16);
	CHECK(tie->rebuild_work_units() == 16);
	CHECK(tie->kind() == adaptive::TransitionKind::UniformRebuild);

	auto bernstein_forced = adaptive::select_transition(
			8106, 32768, 35, adaptive::UpperEvidenceSource::Bernstein);
	auto tied_upper_forced = adaptive::select_transition(
			8106, 32768, 35, adaptive::UpperEvidenceSource::TaylorBernsteinTie);
	REQUIRE(bernstein_forced.has_value());
	REQUIRE(tied_upper_forced.has_value());
	CHECK(bernstein_forced->direct_work_units() == direct->direct_work_units());
	CHECK(bernstein_forced->kind() == adaptive::TransitionKind::UniformRebuild);
	CHECK(tied_upper_forced->kind() == adaptive::TransitionKind::UniformRebuild);

	auto overflow = adaptive::select_transition(
			std::numeric_limits<std::size_t>::max(), 32768, 36);
	REQUIRE_FALSE(overflow.has_value());
	CHECK(overflow.error() == adaptive::Failure::ResourceOverflow);
}

TEST_CASE("Direct routing includes nonzero support-origin exponentiation",
          "[unit][supnorm][disc][adaptive][routing][origin][red]") {
	CHECK(OriginAwareTransition<std::int64_t>);
	auto verify_origin_route = []<typename Origin>() {
		if constexpr (OriginAwareTransition<Origin>) {
			auto unshifted = adaptive::select_transition(
					2, 8, 7, adaptive::UpperEvidenceSource::Taylor, Origin{0});
			auto shifted = adaptive::select_transition(
					2, 8, 7, adaptive::UpperEvidenceSource::Taylor, Origin{3});
			REQUIRE(unshifted.has_value());
			REQUIRE(shifted.has_value());
			CHECK(unshifted->direct_work_units() == 56);
			CHECK(unshifted->rebuild_work_units() == 90);
			CHECK(unshifted->kind() == adaptive::TransitionKind::DirectSplit);
			// z^3 uses three binary-power rectangle multiplications per child.
			CHECK(shifted->direct_work_units() == 98);
			CHECK(shifted->rebuild_work_units() == 90);
			CHECK(shifted->kind() == adaptive::TransitionKind::UniformRebuild);
		}
	};
	verify_origin_route.template operator()<std::int64_t>();
}

#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_COMMIT_RESOURCE_TESTS)
TEST_CASE(
		"Child evaluation is staged atomically in deterministic left-right order",
		"[unit][supnorm][disc][adaptive][atomic][children]") {
	using Committed = adaptive::CommittedCover<adaptive::DyadicCell>;
	using Pending = adaptive::PendingTransition<adaptive::DyadicCell>;
	using ProductionCommitted = adaptive::CommittedCover<adaptive::Arc<Real>>;
	using ProductionPending = adaptive::PendingTransition<adaptive::Arc<Real>>;
	static_assert(!std::is_copy_constructible_v<Committed>);
	static_assert(std::is_nothrow_move_constructible_v<Committed>);
	static_assert(!std::is_copy_constructible_v<Pending>);
	static_assert(std::is_nothrow_move_constructible_v<Pending>);
	static_assert(noexcept(
			adaptive::commit_transition(std::declval<ProductionCommitted&>(),
	                                std::declval<ProductionPending&&>())));

	auto cells = require_value(adaptive::initial_dyadic_cells(16));
	auto const parent = cells[3];
	auto old_cover =
			std::vector<adaptive::DyadicCell>{cells.begin(), cells.end()};
	auto old_heap_order = std::vector<std::size_t>(16);
	std::iota(old_heap_order.begin(), old_heap_order.end(), 0);
	auto evidence = require_value(
			adaptive::make_initial_evidence<Real>(2, 16, 2 * sizeof(Complex)));
	auto committed = require_value(Committed::create(
			std::move(old_cover), std::move(old_heap_order),
			std::optional<std::size_t>{3}, evidence.ledger_snapshot()));
	auto const cover_before = std::vector<adaptive::DyadicCell>{
			committed.cover().begin(), committed.cover().end()};
	auto const heap_before = std::vector<std::size_t>{
			committed.heap_order().begin(), committed.heap_order().end()};
	auto const witness_before = committed.witness_index();
	auto const ledger_before = committed.ledger_snapshot();
	auto calls = std::size_t{};
	auto staged = adaptive::stage_children<adaptive::DyadicCell>(
			committed, parent, std::array<std::uint64_t, 2>{50, 51},
			[&](adaptive::DyadicCell const& child, std::size_t ordinal)
					-> std::expected<adaptive::DyadicCell, adaptive::Failure> {
				CHECK(ordinal == calls);
				CHECK(child.lineage() == 50 + ordinal);
				++calls;
				if (ordinal == 1) {
					return std::unexpected(adaptive::Failure::OutwardArithmeticFailure);
				}
				return child;
			});
	REQUIRE_FALSE(staged.has_value());
	CHECK(staged.error() == adaptive::Failure::OutwardArithmeticFailure);
	CHECK(calls == 2);
	CHECK(parent == cells[3]);
	CHECK(std::ranges::equal(committed.cover(), cover_before));
	CHECK(std::ranges::equal(committed.heap_order(), heap_before));
	CHECK(committed.witness_index() == witness_before);
	CHECK(committed.ledger_snapshot() == ledger_before);
}

TEST_CASE(
		"Successful child commit preserves unrelated cover state and its witness",
		"[unit][supnorm][disc][adaptive][atomic][children][commit]") {
	auto cells = require_value(adaptive::initial_dyadic_cells(4));
	auto cover = std::vector<adaptive::Arc<Real>>{};
	cover.reserve(cells.size());
	for (auto index = std::size_t{}; index < cells.size(); ++index) {
		cover.emplace_back(test_arc(cells[index], static_cast<Real>(index + 1)));
	}
	auto const witnessed_cell = cover[3].cell;
	auto heap = std::vector<std::size_t>{2, 0, 3, 1};
	auto evidence = require_value(
			adaptive::make_initial_evidence<Real>(2, 4, 2 * sizeof(Complex)));
	auto const snapshot_before = evidence.ledger_snapshot();
	auto committed =
			require_value(adaptive::CommittedCover<adaptive::Arc<Real>>::create(
					std::move(cover), std::move(heap), std::optional<std::size_t>{3},
					snapshot_before));

	auto staged = adaptive::stage_children<adaptive::Arc<Real>>(
			committed, cells[1], std::array<std::uint64_t, 2>{40, 41},
			[](adaptive::DyadicCell const& child, std::size_t ordinal)
					-> std::expected<adaptive::Arc<Real>, adaptive::Failure> {
				return test_arc(child, 10.0 + static_cast<Real>(ordinal));
			});
	REQUIRE(staged.has_value());
	adaptive::commit_transition(committed, std::move(*staged));

	REQUIRE(committed.cover().size() == 5);
	auto const contains_cell = [&](adaptive::DyadicCell const& expected) {
		return std::ranges::count_if(committed.cover(), [&](auto const& arc) {
						 return arc.cell == expected;
					 }) == 1;
	};
	CHECK(contains_cell(cells[0]));
	CHECK_FALSE(contains_cell(cells[1]));
	CHECK(contains_cell(cells[2]));
	CHECK(contains_cell(cells[3]));
	auto children = require_value(adaptive::split_dyadic_cell(
			cells[1], std::array<std::uint64_t, 2>{40, 41}));
	CHECK(contains_cell(children[0]));
	CHECK(contains_cell(children[1]));

	REQUIRE(committed.heap_order().size() == committed.cover().size());
	auto sorted_heap = std::vector<std::size_t>{committed.heap_order().begin(),
	                                            committed.heap_order().end()};
	std::ranges::sort(sorted_heap);
	CHECK(sorted_heap == std::vector<std::size_t>{0, 1, 2, 3, 4});
	REQUIRE(committed.witness_index());
	CHECK(committed.cover()[*committed.witness_index()].cell == witnessed_cell);
	auto const& snapshot_after = committed.ledger_snapshot();
	CHECK(snapshot_after.retained_coefficient_count ==
	      snapshot_before.retained_coefficient_count);
	CHECK(snapshot_after.current_live_arcs == committed.cover().size());
	CHECK(snapshot_after.work.current_live_arcs == committed.cover().size());
	CHECK(snapshot_after.work.initial_grid_size ==
	      snapshot_before.work.initial_grid_size);
}

TEST_CASE("Uniform rebuild results remain staged until every slot succeeds",
          "[unit][supnorm][disc][adaptive][atomic][rebuild][injected]") {
	auto old_cover = std::vector<int>(16);
	auto old_heap_order = std::vector<std::size_t>(16);
	std::iota(old_cover.begin(), old_cover.end(), 20);
	std::iota(old_heap_order.begin(), old_heap_order.end(), 0);
	auto evidence = require_value(
			adaptive::make_initial_evidence<Real>(2, 16, 2 * sizeof(Complex)));
	auto committed = require_value(adaptive::CommittedCover<int>::create(
			std::move(old_cover), std::move(old_heap_order),
			std::optional<std::size_t>{5}, evidence.ledger_snapshot()));
	auto const cover_before =
			std::vector<int>{committed.cover().begin(), committed.cover().end()};
	auto const heap_before = std::vector<std::size_t>{
			committed.heap_order().begin(), committed.heap_order().end()};
	auto const witness_before = committed.witness_index();
	auto const ledger_before = committed.ledger_snapshot();
	auto calls = std::size_t{};
	auto staged = adaptive::stage_uniform_rebuild<int>(
			committed, 32,
			[&](std::size_t index) -> std::expected<int, adaptive::Failure> {
				CHECK(index == calls);
				++calls;
				if (index == 2) {
					return std::unexpected(adaptive::Failure::OutwardArithmeticFailure);
				}
				return static_cast<int>(index);
			});
	REQUIRE_FALSE(staged.has_value());
	CHECK(staged.error() == adaptive::Failure::OutwardArithmeticFailure);
	CHECK(calls == 3);
	CHECK(std::ranges::equal(committed.cover(), cover_before));
	CHECK(std::ranges::equal(committed.heap_order(), heap_before));
	CHECK(committed.witness_index() == witness_before);
	CHECK(committed.ledger_snapshot() == ledger_before);
}

TEST_CASE("Checked memory timeline locks initial direct and rebuild lifetimes",
          "[unit][supnorm][disc][adaptive][memory][timeline]") {
	auto initial = adaptive::initial_memory_timeline<Real>(81, 512);
	REQUIRE(initial.has_value());
	auto const rectangle_bytes = sizeof(polynomial::ComplexRectangle<Real>);
	auto const arc_bytes = sizeof(adaptive::Arc<Real>);
	auto const id_bytes = sizeof(std::size_t);
	auto const persistent_bytes = 81 * rectangle_bytes;
	auto const fft_phase_bytes =
			persistent_bytes + (2 * 512 * rectangle_bytes) + (256 * rectangle_bytes);
	auto const cover_phase_bytes = persistent_bytes +
	                               (2 * 512 * rectangle_bytes) +
	                               (512 * (arc_bytes + id_bytes));
	auto const expected_initial = std::max(fft_phase_bytes, cover_phase_bytes);
	CHECK(initial->historical_peak_bytes() == expected_initial);
	CHECK(initial->current_live_arcs() == 512);

	auto direct = adaptive::project_direct_memory(*initial, 1);
	REQUIRE(direct.has_value());
	auto const cover_entry_bytes = arc_bytes + id_bytes;
	auto const pending_bytes = 2 * sizeof(adaptive::DirectTaskResult<Real>);
	auto const transition_index_bytes = sizeof(std::size_t);
	auto const grown_capacity = std::size_t{768};
	auto const expected_direct =
			std::max(expected_initial, persistent_bytes + (512 * cover_entry_bytes) +
	                                   (grown_capacity * cover_entry_bytes) +
	                                   pending_bytes + transition_index_bytes);
	CHECK(direct->staged_live_arcs() == 514);
	CHECK(direct->committed_live_arcs() == 513);
	CHECK(direct->grows_storage());
	CHECK(direct->pool_capacity() == grown_capacity);
	CHECK(direct->heap_capacity() == grown_capacity);
	CHECK(direct->pool_bytes() == grown_capacity * arc_bytes);
	CHECK(direct->heap_bytes() == grown_capacity * id_bytes);
	CHECK(direct->pending_child_bytes() == pending_bytes);
	CHECK(direct->transition_index_bytes() == transition_index_bytes);
	CHECK(direct->required_peak_bytes() == expected_direct);
	CHECK(direct->admitted_by(direct->required_peak_bytes()));
	REQUIRE(direct->required_peak_bytes() > 0);
	CHECK_FALSE(direct->admitted_by(direct->required_peak_bytes() - 1));

	auto committed = adaptive::commit_direct_memory(*initial, *direct);
	REQUIRE(committed.has_value());
	CHECK(committed->current_live_arcs() == 513);
	CHECK(committed->arc_pool_capacity() == grown_capacity);
	CHECK(committed->heap_capacity() == grown_capacity);
	CHECK(committed->historical_peak_bytes() == expected_direct);
	auto no_growth = adaptive::project_direct_memory(*committed, 1);
	REQUIRE(no_growth.has_value());
	CHECK_FALSE(no_growth->grows_storage());
	CHECK(no_growth->pool_capacity() == grown_capacity);
	CHECK(no_growth->heap_capacity() == grown_capacity);
	CHECK(no_growth->required_peak_bytes() == expected_direct);
	auto rebuild = adaptive::project_uniform_rebuild_memory(*committed, 1024);
	REQUIRE(rebuild.has_value());
	auto const retained_cover_bytes = grown_capacity * cover_entry_bytes;
	auto const rebuild_fft_phase = (2 * persistent_bytes) + retained_cover_bytes +
	                               (2 * 1024 * rectangle_bytes) +
	                               (512 * rectangle_bytes);
	auto const rebuild_cover_phase =
			(2 * persistent_bytes) + retained_cover_bytes +
			(2 * 1024 * rectangle_bytes) + (1024 * cover_entry_bytes);
	auto const expected_rebuild =
			std::max({expected_direct, rebuild_fft_phase, rebuild_cover_phase});
	CHECK(rebuild->staged_live_arcs() == 1537);
	CHECK(rebuild->committed_live_arcs() == 1024);
	CHECK(rebuild->required_peak_bytes() == expected_rebuild);
	CHECK(rebuild->admitted_by(rebuild->required_peak_bytes()));
	CHECK_FALSE(rebuild->admitted_by(rebuild->required_peak_bytes() - 1));
	auto rebuilt = adaptive::commit_uniform_rebuild_memory(*committed, *rebuild);
	REQUIRE(rebuilt.has_value());
	CHECK(rebuilt->current_live_arcs() == 1024);
	CHECK(rebuilt->historical_peak_bytes() == expected_rebuild);
}

#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_PLANNING_KERNEL_TESTS)
TEST_CASE("Centered Threshold seals retained slots before adaptive evaluation",
          "[unit][supnorm][disc][adaptive][threshold][materialization]") {
	constexpr auto threshold = Real{1} / Real{64};
	Eigen::VectorX<Complex> coefficients = Eigen::VectorX<Complex>::Zero(17);
	coefficients[0] = Complex{1.0, 0.0};
	coefficients[1] = Complex{threshold, 0.0};      // equality is discarded
	coefficients[8] = Complex{threshold / 2, 0.0};  // internal nonzero tail
	coefficients[16] = Complex{1.0, 0.0};
	auto const value = polynomial::Monomial<Complex>{std::move(coefficients)};
	auto const config =
			make_config({.absolute_tolerance = 1.0e-12,
	                 .relative_tolerance = 0.0,
	                 .tail_policy = polynomial::CoefficientTailPolicy::Threshold,
	                 .coefficient_threshold = threshold,
	                 .maximum_grid_size = 128,
	                 .maximum_arc_count = 256,
	                 .maximum_refinements = 0,
	                 .maximum_adaptive_work = 20'000'000,
	                 .maximum_workspace_bytes = 64U << 20U});
	auto report = require_value(certify(value, config));

	REQUIRE(report.support().retained_nonzero_support());
	CHECK(report.support().retained_nonzero_support()->first_exponent() == 0);
	CHECK(report.support().retained_nonzero_support()->last_exponent() == 16);
	CHECK(report.support().retained_nonzero_support()->nonzero_count() == 2);
	CHECK(report.tail().discarded_coefficient_count() == 15);
	CHECK(report.tail().discarded_l1_upper_bound() >= (3 * threshold) / 2);
	CHECK(report.tail().disc_weighted_upper_bound() ==
	      report.tail().discarded_l1_upper_bound());
	CHECK(report.work().initial_grid_size() == 128);
	CHECK(report.memory().prepared_coefficient_bytes() ==
	      17 * sizeof(polynomial::ComplexRectangle<Real>));
	// The retained working polynomial contributes at most two, and the separate
	// tail is added once. Raw internal coefficients must not enter the FFT too.
	CHECK(report.upper_bound() <=
	      Real{2} + report.tail().disc_weighted_upper_bound());
	// The full-source theta-zero witness remains independent of trimming.
	auto const full_source_at_one = Real{2} + ((3 * threshold) / 2);
	CHECK(report.lower_bound() >= std::nextafter(full_source_at_one, Real{}));
	CHECK(report.lower_bound() <= full_source_at_one);
}

TEST_CASE("Centered Threshold handles all-retained and all-discarded spans",
          "[unit][supnorm][disc][adaptive][threshold][classification]") {
	constexpr auto threshold = Real{1} / Real{64};
	auto options = polynomial::SupNormOptions<Real>{
			.absolute_tolerance = 1.0e-12,
			.relative_tolerance = 0.0,
			.tail_policy = polynomial::CoefficientTailPolicy::Threshold,
			.coefficient_threshold = threshold,
			.maximum_grid_size = 128,
			.maximum_arc_count = 256,
			.maximum_refinements = 0,
			.maximum_adaptive_work = 20'000'000,
			.maximum_workspace_bytes = 64U << 20U};
	auto const config = make_config(options);

	SECTION("all allocated coefficients retained") {
		Eigen::VectorX<Complex> coefficients =
				Eigen::VectorX<Complex>::Constant(17, Complex{threshold * 2, 0.0});
		auto report = require_value(certify(
				polynomial::Monomial<Complex>{std::move(coefficients)}, config));
		REQUIRE(report.support().retained_nonzero_support());
		CHECK(report.support().retained_nonzero_support()->nonzero_count() == 17);
		CHECK(report.tail().discarded_coefficient_count() == 0);
		CHECK(report.tail().disc_weighted_upper_bound() == 0.0);
		CHECK(report.work().initial_grid_size() == 128);
	}

	SECTION("all allocated coefficients discarded") {
		Eigen::VectorX<Complex> coefficients =
				Eigen::VectorX<Complex>::Constant(17, Complex{threshold / 2, 0.0});
		auto report = require_value(certify(
				polynomial::Monomial<Complex>{std::move(coefficients)}, config));
		CHECK_FALSE(report.support().retained_nonzero_support());
		CHECK(report.tail().discarded_coefficient_count() == 17);
		CHECK(report.upper_bound() <= report.tail().disc_weighted_upper_bound());
		CHECK(report.lower_bound() <= report.upper_bound());
	}
}

#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_COMMIT_RESOURCE_TESTS)
TEST_CASE("Centered direct result slots bind exact workspace admission",
          "[unit][supnorm][disc][adaptive][memory][direct][boundary]") {
	auto const value = gaussian_kernel();
	constexpr auto parent_count = std::size_t{14};
	auto timeline =
			require_value(adaptive::initial_memory_timeline<Real>(81, 512));
	auto projection =
			require_value(adaptive::project_direct_memory(timeline, parent_count));
	REQUIRE(projection.required_peak_bytes() > 0);

	auto const below = make_config(
			{.absolute_tolerance = 0.0,
	     .relative_tolerance = 0.0,
	     .maximum_grid_size = 512,
	     .maximum_arc_count = 1024,
	     .maximum_refinements = parent_count,
	     .maximum_adaptive_work = 20'000'000,
	     .maximum_workspace_bytes = projection.required_peak_bytes() - 1});
	auto rejected = require_value(certify(value, below));
	CHECK(rejected.termination() == polynomial::SupNormTermination::MemoryLimit);
	REQUIRE(rejected.resource_evidence());
	CHECK(rejected.resource_evidence()->kind() ==
	      polynomial::SupNormResourceKind::WorkspacePeakBytes);
	CHECK(rejected.work().arc_refinements() == 0);

	auto const exact = make_config(
			{.absolute_tolerance = 0.0,
	     .relative_tolerance = 0.0,
	     .maximum_grid_size = 512,
	     .maximum_arc_count = 1024,
	     .maximum_refinements = parent_count,
	     .maximum_adaptive_work = 20'000'000,
	     .maximum_workspace_bytes = projection.required_peak_bytes()});
	auto admitted = require_value(certify(value, exact));
	CHECK(admitted.work().arc_refinements() == parent_count);
	CHECK(admitted.memory().logical_workspace_peak_bytes() ==
	      projection.required_peak_bytes());
}

TEST_CASE("Exact initial action caps return sealed partial reports",
          "[unit][supnorm][disc][adaptive][resources][initial][red]") {
	auto const value = polynomial::Monomial<Complex>{
			std::initializer_list<Complex>{Complex{1.0, 0.0}, Complex{-1.0, 0.0}}};
	constexpr auto retained = std::size_t{2};
	constexpr auto grid = std::size_t{16};
	auto const rectangle_bytes = sizeof(polynomial::ComplexRectangle<Real>);
	auto const cover_entry_bytes =
			sizeof(adaptive::Arc<Real>) + sizeof(std::size_t);
	auto const fft_phase = (retained * rectangle_bytes) +
	                       (2 * grid * rectangle_bytes) +
	                       ((grid / 2) * rectangle_bytes);
	auto const cover_phase = (retained * rectangle_bytes) +
	                         (2 * grid * rectangle_bytes) +
	                         (grid * cover_entry_bytes);
	auto const exact_initial_peak = std::max(fft_phase, cover_phase);
	constexpr auto exact_initial_work =
			(2 * retained) + (grid * 4) + (grid / 2) + (3 * grid);
	static_assert(exact_initial_work == 124);
	auto const require_exact = [](auto const& requirement, std::size_t expected) {
		REQUIRE(requirement);
		CHECK(requirement->lower_bound() == expected);
		REQUIRE(requirement->upper_bound());
		CHECK(*requirement->upper_bound() == expected);
	};
	auto const require_exact_initial_plan = [&](auto const& report) {
		REQUIRE(report.resource_evidence());
		auto const& resource = *report.resource_evidence();
		require_exact(resource.workspace_peak_bytes_requirement(),
		              exact_initial_peak);
		require_exact(resource.live_arcs_requirement(), grid);
		require_exact(resource.grid_size_requirement(), grid);
		CHECK_FALSE(resource.refinement_count_requirement());
		require_exact(resource.adaptive_work_requirement(), exact_initial_work);
	};

	SECTION("midrange workspace cap") {
		REQUIRE(exact_initial_peak > retained * rectangle_bytes);
		auto const config =
				make_config({.maximum_grid_size = grid,
		                 .maximum_arc_count = grid,
		                 .maximum_refinements = 128,
		                 .maximum_adaptive_work = 1'000'000,
		                 .maximum_workspace_bytes = exact_initial_peak - 1});
		auto report = certify(value, config);
		REQUIRE(report.has_value());
		CHECK(report->termination() == polynomial::SupNormTermination::MemoryLimit);
		REQUIRE(report->resource_evidence());
		CHECK(report->resource_evidence()->kind() ==
		      polynomial::SupNormResourceKind::WorkspacePeakBytes);
		require_exact_initial_plan(*report);
	}

	SECTION("midrange live-arc cap") {
		auto const config = make_config(
				{.maximum_grid_size = grid,
		     .maximum_arc_count = grid - 1,
		     .maximum_refinements = 128,
		     .maximum_adaptive_work = 1'000'000,
		     .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()});
		auto report = certify(value, config);
		REQUIRE(report.has_value());
		CHECK(report->termination() == polynomial::SupNormTermination::MemoryLimit);
		REQUIRE(report->resource_evidence());
		CHECK(report->resource_evidence()->kind() ==
		      polynomial::SupNormResourceKind::LiveArcs);
		require_exact_initial_plan(*report);
	}

	SECTION("midrange grid cap") {
		auto const config = make_config(
				{.maximum_grid_size = grid - 1,
		     .maximum_arc_count = grid,
		     .maximum_refinements = 128,
		     .maximum_adaptive_work = 1'000'000,
		     .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()});
		auto report = certify(value, config);
		REQUIRE(report.has_value());
		CHECK(report->termination() == polynomial::SupNormTermination::GridLimit);
		REQUIRE(report->resource_evidence());
		CHECK(report->resource_evidence()->kind() ==
		      polynomial::SupNormResourceKind::GridSize);
		require_exact_initial_plan(*report);
	}

	SECTION("midrange adaptive-work cap") {
		auto const config = make_config(
				{.maximum_grid_size = grid,
		     .maximum_arc_count = grid,
		     .maximum_refinements = 128,
		     .maximum_adaptive_work = exact_initial_work - 1,
		     .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()});
		auto report = certify(value, config);
		REQUIRE(report.has_value());
		CHECK(report->termination() == polynomial::SupNormTermination::WorkLimit);
		REQUIRE(report->resource_evidence());
		CHECK(report->resource_evidence()->kind() ==
		      polynomial::SupNormResourceKind::AdaptiveWork);
		require_exact_initial_plan(*report);
	}

	SECTION("positive-support Laurent uses the exact initial plan") {
		auto const laurent = polynomial::Laurent<Complex>{
				std::initializer_list<Complex>{Complex{1.0, 0.0}, Complex{-1.0, 0.0}},
				1};
		auto const config =
				make_config({.maximum_grid_size = grid,
		                 .maximum_arc_count = grid,
		                 .maximum_refinements = 128,
		                 .maximum_adaptive_work = 1'000'000,
		                 .maximum_workspace_bytes = exact_initial_peak - 1});
		auto report = certify(laurent, config);
		REQUIRE(report.has_value());
		CHECK(report->termination() == polynomial::SupNormTermination::MemoryLimit);
		CHECK(report->support().source_basis() == polynomial::Basis::Laurent);
		REQUIRE(report->support().retained_nonzero_support());
		CHECK(report->support().retained_nonzero_support()->first_exponent() == 1);
		REQUIRE(report->resource_evidence());
		CHECK(report->resource_evidence()->kind() ==
		      polynomial::SupNormResourceKind::WorkspacePeakBytes);
		require_exact_initial_plan(*report);
	}
}

TEST_CASE("Positive Laurent origin is charged in rejected direct evidence",
          "[unit][supnorm][disc][adaptive][origin][work][gate][red]") {
	auto const value = polynomial::Laurent<Complex>{
			std::initializer_list<Complex>{Complex{1.0, 0.0}, Complex{1.0, 0.5}}, 1};
	auto const config = make_config(
			{.absolute_tolerance = 0.0,
	     .relative_tolerance = 0.0,
	     .maximum_grid_size = 16,
	     .maximum_arc_count = 16,
	     .maximum_refinements = 0,
	     .maximum_adaptive_work = 1'000'000,
	     .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()});
	auto report = certify(value, config);
	REQUIRE(report.has_value());
	REQUIRE(report->resource_evidence());
	REQUIRE(report->resource_evidence()->refinement_count_requirement());
	CHECK_FALSE(report->resource_evidence()->grid_size_requirement());
	auto const batch_size = report->resource_evidence()
	                            ->refinement_count_requirement()
	                            ->lower_bound() -
	                        report->work().arc_refinements();
	REQUIRE(batch_size > 0);
	REQUIRE(report->resource_evidence()->adaptive_work_requirement());
	auto const expected_next_work = report->work().adaptive_work_units() +
	                                (batch_size * ((4 * 2) + 3 + (2 * 1)));
	CHECK(
			report->resource_evidence()->adaptive_work_requirement()->lower_bound() ==
			expected_next_work);
	REQUIRE(
			report->resource_evidence()->adaptive_work_requirement()->upper_bound());
	CHECK(*report->resource_evidence()
	           ->adaptive_work_requirement()
	           ->upper_bound() == expected_next_work);
}

#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_DYADIC_REFINEMENT_TESTS)
TEST_CASE("Dyadic cells cover the circular seam and split with a shared point",
          "[unit][supnorm][disc][adaptive][dyadic][coverage]") {
	auto cells = require_value(adaptive::initial_dyadic_cells(16));
	REQUIRE(cells.size() == 16);
	CHECK(cells.front().left().numerator() == -1);
	CHECK(cells.front().left().denominator_power() == 5);
	CHECK(cells.back().right().numerator() == 31);
	CHECK(cells.back().right().denominator_power() == 5);
	CHECK(cells.back().right().numerator() ==
	      cells.front().left().numerator() + (std::int64_t{1} << 5));
	for (auto index = std::size_t{}; index + 1 < cells.size(); ++index) {
		CHECK(cells[index].right() == cells[index + 1].left());
	}

	auto children = require_value(adaptive::split_dyadic_cell(
			cells.front(), std::array<std::uint64_t, 2>{100, 101}));
	CHECK(children[0].center_numerator() ==
	      (2 * cells.front().center_numerator()) - 1);
	CHECK(children[1].center_numerator() ==
	      (2 * cells.front().center_numerator()) + 1);
	CHECK(children[0].denominator_power() ==
	      cells.front().denominator_power() + 1);
	CHECK(children[1].denominator_power() ==
	      cells.front().denominator_power() + 1);
	CHECK(children[0].right() == children[1].left());
	CHECK(children[0].left().numerator() != cells.front().left().numerator());
	CHECK(children[0].left().denominator_power() !=
	      cells.front().left().denominator_power());
	CHECK(children[0].left() == cells.front().left());
	CHECK(children[1].right() == cells.front().right());
	CHECK(children[0].lineage() == 100);
	CHECK(children[1].lineage() == 101);

	auto current = children[0];
	auto stalled = false;
	for (auto depth = std::size_t{}; depth < 128; ++depth) {
		auto next = adaptive::split_dyadic_cell(
				current,
				std::array<std::uint64_t, 2>{200 + (2 * depth), 201 + (2 * depth)});
		if (!next) {
			CHECK(next.error() == adaptive::Failure::PrecisionStall);
			stalled = true;
			break;
		}
		CHECK((*next)[0].right() == (*next)[1].left());
		CHECK((*next)[0].left() == current.left());
		current = (*next)[0];
	}
	CHECK(stalled);
}

TEST_CASE(
		"Arbitrary dyadic unit roots contain an independent high precision point",
		"[unit][supnorm][disc][adaptive][dyadic][root]") {
	auto root = spectral::dyadic_root_of_unity<Real>(13 + (3 * 512), 9);
	REQUIRE(root.has_value());
	auto const theta = (High{2} * boost::math::constants::pi<High>() * High{13}) /
	                   pow(High{2}, 9);
	auto const real = cos(theta);
	auto const imaginary = sin(theta);
	CHECK(High{root->real().lower_unchecked()} <= real);
	CHECK(real <= High{root->real().upper_unchecked()});
	CHECK(High{root->imaginary().lower_unchecked()} <= imaginary);
	CHECK(imaginary <= High{root->imaginary().upper_unchecked()});

	auto half_turn = spectral::dyadic_root_of_unity<Real>(
			std::numeric_limits<std::int64_t>::min(), 64);
	REQUIRE(half_turn.has_value());
	CHECK(half_turn->real().lower_unchecked() == -1.0);
	CHECK(half_turn->real().upper_unchecked() == -1.0);
	CHECK(half_turn->imaginary().lower_unchecked() == 0.0);
	CHECK(half_turn->imaginary().upper_unchecked() == 0.0);
}

TEST_CASE("Power-32 dyadic roots use a true 64-bit period",
          "[unit][supnorm][disc][adaptive][dyadic][root][portability]") {
	constexpr auto modulus = std::uint64_t{1} << 32;
	static_assert(std::is_same_v<
								decltype(spectral::implementation::signed_residue_u64(0, 1)),
								std::uint64_t>);
	CHECK(spectral::implementation::signed_residue_u64(1, modulus) == 1);
	CHECK(spectral::implementation::signed_residue_u64(-1, modulus) ==
	      modulus - 1);
	CHECK(spectral::implementation::signed_residue_u64(
						std::numeric_limits<std::int64_t>::max(), modulus) == modulus - 1);
	CHECK(spectral::implementation::signed_residue_u64(
						std::numeric_limits<std::int64_t>::min(), modulus) == 0);

	constexpr auto denominator_power = std::uint32_t{32};
	constexpr auto numerator = std::int64_t{-1};
	auto root =
			spectral::dyadic_root_of_unity<Real>(numerator, denominator_power);
	REQUIRE(root.has_value());
	auto const theta =
			-(High{2} * boost::math::constants::pi<High>()) / pow(High{2}, 32);
	auto const real = cos(theta);
	auto const imaginary = sin(theta);
	CHECK(High{root->real().lower_unchecked()} <= real);
	CHECK(real <= High{root->real().upper_unchecked()});
	CHECK(High{root->imaginary().lower_unchecked()} <= imaginary);
	CHECK(imaginary <= High{root->imaginary().upper_unchecked()});
}

TEST_CASE("Power-62 split geometry stalls before any resource transition",
          "[unit][supnorm][disc][adaptive][dyadic][precision][precedence]") {
	// Full competitive batching deliberately cannot reach power 62 under a
	// small live-arc/refinement cap. The production loop therefore uses this
	// exact geometry primitive before it constructs or selects any prospective
	// resource transition.
	auto const parent = adaptive::DyadicCell{1, 62, 17};
	auto children =
			adaptive::split_dyadic_cell(parent, std::array<std::uint64_t, 2>{18, 19});
	REQUIRE_FALSE(children.has_value());
	CHECK(children.error() == adaptive::Failure::PrecisionStall);

	// A resource transition for the same logical parent would otherwise be
	// meaningful, making the ordering assertion load-bearing rather than a
	// malformed-input shortcut.
	auto timeline = adaptive::MemoryTimeline<Real>{1, 1, 1, 1, 1};
	auto prospective = adaptive::project_direct_memory(timeline, 1);
	REQUIRE(prospective.has_value());
	CHECK(prospective->staged_live_arcs() == 3);
	CHECK(prospective->committed_live_arcs() == 2);
}

TEST_CASE("Adaptive transitions retain the strongest historical lower witness",
          "[unit][supnorm][disc][adaptive][lower][monotonic]") {
	auto const value = unique_grid_peak();
	auto const config_at = [](std::size_t maximum_refinements,
	                          std::size_t maximum_grid_size) {
		return make_config({.absolute_tolerance = 0.0,
		                    .relative_tolerance = 0.0,
		                    .maximum_grid_size = maximum_grid_size,
		                    .maximum_arc_count = 4096,
		                    .maximum_refinements = maximum_refinements,
		                    .maximum_adaptive_work = 20'000'000,
		                    .maximum_workspace_bytes = 128U << 20U});
	};
	auto initial = require_value(certify(value, config_at(0, 512)));
	auto split = require_value(certify(value, config_at(1, 512)));
	REQUIRE(initial.witness());
	REQUIRE(split.witness());
	CHECK(split.lower_bound() >= initial.lower_bound());
	CHECK(split.witness()->magnitude_lower_bound() >=
	      initial.witness()->magnitude_lower_bound());

	auto rebuilt = require_value(certify(value, config_at(0, 1024)));
	REQUIRE(rebuilt.witness());
	CHECK(rebuilt.lower_bound() >= initial.lower_bound());
	CHECK(rebuilt.witness()->magnitude_lower_bound() >=
	      initial.witness()->magnitude_lower_bound());
}

TEST_CASE("Shifted between-grid peak is adaptively certified and deterministic",
          "[unit][supnorm][disc][adaptive][shifted-peak]") {
	auto const value = gaussian_kernel();
	auto const reference = exact_gaussian_norm();
	auto const initial_grid_max = independent_uniform_grid_max(value, 512);
	auto const config = make_config({.absolute_tolerance = 1.0e-6,
	                                 .relative_tolerance = 0.0,
	                                 .maximum_grid_size = 4096,
	                                 .maximum_arc_count = 8192,
	                                 .maximum_refinements = 128,
	                                 .maximum_adaptive_work = 20'000'000,
	                                 .maximum_workspace_bytes = 64U << 20U});
	auto first = require_value(certify(value, config));
	auto second = require_value(certify(value, config));

	CHECK(reference - initial_grid_max > High{config.absolute_tolerance()});
	CHECK(first.termination() ==
	      polynomial::SupNormTermination::CertifiedTolerance);
	CHECK(first.rigor() == polynomial::SupNormRigor::OutwardRounded);
	CHECK(High{first.lower_bound()} <= reference);
	CHECK(reference <= High{first.upper_bound()});
	REQUIRE(first.gap_certificate());
	CHECK(first.gap_certificate()->certified());
	CHECK(first.work().arc_refinements() + first.work().uniform_rebuilds() > 0);
	CHECK(first.work().arcs_constructed() >= first.work().initial_grid_size());
	REQUIRE(first.witness());
	REQUIRE(first.witness()->angle());
	CHECK(first.witness()->angle()->numerator() != 0);
	auto const witnessed =
			independent_dyadic_sample(value, *first.witness()->angle());
	CHECK(High{first.lower_bound()} <= witnessed);
	CHECK(witnessed <= High{first.upper_bound()});
	CHECK(report_test::same_report(first, second));
}

#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_COMMIT_RESOURCE_TESTS)
TEST_CASE("Atomic child rejection retains the complete initial cover",
          "[unit][supnorm][disc][adaptive][atomic][limits]") {
	auto const value = gaussian_kernel();
	auto const reference = exact_gaussian_norm();
	auto const refinement_limited = make_config(
			{.absolute_tolerance = 0.0,
	     .relative_tolerance = 0.0,
	     .maximum_grid_size = 512,
	     .maximum_arc_count = 512,
	     .maximum_refinements = 0,
	     .maximum_adaptive_work = (2 * 81) + (512 * 9) + 256 + (3 * 512),
	     .maximum_workspace_bytes = 64U << 20U});
	auto first = require_value(certify(value, refinement_limited));
	auto second = require_value(certify(value, refinement_limited));

	CHECK(first.termination() == polynomial::SupNormTermination::MemoryLimit);
	REQUIRE(first.resource_evidence());
	CHECK(first.resource_evidence()->kind() ==
	      polynomial::SupNormResourceKind::LiveArcs);
	CHECK(first.work().initial_grid_size() == 512);
	CHECK(first.work().final_grid_size() == 512);
	CHECK(first.work().arc_refinements() == 0);
	CHECK(first.work().current_live_arcs() == 512);
	CHECK(first.work().peak_live_arcs() == 512);
	CHECK(High{first.lower_bound()} <= reference);
	CHECK(reference <= High{first.upper_bound()});
	CHECK(first.work().fft_twiddles() == 256);
	CHECK(first.work().fft_butterflies() == 4608);
	CHECK(first.work().arcs_constructed() == 512);
	CHECK(first.work().arcs_evaluated() == 512);
	CHECK(first.work().adaptive_work_units() ==
	      (2 * 81) + (512 * 9) + 256 + (3 * 512));
	CHECK(first.work().adaptive_work_units() ==
	      refinement_limited.maximum_adaptive_work());
	CHECK(first.memory().prepared_coefficient_bytes() ==
	      81 * sizeof(polynomial::ComplexRectangle<Real>));
	CHECK(first.memory().fft_buffer_bytes() ==
	      1024 * sizeof(polynomial::ComplexRectangle<Real>));
	CHECK(first.memory().twiddle_table_bytes() ==
	      256 * sizeof(polynomial::ComplexRectangle<Real>));
	CHECK(first.memory().arc_pool_bytes() == 512 * sizeof(adaptive::Arc<Real>));
	CHECK(first.memory().heap_id_bytes() == 512 * sizeof(std::size_t));
	REQUIRE(first.resource_evidence());
	// Independent interval evaluation of this fixed Gaussian fixture leaves 14
	// initial arcs competitive with the global lower bound.
	constexpr auto competitive_batch = std::size_t{14};
	CHECK(first.resource_evidence()->current() == 512);
	CHECK(first.resource_evidence()->required_next_lower_bound() ==
	      512 + (2 * competitive_batch));
	REQUIRE(first.resource_evidence()->live_arcs_requirement());
	CHECK(first.resource_evidence()->live_arcs_requirement()->lower_bound() ==
	      512 + (2 * competitive_batch));
	REQUIRE(first.resource_evidence()->refinement_count_requirement());
	CHECK(first.resource_evidence()
	          ->refinement_count_requirement()
	          ->lower_bound() == competitive_batch);
	REQUIRE(first.resource_evidence()->adaptive_work_requirement());
	CHECK(first.resource_evidence()->adaptive_work_requirement()->lower_bound() ==
	      first.work().adaptive_work_units() +
	          (competitive_batch * ((4 * 81) + 3)));
	REQUIRE(first.resource_evidence()->workspace_peak_bytes_requirement());
	CHECK(first.resource_evidence()
	          ->workspace_peak_bytes_requirement()
	          ->lower_bound() > first.memory().logical_workspace_peak_bytes());
	REQUIRE(first.resource_evidence()
	            ->workspace_peak_bytes_requirement()
	            ->upper_bound());
	CHECK(*first.resource_evidence()
	           ->workspace_peak_bytes_requirement()
	           ->upper_bound() == first.resource_evidence()
	                                  ->workspace_peak_bytes_requirement()
	                                  ->lower_bound());
	auto const total =
			first.work().coefficient_scans() +
			first.work().native_recurrence_steps() +
			first.work().point_evaluations() + first.work().interval_operations() +
			first.work().exact_geometry_proofs() + first.work().fft_twiddles() +
			first.work().fft_butterflies() + first.work().arcs_constructed() +
			first.work().arcs_evaluated() + first.work().arc_refinements() +
			first.work().uniform_rebuilds();
	CHECK(first.work().total_work_units() == total);
	CHECK(report_test::same_report(first, second));
}

TEST_CASE("Refinement and work limits are selected in isolation",
          "[unit][supnorm][disc][adaptive][limits][precedence]") {
	auto const value = gaussian_kernel();
	auto const refinement_config =
			make_config({.absolute_tolerance = 0.0,
	                 .relative_tolerance = 0.0,
	                 .maximum_grid_size = 512,
	                 .maximum_arc_count = 1024,
	                 .maximum_refinements = 0,
	                 .maximum_adaptive_work = 20'000'000,
	                 .maximum_workspace_bytes = 64U << 20U});
	auto refinement = require_value(certify(value, refinement_config));
	CHECK(refinement.termination() ==
	      polynomial::SupNormTermination::RefinementLimit);
	REQUIRE(refinement.resource_evidence());
	CHECK(refinement.resource_evidence()->kind() ==
	      polynomial::SupNormResourceKind::RefinementCount);

	auto work_config = make_config(
			{.absolute_tolerance = 0.0,
	     .relative_tolerance = 0.0,
	     .maximum_grid_size = 512,
	     .maximum_arc_count = 1024,
	     .maximum_refinements = 1024,
	     .maximum_adaptive_work = refinement.work().adaptive_work_units(),
	     .maximum_workspace_bytes = 64U << 20U});
	auto work = require_value(certify(value, work_config));
	CHECK(work.termination() == polynomial::SupNormTermination::WorkLimit);
	REQUIRE(work.resource_evidence());
	CHECK(work.resource_evidence()->kind() ==
	      polynomial::SupNormResourceKind::AdaptiveWork);
}

TEST_CASE(
		"Uniform rebuild is atomic and retains its last complete cover at grid "
		"limit",
		"[unit][supnorm][disc][adaptive][atomic][rebuild][grid-limit]") {
	Eigen::VectorX<Complex> coefficients = Eigen::VectorX<Complex>::Zero(129);
	coefficients[0] = Complex{1.0, 0.0};
	coefficients[128] = Complex{1.0, 0.5};
	auto const value = polynomial::Monomial<Complex>{std::move(coefficients)};
	auto const reference = High{1} + (sqrt(High{5}) / High{2});
	auto const config = make_config({.absolute_tolerance = 0.0,
	                                 .relative_tolerance = 0.0,
	                                 .maximum_grid_size = 2048,
	                                 .maximum_arc_count = 8192,
	                                 .maximum_refinements = 4096,
	                                 .maximum_adaptive_work = 20'000'000,
	                                 .maximum_workspace_bytes = 128U << 20U});
	auto report = require_value(certify(value, config));
	CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);
	REQUIRE(report.resource_evidence());
	CHECK(report.resource_evidence()->kind() ==
	      polynomial::SupNormResourceKind::GridSize);
	auto const require_exact_requirement = [](auto const& requirement) {
		if (requirement) {
			REQUIRE(requirement->upper_bound());
			CHECK(*requirement->upper_bound() == requirement->lower_bound());
		}
	};
	require_exact_requirement(
			report.resource_evidence()->workspace_peak_bytes_requirement());
	require_exact_requirement(
			report.resource_evidence()->live_arcs_requirement());
	require_exact_requirement(
			report.resource_evidence()->grid_size_requirement());
	require_exact_requirement(
			report.resource_evidence()->refinement_count_requirement());
	require_exact_requirement(
			report.resource_evidence()->adaptive_work_requirement());
	REQUIRE(report.resource_evidence()->required_next_upper_bound());
	CHECK(*report.resource_evidence()->required_next_upper_bound() == 4096);
	REQUIRE(report.resource_evidence()->grid_size_requirement());
	CHECK(report.resource_evidence()->grid_size_requirement()->lower_bound() ==
	      4096);
	CHECK(*report.resource_evidence()->grid_size_requirement()->upper_bound() ==
	      4096);
	CHECK(report.work().initial_grid_size() == 1024);
	CHECK(report.work().final_grid_size() == 2048);
	CHECK(report.work().largest_grid_size() == 2048);
	CHECK(report.work().uniform_rebuilds() == 1);
	CHECK(report.work().arc_refinements() == 0);
	CHECK(report.work().current_live_arcs() == 2048);
	CHECK(report.work().peak_live_arcs() == 3072);
	REQUIRE(report.resource_evidence()->live_arcs_requirement());
	CHECK(report.resource_evidence()->live_arcs_requirement()->lower_bound() ==
	      6144);
	CHECK(*report.resource_evidence()->live_arcs_requirement()->upper_bound() ==
	      6144);
	CHECK(report.work().fft_twiddles() == 1536);
	CHECK(report.work().fft_butterflies() == 32768);
	CHECK(report.work().arcs_constructed() == 3072);
	CHECK(report.work().arcs_evaluated() == 3072);
	CHECK(report.work().adaptive_work_units() ==
	      ((2 * 129) + (1024 * 10) + 512 + (3 * 1024)) +
	          (129 + (2048 * 11) + 1024 + (3 * 2048) + 1));
	CHECK(High{report.lower_bound()} <= reference);
	CHECK(reference <= High{report.upper_bound()});
}

#endif

#if defined(QSP_DISC_NORM_ADAPTIVE_PLANNING_KERNEL_TESTS)
TEST_CASE("Centered unit Laurent data with negative support remains a pole",
          "[unit][supnorm][disc][adaptive][laurent][pole]") {
	polynomial::Laurent<Complex> const value{
			std::initializer_list<Complex>{Complex{1.0, 0.0}, Complex{2.0, 0.0}}, -1};
	auto const config = make_config({});
	auto report = require_value(certify(value, config));
	CHECK(report.termination() == polynomial::SupNormTermination::LaurentPole);
	CHECK(std::isinf(report.lower_bound()));
	CHECK(std::isinf(report.upper_bound()));
	CHECK(report.work().fft_butterflies() == 0);
}
#endif
