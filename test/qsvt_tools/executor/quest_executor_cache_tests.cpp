#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include <backend/quest/detail/lowering.hpp>
#include <backend/quest/detail/native_cache.hpp>

#include "support/failing_native_api.hpp"

#include <circuit/content_identity.hpp>
#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>

#include <catch2/catch_test_macros.hpp>

#include <Eigen/Core>

#include <algorithm>
#include <array>
#include <climits>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {
namespace {

using testing::FailingNativeApi;
using testing::NativeAttemptRecord;
using testing::NativeCacheLimits;
using testing::NativeCacheProbe;
using testing::NativeDestroyRecord;
using testing::NativeResourceCounts;
using FakeNativeCache = NativeMatrixCache<FailingNativeApi>;
using RealNativeCache = NativeMatrixCache<QuestNativeApi>;

[[nodiscard]] auto asymmetric_unitary() -> Eigen::Matrix2cd {
	auto value = Eigen::Matrix2cd{Eigen::Matrix2cd::Zero()};
	value(0, 1) = std::complex<double>{0.0, 1.0};
	value(1, 0) = std::complex<double>{1.0, 0.0};
	return value;
}

[[nodiscard]] auto complex_diagonal() -> Eigen::Vector2cd {
	auto value = Eigen::Vector2cd{};
	value << std::complex<double>{0.0, 1.0}, std::complex<double>{-1.0, 0.0};
	return value;
}

[[nodiscard]] auto make_asymmetric_unitary() -> circuit::UnitaryHandle {
	auto payload = circuit::make_unitary(asymmetric_unitary());
	REQUIRE(payload);
	return *payload;
}

[[nodiscard]] auto make_complex_diagonal() -> circuit::DiagonalHandle {
	auto payload = circuit::make_diagonal(complex_diagonal());
	REQUIRE(payload);
	return *payload;
}

[[nodiscard]] auto make_coordinate_projector(
		std::size_t dimension,
		std::vector<std::size_t> basis_indices) -> circuit::ProjectorHandle {
	auto payload = circuit::make_projector(circuit::CoordinateProjector{
			.dimension = dimension,
			.basis_indices = std::move(basis_indices),
	});
	REQUIRE(payload);
	return *payload;
}

[[nodiscard]] auto validated_program(LoweredProgram const& program)
		-> ValidatedLoweredProgram {
	auto fingerprint = circuit::capture_numeric_environment();
	REQUIRE(fingerprint);
	auto validated = validate_lowered_program(program, *fingerprint);
	REQUIRE(validated);
	return std::move(*validated);
}

[[nodiscard]] constexpr auto permissive_limits() noexcept -> NativeCacheLimits {
	return NativeCacheLimits{
			.entry_limit = 100U,
			.dense_max_size = 100U,
			.diagonal_max_size = 100U,
			.lookup_max_size = 200U,
			.next_index_limit = 100U,
			.native_arity_limit = 100U,
	};
}

[[nodiscard]] auto as_qcomp(std::complex<double> value) noexcept -> qcomp {
	return {value.real(), value.imag()};
}

void check_cache_issue(NativeCacheError const& error,
                       NativeCacheIssue expected) {
	REQUIRE(std::holds_alternative<NativeCacheIssue>(error));
	CHECK(std::get<NativeCacheIssue>(error) == expected);
}

void check_native_error(NativeCacheError const& error, NativeError expected) {
	REQUIRE(std::holds_alternative<NativeError>(error));
	CHECK(std::get<NativeError>(error) == expected);
}

void check_payload_issue(NativeCacheError const& error, PayloadIssue expected) {
	REQUIRE(std::holds_alternative<PayloadIssue>(error));
	CHECK(std::get<PayloadIssue>(error) == expected);
}

TEST_CASE("Saturating native cache arithmetic reports exact limits",
          "[quest_executor][cache][stats]") {
	constexpr auto maximum = std::numeric_limits<std::size_t>::max();
	STATIC_REQUIRE(saturating_add(0U, 0U) == SaturatingSize{0U, false});
	STATIC_REQUIRE(saturating_add(maximum - 1U, 1U) ==
	               SaturatingSize{maximum, false});
	STATIC_REQUIRE(saturating_add(maximum, 1U) == SaturatingSize{maximum, true});
	STATIC_REQUIRE(saturating_multiply(0U, maximum) == SaturatingSize{0U, false});
	STATIC_REQUIRE(saturating_multiply(maximum, 1U) ==
	               SaturatingSize{maximum, false});
	STATIC_REQUIRE(saturating_multiply(maximum, 2U) ==
	               SaturatingSize{maximum, true});
}

TEST_CASE("Native cache capacity statistics use exact reserved vector storage",
          "[quest_executor][cache][stats][capacity]") {
	FailingNativeApi api;
	auto cache = FakeNativeCache::create(api, NativeCachePlan{3U, 2U});
	REQUIRE(cache);

	auto const storage = NativeCacheProbe::storage_snapshot(*cache);
	auto const stats = cache->stats();

	CHECK(stats.dense_owner_capacity_bytes ==
	      storage.dense.capacity * storage.dense.element_bytes);
	CHECK(stats.diagonal_owner_capacity_bytes ==
	      storage.diagonal.capacity * storage.diagonal.element_bytes);
	CHECK(stats.lookup_capacity_bytes ==
	      storage.lookup.capacity * storage.lookup.element_bytes);
	CHECK(stats.native_host_element_bytes == 0U);
	CHECK_FALSE(stats.host_arithmetic_overflow);
	CHECK_FALSE(stats.overflow);
}

TEST_CASE("Native cache capacity storage remains stable across misses and hits",
          "[quest_executor][cache][stats][capacity]") {
	FailingNativeApi api;
	auto const dense = make_asymmetric_unitary();
	auto const diagonal = make_complex_diagonal();
	auto cache = FakeNativeCache::create(api, NativeCachePlan{2U, 2U});
	REQUIRE(cache);
	auto const reserved = NativeCacheProbe::storage_snapshot(*cache);
	auto const reserved_stats = cache->stats();

	REQUIRE(cache->get_or_compile(dense, gates::Orientation::forward));
	REQUIRE(cache->get_or_compile(dense, gates::Orientation::forward));
	REQUIRE(cache->get_or_compile(diagonal, gates::Orientation::forward));
	REQUIRE(cache->get_or_compile(diagonal, gates::Orientation::forward));

	auto const populated = NativeCacheProbe::storage_snapshot(*cache);
	auto const populated_stats = cache->stats();
	CHECK(populated.dense.capacity == reserved.dense.capacity);
	CHECK(populated.diagonal.capacity == reserved.diagonal.capacity);
	CHECK(populated.lookup.capacity == reserved.lookup.capacity);
	CHECK(populated.dense.data_identity == reserved.dense.data_identity);
	CHECK(populated.diagonal.data_identity == reserved.diagonal.data_identity);
	CHECK(populated.lookup.data_identity == reserved.lookup.data_identity);
	CHECK(populated_stats.dense_owner_capacity_bytes ==
	      reserved_stats.dense_owner_capacity_bytes);
	CHECK(populated_stats.diagonal_owner_capacity_bytes ==
	      reserved_stats.diagonal_owner_capacity_bytes);
	CHECK(populated_stats.lookup_capacity_bytes ==
	      reserved_stats.lookup_capacity_bytes);
	CHECK(populated_stats.native_host_element_bytes ==
	      dense->bytes() + diagonal->bytes());
	CHECK(populated_stats.native_matrix_compilations == 2U);
	CHECK(populated_stats.native_matrix_cache_hits == 2U);

	REQUIRE(cache->get_or_compile(dense, gates::Orientation::forward));
	REQUIRE(cache->get_or_compile(diagonal, gates::Orientation::forward));

	CHECK(NativeCacheProbe::storage_snapshot(*cache) == populated);
	auto const warmed_stats = cache->stats();
	CHECK(warmed_stats.dense_owner_capacity_bytes ==
	      populated_stats.dense_owner_capacity_bytes);
	CHECK(warmed_stats.diagonal_owner_capacity_bytes ==
	      populated_stats.diagonal_owner_capacity_bytes);
	CHECK(warmed_stats.lookup_capacity_bytes ==
	      populated_stats.lookup_capacity_bytes);
	CHECK(warmed_stats.native_host_element_bytes ==
	      populated_stats.native_host_element_bytes);
	CHECK(warmed_stats.native_matrix_compilations == 2U);
	CHECK(warmed_stats.native_matrix_cache_hits == 4U);
}

TEST_CASE("Native cache capacity products saturate independently",
          "[quest_executor][cache][stats][capacity][boundary]") {
	constexpr auto maximum = std::numeric_limits<std::size_t>::max();
	constexpr auto exact = NativeCacheProbe::capacity_bytes(
			NativeCacheCapacityInput{.dense_capacity = maximum,
	                             .dense_element_bytes = 1U,
	                             .diagonal_capacity = maximum,
	                             .diagonal_element_bytes = 1U,
	                             .lookup_capacity = maximum,
	                             .lookup_element_bytes = 1U});
	STATIC_REQUIRE(exact ==
	               NativeCacheCapacityBytes{maximum, maximum, maximum, false});

	auto const cases = std::array{
			NativeCacheCapacityInput{.dense_capacity = maximum,
	                             .dense_element_bytes = 2U},
			NativeCacheCapacityInput{.diagonal_capacity = maximum,
	                             .diagonal_element_bytes = 2U},
			NativeCacheCapacityInput{.lookup_capacity = maximum,
	                             .lookup_element_bytes = 2U},
	};
	for (auto const index : std::views::iota(std::size_t{}, cases.size())) {
		CAPTURE(index);
		auto const bytes = NativeCacheProbe::capacity_bytes(cases[index]);
		CHECK(bytes.overflow);
		auto const fields = std::array{
				bytes.dense_owner_capacity_bytes,
				bytes.diagonal_owner_capacity_bytes,
				bytes.lookup_capacity_bytes,
		};
		CHECK(fields[index] == maximum);
		CHECK(std::ranges::count(fields, std::size_t{}) == 2);
		auto const stats = NativeCacheProbe::record_capacity_bytes({}, bytes);
		CHECK(stats.overflow);
		CHECK(stats.host_arithmetic_overflow);
	}
}

TEST_CASE("Native cache planning counts typed payload occurrences only",
          "[quest_executor][cache][plan]") {
	auto program = LoweredProgram{};
	auto unitary = make_asymmetric_unitary();
	auto diagonal = make_complex_diagonal();
	auto isometry_value = Eigen::MatrixXcd{Eigen::MatrixXcd::Zero(2, 1)};
	isometry_value(0, 0) = 1.0;
	auto isometry = circuit::make_isometry(std::move(isometry_value));
	auto pauli = circuit::make_pauli_word("I");
	auto dense_projector =
			circuit::make_dense_projector(Eigen::MatrixXcd::Identity(2, 2));
	auto projector = circuit::make_projector(
			circuit::CoordinateProjector{.dimension = 2U, .basis_indices = {0U}});
	REQUIRE(isometry);
	REQUIRE(pauli);
	REQUIRE(dense_projector);
	REQUIRE(projector);
	program.payloads = {
			PreparedPayloadHandle{unitary},
			PreparedPayloadHandle{diagonal},
			PreparedPayloadHandle{*isometry},
			PreparedPayloadHandle{*pauli},
			PreparedPayloadHandle{*dense_projector},
			PreparedPayloadHandle{*projector},
			PreparedPayloadHandle{unitary},
			PreparedPayloadHandle{diagonal},
	};

	auto validated = validated_program(program);
	auto const plan = plan_native_cache(validated);

	REQUIRE(plan);
	CHECK(*plan == NativeCachePlan{2U, 2U});
}

TEST_CASE("Native cache plan validation preserves exact issue precedence",
          "[quest_executor][cache][plan][failure]") {
	auto limits = permissive_limits();

	SECTION("dense entry limit precedes every later issue") {
		limits.entry_limit = 3U;
		limits.dense_max_size = 1U;
		auto const result =
				NativeCacheProbe::validate_plan(NativeCachePlan{4U, 4U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      NativeCacheIssue{NativeCacheIssueCode::size_overflow,
		                       NativeCacheBank::dense, 0U, 4U, 3U});
	}

	SECTION("diagonal entry limit precedes lookup and vector limits") {
		limits.entry_limit = 3U;
		limits.diagonal_max_size = 1U;
		auto const result =
				NativeCacheProbe::validate_plan(NativeCachePlan{2U, 4U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      NativeCacheIssue{NativeCacheIssueCode::size_overflow,
		                       NativeCacheBank::diagonal, 0U, 4U, 3U});
	}

	SECTION("lookup total follows individual entry validation") {
		limits.entry_limit = 5U;
		auto const result =
				NativeCacheProbe::validate_plan(NativeCachePlan{3U, 3U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      NativeCacheIssue{NativeCacheIssueCode::size_overflow,
		                       NativeCacheBank::lookup, 3U, 3U, 5U});
	}

	SECTION("true lookup addition overflow reports the size limit") {
		auto const maximum = std::numeric_limits<std::size_t>::max();
		limits.entry_limit = maximum;
		limits.dense_max_size = maximum;
		limits.diagonal_max_size = maximum;
		limits.lookup_max_size = maximum;
		auto const result =
				NativeCacheProbe::validate_plan(NativeCachePlan{maximum, 1U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      NativeCacheIssue{NativeCacheIssueCode::size_overflow,
		                       NativeCacheBank::lookup, maximum, 1U, maximum});
	}

	SECTION("dense vector limit is first among vector limits") {
		limits.dense_max_size = 1U;
		limits.diagonal_max_size = 1U;
		limits.lookup_max_size = 1U;
		auto const result =
				NativeCacheProbe::validate_plan(NativeCachePlan{2U, 2U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      NativeCacheIssue{NativeCacheIssueCode::size_overflow,
		                       NativeCacheBank::dense, 0U, 2U, 1U});
	}

	SECTION("diagonal vector limit follows dense vector limit") {
		limits.dense_max_size = 2U;
		limits.diagonal_max_size = 1U;
		limits.lookup_max_size = 1U;
		auto const result =
				NativeCacheProbe::validate_plan(NativeCachePlan{2U, 2U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      NativeCacheIssue{NativeCacheIssueCode::size_overflow,
		                       NativeCacheBank::diagonal, 0U, 2U, 1U});
	}

	SECTION("lookup vector limit is last before reservation") {
		limits.dense_max_size = 2U;
		limits.diagonal_max_size = 2U;
		limits.lookup_max_size = 3U;
		auto const result =
				NativeCacheProbe::validate_plan(NativeCachePlan{2U, 2U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      NativeCacheIssue{NativeCacheIssueCode::size_overflow,
		                       NativeCacheBank::lookup, 0U, 4U, 3U});
	}
}

TEST_CASE("Native cache factory validates before reserve or native work",
          "[quest_executor][cache][plan][failure]") {
	FailingNativeApi api;
	auto limits = permissive_limits();
	limits.dense_max_size = 1U;

	auto cache = NativeCacheProbe::create(api, NativeCachePlan{2U, 0U}, limits);

	REQUIRE_FALSE(cache);
	check_cache_issue(cache.error(),
	                  NativeCacheIssue{NativeCacheIssueCode::size_overflow,
	                                   NativeCacheBank::dense, 0U, 2U, 1U});
	CHECK(api.attempt_records().empty());
	CHECK(api.counts(NativeResourceKind::dense) == NativeResourceCounts{});
}

TEST_CASE("Native cache plan and vector limits are exactly inclusive",
          "[quest_executor][cache][plan][boundary]") {
	struct BoundaryCase final {
		NativeCachePlan plan;
		NativeCacheLimits limits;
	};

	auto dense_entry = permissive_limits();
	dense_entry.entry_limit = 2U;
	auto diagonal_entry = permissive_limits();
	diagonal_entry.entry_limit = 2U;
	auto lookup_sum = permissive_limits();
	lookup_sum.entry_limit = 3U;
	auto dense_vector = permissive_limits();
	dense_vector.dense_max_size = 2U;
	auto diagonal_vector = permissive_limits();
	diagonal_vector.diagonal_max_size = 2U;
	auto lookup_vector = permissive_limits();
	lookup_vector.lookup_max_size = 3U;
	auto const cases = std::array{
			BoundaryCase{NativeCachePlan{2U, 0U}, dense_entry},
			BoundaryCase{NativeCachePlan{0U, 2U}, diagonal_entry},
			BoundaryCase{NativeCachePlan{1U, 2U}, lookup_sum},
			BoundaryCase{NativeCachePlan{2U, 0U}, dense_vector},
			BoundaryCase{NativeCachePlan{0U, 2U}, diagonal_vector},
			BoundaryCase{NativeCachePlan{1U, 2U}, lookup_vector},
	};

	for (auto const index : std::views::iota(std::size_t{}, cases.size())) {
		CAPTURE(index);
		auto const& test = cases[index];
		auto validated = NativeCacheProbe::validate_plan(test.plan, test.limits);
		REQUIRE(validated);
		CHECK(*validated == test.plan);

		FailingNativeApi api;
		auto cache = NativeCacheProbe::create(api, test.plan, test.limits);
		REQUIRE(cache);
		auto const storage = NativeCacheProbe::storage_snapshot(*cache);
		auto const stats = cache->stats();
		CHECK(stats.native_matrix_compilations == 0U);
		CHECK(stats.native_matrix_cache_hits == 0U);
		CHECK(stats.native_host_element_bytes == 0U);
		CHECK(stats.dense_owner_capacity_bytes ==
		      storage.dense.capacity * storage.dense.element_bytes);
		CHECK(stats.diagonal_owner_capacity_bytes ==
		      storage.diagonal.capacity * storage.diagonal.element_bytes);
		CHECK(stats.lookup_capacity_bytes ==
		      storage.lookup.capacity * storage.lookup.element_bytes);
		CHECK(api.attempt_records().empty());
	}
}

TEST_CASE("Native cache compilation shares null-safe payload classification",
          "[quest_executor][cache][classification][failure]") {
	FailingNativeApi api;
	auto cache = FakeNativeCache::create(api, NativeCachePlan{1U, 1U});
	REQUIRE(cache);

	auto dense = cache->get_or_compile(circuit::UnitaryHandle{},
	                                   gates::Orientation::forward);
	REQUIRE_FALSE(dense);
	check_payload_issue(
			dense.error(),
			PayloadIssue{PayloadIssueCode::null_handle, 0U,
	                 PreparedPayloadHandle{circuit::UnitaryHandle{}}.index()});
	auto key = cache->dense_application_key(circuit::UnitaryHandle{},
	                                        gates::Orientation::forward);
	REQUIRE_FALSE(key);
	CHECK(key.error() ==
	      PayloadIssue{PayloadIssueCode::null_handle, 0U,
	                   PreparedPayloadHandle{circuit::UnitaryHandle{}}.index()});

	auto diagonal = cache->get_or_compile(circuit::DiagonalHandle{},
	                                      gates::Orientation::forward);
	REQUIRE_FALSE(diagonal);
	check_payload_issue(
			diagonal.error(),
			PayloadIssue{PayloadIssueCode::null_handle, 0U,
	                 PreparedPayloadHandle{circuit::DiagonalHandle{}}.index()});
	CHECK(api.attempt_records().empty());
}

TEST_CASE("Native cache miss checks selected and lookup capacities first",
          "[quest_executor][cache][plan][failure]") {
	auto const payload = make_asymmetric_unitary();

	SECTION("selected representation is reported before lookup") {
		FailingNativeApi api;
		auto cache = FakeNativeCache::create(api, NativeCachePlan{});
		REQUIRE(cache);

		auto result = cache->get_or_compile(payload, gates::Orientation::forward);

		REQUIRE_FALSE(result);
		check_cache_issue(result.error(),
		                  NativeCacheIssue{NativeCacheIssueCode::plan_exhausted,
		                                   NativeCacheBank::dense, 0U, 1U, 0U});
		CHECK(api.attempt_records().empty());
	}

	SECTION("an independently underplanned lookup is reported second") {
		FailingNativeApi api;
		auto cache = FakeNativeCache::create(api, NativeCachePlan{1U, 0U});
		REQUIRE(cache);
		NativeCacheProbe::set_logical_capacities(*cache, NativeCachePlan{1U, 0U},
		                                         0U);

		auto result = cache->get_or_compile(payload, gates::Orientation::forward);

		REQUIRE_FALSE(result);
		check_cache_issue(result.error(),
		                  NativeCacheIssue{NativeCacheIssueCode::plan_exhausted,
		                                   NativeCacheBank::lookup, 0U, 1U, 0U});
		CHECK(api.attempt_records().empty());
	}
}

TEST_CASE("Native cache probes defensive index and arity boundaries",
          "[quest_executor][cache][plan][failure]") {
	auto const payload = make_asymmetric_unitary();

	SECTION("next index is checked before arity") {
		FailingNativeApi api;
		auto cache = FakeNativeCache::create(api, NativeCachePlan{1U, 0U});
		REQUIRE(cache);
		auto limits = permissive_limits();
		limits.next_index_limit = 0U;
		limits.native_arity_limit = 0U;

		auto result = NativeCacheProbe::get_or_compile(
				*cache, payload, gates::Orientation::forward, limits);

		REQUIRE_FALSE(result);
		check_cache_issue(result.error(),
		                  NativeCacheIssue{NativeCacheIssueCode::size_overflow,
		                                   NativeCacheBank::dense, 0U, 1U, 0U});
		CHECK(api.attempt_records().empty());
	}

	SECTION("arity is checked before native creation") {
		FailingNativeApi api;
		auto cache = FakeNativeCache::create(api, NativeCachePlan{1U, 0U});
		REQUIRE(cache);
		auto limits = permissive_limits();
		limits.native_arity_limit = 0U;

		auto result = NativeCacheProbe::get_or_compile(
				*cache, payload, gates::Orientation::forward, limits);

		REQUIRE_FALSE(result);
		check_cache_issue(result.error(),
		                  NativeCacheIssue{NativeCacheIssueCode::size_overflow,
		                                   NativeCacheBank::dense, 1U, 0U, 0U});
		CHECK(api.attempt_records().empty());
	}
}

TEST_CASE("Native cache runtime limits accept their final valid values",
          "[quest_executor][cache][plan][boundary]") {
	SECTION("native arity equal to the limit succeeds") {
		FailingNativeApi api;
		auto const payload = make_asymmetric_unitary();
		auto cache = FakeNativeCache::create(api, NativeCachePlan{1U, 0U});
		REQUIRE(cache);
		auto limits = permissive_limits();
		limits.native_arity_limit = 1U;

		auto compiled = NativeCacheProbe::get_or_compile(
				*cache, payload, gates::Orientation::forward, limits);

		REQUIRE(compiled);
		CHECK(compiled->value() == 0U);
		CHECK(cache->stats().native_matrix_compilations == 1U);
	}

	SECTION("the last valid index succeeds before the first invalid index") {
		FailingNativeApi api;
		auto const first =
				circuit::make_unitary(Eigen::Matrix2cd::Identity()).value();
		auto const second = make_asymmetric_unitary();
		auto cache = FakeNativeCache::create(api, NativeCachePlan{2U, 0U});
		REQUIRE(cache);
		auto limits = permissive_limits();
		limits.next_index_limit = 1U;

		auto final_valid = NativeCacheProbe::get_or_compile(
				*cache, first, gates::Orientation::forward, limits);
		auto first_invalid = NativeCacheProbe::get_or_compile(
				*cache, second, gates::Orientation::forward, limits);

		REQUIRE(final_valid);
		CHECK(final_valid->value() == 0U);
		REQUIRE_FALSE(first_invalid);
		check_cache_issue(first_invalid.error(),
		                  NativeCacheIssue{NativeCacheIssueCode::size_overflow,
		                                   NativeCacheBank::dense, 1U, 1U, 1U});
		CHECK(cache->stats().native_matrix_compilations == 1U);
		CHECK(api.counts(NativeResourceKind::dense) ==
		      NativeResourceCounts{1U, 0U, 1U});
	}
}

TEST_CASE("Dense cache keys preserve identity and orientation",
          "[quest_executor][cache][dense]") {
	FailingNativeApi api;
	auto const payload = make_asymmetric_unitary();
	auto cache = FakeNativeCache::create(api, NativeCachePlan{2U, 0U});
	REQUIRE(cache);
	auto const reserved_stats = cache->stats();

	auto forward = cache->get_or_compile(payload, gates::Orientation::forward);
	auto forward_hit =
			cache->get_or_compile(payload, gates::Orientation::forward);
	auto adjoint = cache->get_or_compile(payload, gates::Orientation::adjoint);
	auto adjoint_hit =
			cache->get_or_compile(payload, gates::Orientation::adjoint);

	REQUIRE(forward);
	REQUIRE(forward_hit);
	REQUIRE(adjoint);
	REQUIRE(adjoint_hit);
	CHECK(forward->value() == forward_hit->value());
	CHECK(adjoint->value() == adjoint_hit->value());
	CHECK(forward->value() != adjoint->value());
	auto const forward_generation =
			NativeCacheProbe::dense_generation(*cache, *forward);
	auto const forward_hit_generation =
			NativeCacheProbe::dense_generation(*cache, *forward_hit);
	CHECK(forward_generation.content_identity ==
	      forward_hit_generation.content_identity);
	CHECK(forward_generation.ready_identity ==
	      forward_hit_generation.ready_identity);
	CHECK(forward_generation.readiness_identity ==
	      forward_hit_generation.readiness_identity);
	CHECK(forward_generation.content == 1U);
	CHECK(forward_generation.ready == forward_generation.content);
	CHECK(forward_generation.readiness);

	auto const forward_values =
			api.comp_values(NativeCacheProbe::dense_matrix(*cache, *forward));
	auto const adjoint_values =
			api.comp_values(NativeCacheProbe::dense_matrix(*cache, *adjoint));
	REQUIRE(forward_values.size() == 4U);
	REQUIRE(adjoint_values.size() == 4U);
	for (auto const row : std::views::iota(std::size_t{}, std::size_t{2U})) {
		for (auto const column : std::views::iota(std::size_t{}, std::size_t{2U})) {
			CHECK(forward_values[row * 2U + column] ==
			      as_qcomp(payload->value()(static_cast<Eigen::Index>(row),
			                                static_cast<Eigen::Index>(column))));
			CHECK(adjoint_values[row * 2U + column] ==
			      as_qcomp(
								std::conj(payload->value()(static_cast<Eigen::Index>(column),
			                                     static_cast<Eigen::Index>(row)))));
		}
	}

	CHECK(cache->stats() ==
	      NativeMatrixCacheStats{
						.native_matrix_compilations = 2U,
						.native_matrix_cache_hits = 2U,
						.dense_native_matrices = 2U,
						.diagonal_native_matrices = 0U,
						.dense_owner_capacity_bytes =
								reserved_stats.dense_owner_capacity_bytes,
						.diagonal_owner_capacity_bytes =
								reserved_stats.diagonal_owner_capacity_bytes,
						.lookup_capacity_bytes = reserved_stats.lookup_capacity_bytes,
						.native_host_element_bytes = 2U * payload->bytes(),
						.peak_native_host_element_bytes = 2U * payload->bytes(),
						.live_native_handles = 2U,
						.overflow = false});
}

TEST_CASE("Dense application keys are fixed before native compilation",
          "[quest_executor][cache][dense][key]") {
	FailingNativeApi api;
	auto const payload = make_asymmetric_unitary();
	auto const equal_payload = make_asymmetric_unitary();
	auto cache = FakeNativeCache::create(api, NativeCachePlan{2U, 0U});
	REQUIRE(cache);
	FailingNativeApi second_api;
	auto second_cache =
			FakeNativeCache::create(second_api, NativeCachePlan{1U, 0U});
	REQUIRE(second_cache);

	auto const precompiled =
			cache->dense_application_key(payload, gates::Orientation::forward);
	auto const repeated =
			cache->dense_application_key(payload, gates::Orientation::forward);
	auto const adjoint =
			cache->dense_application_key(payload, gates::Orientation::adjoint);
	auto const independent =
			cache->dense_application_key(equal_payload, gates::Orientation::forward);
	auto const across_cache =
			second_cache->dense_application_key(payload, gates::Orientation::forward);
	REQUIRE(precompiled);
	REQUIRE(repeated);
	REQUIRE(adjoint);
	REQUIRE(independent);
	REQUIRE(across_cache);
	auto const non_dense_key = ApplicationKey{DiagonalApplicationKey{}};
	CHECK(*precompiled == *repeated);
	CHECK(*precompiled != *adjoint);
	CHECK(*precompiled == *independent);
	CHECK(*precompiled != non_dense_key);
	CHECK(api.attempt_records().empty());
	CHECK(second_api.attempt_records().empty());

	auto compiled = cache->get_or_compile(payload, gates::Orientation::forward);
	auto hit = cache->get_or_compile(payload, gates::Orientation::forward);
	REQUIRE(compiled);
	REQUIRE(hit);
	CHECK(compiled->value() == hit->value());
	CHECK(cache->dense_application_key(*compiled) == *precompiled);
	CHECK(cache->dense_application_key(*hit) == *precompiled);
}

TEST_CASE("Application keys use tagged semantic alternatives",
          "[quest_executor][cache][key][tagged]") {
	CHECK_FALSE(application_key_is_valid(ApplicationKey{}));
	auto catalog = PreparationContentCatalog{};
	auto payload = make_asymmetric_unitary();
	auto const content = catalog.intern(payload);
	REQUIRE(content);
	auto const dense = ApplicationKey{
			DenseApplicationKey{*content, gates::Orientation::forward}};
	auto const diagonal = ApplicationKey{
			DiagonalApplicationKey{*content, gates::Orientation::forward}};
	CHECK(application_key_is_valid(dense));
	CHECK(application_key_is_valid(diagonal));
	CHECK(dense != diagonal);

	auto const projector = [&](double phase, gates::Orientation orientation,
	                           ProjectorView view, ProjectorTransform transform) {
		return structured_projector_application_key(*content, phase, orientation,
		                                            view, transform);
	};
	auto const baseline =
			projector(0.0, gates::Orientation::forward, ProjectorView::direct,
	              ProjectorTransform::phase);
	CHECK(baseline == projector(-0.0, gates::Orientation::forward,
	                            ProjectorView::direct,
	                            ProjectorTransform::phase));
	CHECK(baseline != projector(0.25, gates::Orientation::forward,
	                            ProjectorView::direct,
	                            ProjectorTransform::phase));
	CHECK(baseline != projector(0.0, gates::Orientation::adjoint,
	                            ProjectorView::direct,
	                            ProjectorTransform::phase));
	CHECK(baseline != projector(0.0, gates::Orientation::forward,
	                            ProjectorView::adjoint,
	                            ProjectorTransform::phase));
	CHECK(baseline != projector(0.0, gates::Orientation::forward,
	                            ProjectorView::direct,
	                            ProjectorTransform::reflection));
	auto coordinate_payload = make_coordinate_projector(4U, {0U, 3U});
	auto coordinate_content = catalog.intern(coordinate_payload);
	REQUIRE(coordinate_content);
	auto const coordinate = [&](double phase, gates::Orientation orientation,
	                            ProjectorTransform transform) {
		return coordinate_projector_application_key(*coordinate_content, phase,
		                                            orientation, transform);
	};
	auto const coordinate_baseline =
			coordinate(0.0, gates::Orientation::forward, ProjectorTransform::phase);
	CHECK(coordinate_baseline == coordinate(-0.0, gates::Orientation::forward,
	                                        ProjectorTransform::phase));
	CHECK(coordinate_baseline != coordinate(0.25, gates::Orientation::forward,
	                                        ProjectorTransform::phase));
	CHECK(coordinate_baseline != coordinate(0.0, gates::Orientation::adjoint,
	                                        ProjectorTransform::phase));
	CHECK(coordinate_baseline != coordinate(0.0, gates::Orientation::forward,
	                                        ProjectorTransform::reflection));
	CHECK(coordinate_baseline !=
	      structured_projector_application_key(
						*coordinate_content, 0.0, gates::Orientation::forward,
						ProjectorView::direct, ProjectorTransform::phase));
	auto const pauli = ApplicationKey{PauliApplicationKey{
			*content, normalized_parameter_bits(0.0), gates::Orientation::forward,
			PauliApplicationMode::string}};
	auto const inline_application = ApplicationKey{InlineApplicationKey{}};
	CHECK(pauli != inline_application);
}

TEST_CASE("Coordinate content IDs require exact structural equality",
          "[quest_executor][cache][content][coordinate]") {
	auto catalog = PreparationContentCatalog{};
	auto const first = make_coordinate_projector(8U, {0U, 1U, 4U});
	auto const equal = make_coordinate_projector(8U, {4U, 1U, 0U});
	auto const one_index = make_coordinate_projector(8U, {0U, 1U, 5U});
	auto const one_dimension = make_coordinate_projector(16U, {0U, 1U, 4U});

	auto const first_id = catalog.intern(first);
	auto const equal_id = catalog.intern(equal);
	auto const index_id = catalog.intern(one_index);
	auto const dimension_id = catalog.intern(one_dimension);
	REQUIRE(first_id);
	REQUIRE(equal_id);
	REQUIRE(index_id);
	REQUIRE(dimension_id);
	CHECK(*equal_id == *first_id);
	CHECK(*index_id != *first_id);
	CHECK(*dimension_id != *first_id);
	CHECK(testing::ContentCatalogProbe::retained_count(catalog) == 3U);
}

TEST_CASE("Coordinate digest collisions still require exact structure",
          "[quest_executor][cache][content][coordinate][collision]") {
	auto const collision =
			circuit::detail::testing::ScopedContentDigestCollision{};
	auto catalog = PreparationContentCatalog{};
	auto const first = make_coordinate_projector(8U, {0U, 1U, 4U});
	auto const unequal = make_coordinate_projector(8U, {0U, 1U, 5U});
	auto const first_id = catalog.intern(first);
	auto const unequal_id = catalog.intern(unequal);
	REQUIRE(first_id);
	REQUIRE(unequal_id);
	CHECK(*first_id != *unequal_id);
	CHECK(testing::ContentCatalogProbe::work(catalog).exact_content_comparisons ==
	      1U);
}

TEST_CASE("Coordinate aliases are retained against address reuse",
          "[quest_executor][cache][content][coordinate][lifetime]") {
	auto catalog = PreparationContentCatalog{};
	auto first = make_coordinate_projector(8U, {0U, 1U, 4U});
	auto const* first_address =
			circuit::PayloadContentAccess::content_address(first);
	auto const first_id = catalog.intern(first);
	REQUIRE(first_id);
	first = {};
	CHECK(testing::ContentCatalogProbe::retains_coordinate_alias(catalog,
	                                                             first_address));

	auto different = make_coordinate_projector(8U, {0U, 1U, 5U});
	auto const different_id = catalog.intern(different);
	REQUIRE(different_id);
	CHECK(*different_id != *first_id);
}

TEST_CASE(
		"The preparation catalog retains canonical content against address reuse",
		"[quest_executor][cache][content][lifetime]") {
	auto canonical_lifetime = std::weak_ptr<circuit::UnitaryPayload const>{};
	auto alias_lifetime = std::weak_ptr<circuit::UnitaryPayload const>{};
	{
		auto catalog = PreparationContentCatalog{};
		auto first = make_asymmetric_unitary();
		canonical_lifetime = first;
		auto const first_id = catalog.intern(first);
		REQUIRE(first_id);
		first.reset();
		CHECK_FALSE(canonical_lifetime.expired());

		auto equal = make_asymmetric_unitary();
		alias_lifetime = equal;
		auto const equal_id = catalog.intern(equal);
		REQUIRE(equal_id);
		CHECK(*equal_id == *first_id);
		equal.reset();
		CHECK_FALSE(alias_lifetime.expired());
		CHECK(testing::ContentCatalogProbe::retained_count(catalog) == 1U);
		CHECK(testing::ContentCatalogProbe::backing_blocks(catalog) > 0U);
	}
	CHECK(canonical_lifetime.expired());
	CHECK(alias_lifetime.expired());
}

TEST_CASE("The preparation catalog assigns opaque IDs in first-encounter order",
          "[quest_executor][cache][content][order]") {
	auto catalog = PreparationContentCatalog{};
	auto const first = make_asymmetric_unitary();
	auto const second = make_complex_diagonal();
	auto const equal_first = make_asymmetric_unitary();
	auto pauli = circuit::make_pauli_word("XY");
	REQUIRE(pauli);

	auto const first_id = catalog.intern(first);
	auto const second_id = catalog.intern(second);
	auto const equal_id = catalog.intern(equal_first);
	auto const third_id = catalog.intern(*pauli);
	REQUIRE(first_id);
	REQUIRE(second_id);
	REQUIRE(equal_id);
	REQUIRE(third_id);
	CHECK(ContentId{} != *first_id);
	CHECK(*equal_id == *first_id);
	CHECK(testing::ContentCatalogProbe::ordinal(*first_id) == 0U);
	CHECK(testing::ContentCatalogProbe::ordinal(*second_id) == 1U);
	CHECK(testing::ContentCatalogProbe::ordinal(*third_id) == 2U);
}

TEST_CASE("The preparation catalog fails closed at content-ID exhaustion",
          "[quest_executor][cache][content][exhaustion]") {
	auto catalog =
			PreparationContentCatalog{ContentCatalogLimits{.max_content_ids = 1U}};
	auto first = make_asymmetric_unitary();
	auto second = make_complex_diagonal();
	auto first_id = catalog.intern(first);
	REQUIRE(first_id);
	CHECK(testing::ContentCatalogProbe::ordinal(*first_id) == 0U);
	auto equal_id = catalog.intern(make_asymmetric_unitary());
	REQUIRE(equal_id);
	CHECK(*equal_id == *first_id);
	auto exhausted = catalog.intern(second);
	REQUIRE_FALSE(exhausted);
	CHECK(exhausted.error().code == ContentCatalogIssueCode::exhausted);
	CHECK(exhausted.error().current_size == 1U);
	CHECK(exhausted.error().capacity == 1U);
}

TEST_CASE("Digest collisions still require exact payload equality",
          "[quest_executor][cache][content][collision]") {
	circuit::detail::testing::ScopedContentDigestCollision collision;
	auto identity = circuit::make_unitary(Eigen::Matrix2cd::Identity());
	auto asymmetric = circuit::make_unitary(asymmetric_unitary());
	REQUIRE(identity);
	REQUIRE(asymmetric);
	FailingNativeApi api;
	auto cache = FakeNativeCache::create(api, NativeCachePlan{2U, 0U});
	REQUIRE(cache);

	auto first = cache->get_or_compile(*identity, gates::Orientation::forward);
	auto second = cache->get_or_compile(*asymmetric, gates::Orientation::forward);
	REQUIRE(first);
	REQUIRE(second);
	CHECK(first->value() != second->value());
	CHECK(cache->stats().native_matrix_compilations == 2U);
	CHECK(cache->stats().native_matrix_cache_hits == 0U);
}

TEST_CASE("Diagonal cache keys preserve identity and orientation",
          "[quest_executor][cache][diagonal]") {
	FailingNativeApi api;
	auto const payload = make_complex_diagonal();
	auto cache = FakeNativeCache::create(api, NativeCachePlan{0U, 2U});
	REQUIRE(cache);
	auto const reserved_stats = cache->stats();

	auto forward = cache->get_or_compile(payload, gates::Orientation::forward);
	auto forward_hit =
			cache->get_or_compile(payload, gates::Orientation::forward);
	auto adjoint = cache->get_or_compile(payload, gates::Orientation::adjoint);
	auto adjoint_hit =
			cache->get_or_compile(payload, gates::Orientation::adjoint);

	REQUIRE(forward);
	REQUIRE(forward_hit);
	REQUIRE(adjoint);
	REQUIRE(adjoint_hit);
	auto const forward_values = api.diag_values(cache->diagonal_at(*forward));
	auto const adjoint_values = api.diag_values(cache->diagonal_at(*adjoint));
	REQUIRE(forward_values.size() == 2U);
	REQUIRE(adjoint_values.size() == 2U);
	for (auto const index : std::views::iota(std::size_t{}, std::size_t{2U})) {
		auto const eigen_index = static_cast<Eigen::Index>(index);
		CHECK(forward_values[index] == as_qcomp(payload->value()[eigen_index]));
		CHECK(adjoint_values[index] ==
		      as_qcomp(std::conj(payload->value()[eigen_index])));
	}
	CHECK(cache->stats() ==
	      NativeMatrixCacheStats{
						.native_matrix_compilations = 2U,
						.native_matrix_cache_hits = 2U,
						.dense_native_matrices = 0U,
						.diagonal_native_matrices = 2U,
						.dense_owner_capacity_bytes =
								reserved_stats.dense_owner_capacity_bytes,
						.diagonal_owner_capacity_bytes =
								reserved_stats.diagonal_owner_capacity_bytes,
						.lookup_capacity_bytes = reserved_stats.lookup_capacity_bytes,
						.native_host_element_bytes = 2U * payload->bytes(),
						.peak_native_host_element_bytes = 2U * payload->bytes(),
						.live_native_handles = 2U,
						.overflow = false});
}

TEST_CASE("A cache hit succeeds after miss capacity is exhausted",
          "[quest_executor][cache][hit]") {
	FailingNativeApi api;
	auto const payload = make_asymmetric_unitary();
	auto cache = FakeNativeCache::create(api, NativeCachePlan{1U, 0U});
	REQUIRE(cache);
	auto compiled = cache->get_or_compile(payload, gates::Orientation::forward);
	REQUIRE(compiled);
	auto const before = cache->stats();
	NativeCacheProbe::set_logical_capacities(*cache, NativeCachePlan{}, 0U);

	auto hit = cache->get_or_compile(payload, gates::Orientation::forward);

	REQUIRE(hit);
	CHECK(hit->value() == compiled->value());
	auto expected = before;
	++expected.native_matrix_cache_hits;
	CHECK(cache->stats() == expected);
}

TEST_CASE("Equal-valued independent payloads compile once per representation",
          "[quest_executor][cache][identity]") {
	FailingNativeApi api;
	auto const first_dense = make_asymmetric_unitary();
	auto const second_dense = make_asymmetric_unitary();
	auto const first_diagonal = make_complex_diagonal();
	auto const second_diagonal = make_complex_diagonal();
	REQUIRE(first_dense.get() != second_dense.get());
	REQUIRE(first_diagonal.get() != second_diagonal.get());
	auto cache = FakeNativeCache::create(api, NativeCachePlan{2U, 2U});
	REQUIRE(cache);

	auto dense_one =
			cache->get_or_compile(first_dense, gates::Orientation::forward);
	auto dense_two =
			cache->get_or_compile(second_dense, gates::Orientation::forward);
	auto diagonal_one =
			cache->get_or_compile(first_diagonal, gates::Orientation::forward);
	auto diagonal_two =
			cache->get_or_compile(second_diagonal, gates::Orientation::forward);

	REQUIRE(dense_one);
	REQUIRE(dense_two);
	REQUIRE(diagonal_one);
	REQUIRE(diagonal_two);
	CHECK(dense_one->value() == dense_two->value());
	CHECK(diagonal_one->value() == diagonal_two->value());
	CHECK(cache->stats().native_matrix_compilations == 2U);
	CHECK(cache->stats().native_matrix_cache_hits == 2U);
}

TEST_CASE("Equal independently frozen imports retain one cache identity",
          "[quest_executor][cache][identity]") {
	auto const first_payload = make_asymmetric_unitary();
	auto const second_payload = make_asymmetric_unitary();
	REQUIRE(first_payload.get() != second_payload.get());
	auto first = circuit::freeze(
			circuit::gate(gates::DenseUnitary{{circuit::Qubit{0U}}, first_payload}),
			circuit::RegisterShape{1U});
	auto second = circuit::freeze(
			circuit::gate(gates::DenseUnitary{{circuit::Qubit{0U}}, second_payload}),
			circuit::RegisterShape{1U});
	REQUIRE(first);
	REQUIRE(second);
	auto combined = circuit::freeze(circuit::sequence(*first, *second),
	                                circuit::RegisterShape{1U});
	REQUIRE(combined);
	auto lowered = lower_program(*combined);
	REQUIRE(lowered);
	REQUIRE(lowered->payloads.size() == 2U);
	auto const& first_handle =
			std::get<circuit::UnitaryHandle>(lowered->payloads[0]);
	auto const& second_handle =
			std::get<circuit::UnitaryHandle>(lowered->payloads[1]);
	REQUIRE(first_handle.get() != second_handle.get());
	auto validated = validated_program(*lowered);
	auto plan = plan_native_cache(validated);
	REQUIRE(plan);
	CHECK(*plan == NativeCachePlan{2U, 0U});

	FailingNativeApi api;
	auto cache = FakeNativeCache::create(api, *plan);
	REQUIRE(cache);
	auto first_index =
			cache->get_or_compile(first_handle, gates::Orientation::forward);
	auto second_index =
			cache->get_or_compile(second_handle, gates::Orientation::forward);
	REQUIRE(first_index);
	REQUIRE(second_index);
	CHECK(first_index->value() == second_index->value());
	CHECK(cache->stats().native_matrix_compilations == 1U);
	CHECK(cache->stats().native_matrix_cache_hits == 1U);
}

TEST_CASE("Independent equal imports have linear catalog lookup work",
          "[quest_executor][cache][content][scaling]") {
	constexpr auto import_count = std::size_t{256U};
	auto imports = std::vector<circuit::UnitaryCircuit>{};
	imports.reserve(import_count);
	for ([[maybe_unused]] auto const index :
	     std::views::iota(std::size_t{}, import_count)) {
		auto payload = make_asymmetric_unitary();
		auto imported =
				circuit::freeze(circuit::gate(gates::DenseUnitary{{circuit::Qubit{0U}},
		                                                      std::move(payload)}),
		                    circuit::RegisterShape{1U});
		REQUIRE(imported);
		imports.push_back(std::move(*imported));
	}
	auto combined = circuit::freeze(circuit::sequence(std::move(imports)),
	                                circuit::RegisterShape{1U});
	REQUIRE(combined);
	auto lowered = lower_program(*combined);
	REQUIRE(lowered);
	REQUIRE(lowered->payloads.size() == import_count);

	FailingNativeApi api;
	auto cache = FakeNativeCache::create(api, NativeCachePlan{import_count, 0U});
	REQUIRE(cache);
	REQUIRE(cache->catalog_payloads(lowered->payloads));
	auto const work = NativeCacheProbe::content_catalog_work(*cache);
	CHECK(work.alias_index_lookups == import_count);
	CHECK(work.digest_index_lookups == import_count);
	CHECK(work.exact_content_comparisons == import_count - 1U);
	CHECK(work.alias_index_lookups + work.digest_index_lookups +
	          work.exact_content_comparisons <=
	      3U * import_count);
}

TEST_CASE("Dense cache compilation rolls back every injected failure",
          "[quest_executor][cache][failure]") {
	constexpr auto attempt_count = std::size_t{6U};
	for (auto const failure : std::views::iota(std::size_t{}, attempt_count)) {
		CAPTURE(failure);
		auto const payload = make_asymmetric_unitary();
		auto const original = payload->value();
		FailingNativeApi api{failure};
		{
			auto cache = FakeNativeCache::create(api, NativeCachePlan{1U, 0U});
			REQUIRE(cache);
			auto const reserved_stats = cache->stats();
			auto result = cache->get_or_compile(payload, gates::Orientation::forward);
			REQUIRE_FALSE(result);
			auto const operation = failure == 0U ? NativeOperation::create
			                       : failure + 1U == attempt_count
			                           ? NativeOperation::sync
			                           : NativeOperation::write;
			check_native_error(
					result.error(),
					NativeError{NativeErrorCode::operation_failed, operation,
			                NativeResourceKind::dense, failure});
			CHECK(cache->stats() == reserved_stats);
			CHECK(payload->value() == original);
			CHECK(api.counts(NativeResourceKind::dense).live == 0U);
			auto retried =
					cache->get_or_compile(payload, gates::Orientation::forward);
			REQUIRE(retried);
			CHECK(retried->value() == 0U);
			CHECK(cache->stats().native_matrix_compilations == 1U);
			CHECK(cache->stats().native_matrix_cache_hits == 0U);
		}
		auto const expected = failure == 0U ? NativeResourceCounts{1U, 1U, 0U}
		                                    : NativeResourceCounts{2U, 2U, 0U};
		CHECK(api.counts(NativeResourceKind::dense) == expected);
	}
}

TEST_CASE("Diagonal cache compilation rolls back every injected failure",
          "[quest_executor][cache][failure]") {
	constexpr auto attempt_count = std::size_t{4U};
	for (auto const failure : std::views::iota(std::size_t{}, attempt_count)) {
		CAPTURE(failure);
		auto const payload = make_complex_diagonal();
		auto const original = payload->value();
		FailingNativeApi api{failure};
		{
			auto cache = FakeNativeCache::create(api, NativeCachePlan{0U, 1U});
			REQUIRE(cache);
			auto const reserved_stats = cache->stats();
			auto result = cache->get_or_compile(payload, gates::Orientation::forward);
			REQUIRE_FALSE(result);
			auto const operation = failure == 0U ? NativeOperation::create
			                       : failure + 1U == attempt_count
			                           ? NativeOperation::sync
			                           : NativeOperation::write;
			check_native_error(
					result.error(),
					NativeError{NativeErrorCode::operation_failed, operation,
			                NativeResourceKind::diagonal, failure});
			CHECK(cache->stats() == reserved_stats);
			CHECK(payload->value() == original);
			CHECK(api.counts(NativeResourceKind::diagonal).live == 0U);
			auto retried =
					cache->get_or_compile(payload, gates::Orientation::forward);
			REQUIRE(retried);
			CHECK(retried->value() == 0U);
			CHECK(cache->stats().native_matrix_compilations == 1U);
			CHECK(cache->stats().native_matrix_cache_hits == 0U);
		}
		auto const expected = failure == 0U ? NativeResourceCounts{1U, 1U, 0U}
		                                    : NativeResourceCounts{2U, 2U, 0U};
		CHECK(api.counts(NativeResourceKind::diagonal) == expected);
	}
}

TEST_CASE("Cache teardown is reverse storage order per representation",
          "[quest_executor][cache][lifetime]") {
	auto const identity =
			circuit::make_unitary(Eigen::Matrix2cd::Identity()).value();
	auto pauli_x = Eigen::Matrix2cd{Eigen::Matrix2cd::Zero()};
	pauli_x(0, 1) = 1.0;
	pauli_x(1, 0) = 1.0;
	auto const second_dense = circuit::make_unitary(pauli_x).value();
	auto const failing_dense = make_asymmetric_unitary();
	auto const first_diagonal =
			circuit::make_diagonal(Eigen::Vector2cd::Ones()).value();
	auto const second_diagonal = make_complex_diagonal();
	constexpr auto later_create_failure = std::size_t{20U};
	FailingNativeApi api{later_create_failure};
	{
		auto cache = FakeNativeCache::create(api, NativeCachePlan{3U, 2U});
		REQUIRE(cache);
		REQUIRE(cache->get_or_compile(identity, gates::Orientation::forward));
		REQUIRE(cache->get_or_compile(second_dense, gates::Orientation::forward));
		REQUIRE(cache->get_or_compile(first_diagonal, gates::Orientation::forward));
		REQUIRE(
				cache->get_or_compile(second_diagonal, gates::Orientation::forward));
		auto failed =
				cache->get_or_compile(failing_dense, gates::Orientation::forward);
		REQUIRE_FALSE(failed);
		check_native_error(
				failed.error(),
				NativeError{NativeErrorCode::operation_failed, NativeOperation::create,
		                NativeResourceKind::dense, later_create_failure});
	}

	auto dense_ids = std::vector<std::size_t>{};
	auto diagonal_ids = std::vector<std::size_t>{};
	std::ranges::for_each(api.destroy_records(), [&](NativeDestroyRecord record) {
		(record.resource == NativeResourceKind::dense ? dense_ids : diagonal_ids)
				.push_back(record.id);
	});
	CHECK(dense_ids == std::vector<std::size_t>{2U, 1U});
	CHECK(diagonal_ids == std::vector<std::size_t>{2U, 1U});
	CHECK(api.counts(NativeResourceKind::dense) ==
	      NativeResourceCounts{2U, 2U, 0U});
	CHECK(api.counts(NativeResourceKind::diagonal) ==
	      NativeResourceCounts{2U, 2U, 0U});
}

TEST_CASE("Moved native caches transfer all ownership once",
          "[quest_executor][cache][move]") {
	FailingNativeApi api;
	auto const dense = make_asymmetric_unitary();
	auto const diagonal = make_complex_diagonal();
	{
		auto created = FakeNativeCache::create(api, NativeCachePlan{1U, 1U});
		REQUIRE(created);
		auto const dense_key =
				created->dense_application_key(dense, gates::Orientation::forward);
		REQUIRE(dense_key);
		auto dense_index =
				created->get_or_compile(dense, gates::Orientation::forward);
		REQUIRE(dense_index);
		REQUIRE(created->get_or_compile(diagonal, gates::Orientation::forward));
		auto const populated = NativeCacheProbe::storage_snapshot(*created);
		auto const populated_stats = created->stats();

		FakeNativeCache moved{std::move(*created)};

		CHECK(moved.dense_application_key(*dense_index) == *dense_key);
		CHECK(NativeCacheProbe::storage_snapshot(moved) == populated);
		auto const moved_stats = moved.stats();
		CHECK(moved_stats.dense_owner_capacity_bytes ==
		      populated_stats.dense_owner_capacity_bytes);
		CHECK(moved_stats.diagonal_owner_capacity_bytes ==
		      populated_stats.diagonal_owner_capacity_bytes);
		CHECK(moved_stats.lookup_capacity_bytes ==
		      populated_stats.lookup_capacity_bytes);
		CHECK(moved_stats.live_native_handles == 2U);

		auto const moved_from_storage =
				NativeCacheProbe::storage_snapshot(*created);
		CHECK(moved_from_storage.dense.size == 0U);
		CHECK(moved_from_storage.dense.capacity == 0U);
		CHECK(moved_from_storage.diagonal.size == 0U);
		CHECK(moved_from_storage.diagonal.capacity == 0U);
		CHECK(moved_from_storage.lookup.size == 0U);
		CHECK(moved_from_storage.lookup.capacity == 0U);

		auto const moved_from_stats = created->stats();
		CHECK(moved_from_stats.native_matrix_compilations == 0U);
		CHECK(moved_from_stats.native_matrix_cache_hits == 0U);
		CHECK(moved_from_stats.dense_native_matrices == 0U);
		CHECK(moved_from_stats.diagonal_native_matrices == 0U);
		CHECK(moved_from_stats.dense_owner_capacity_bytes == 0U);
		CHECK(moved_from_stats.diagonal_owner_capacity_bytes == 0U);
		CHECK(moved_from_stats.lookup_capacity_bytes == 0U);
		CHECK(moved_from_stats.native_host_element_bytes == 0U);
		CHECK(moved_from_stats.peak_native_host_element_bytes == 0U);
		CHECK(moved_from_stats.live_native_handles == 0U);
		CHECK_FALSE(moved_from_stats.host_arithmetic_overflow);
		CHECK_FALSE(moved_from_stats.overflow);
	}
	CHECK(api.counts(NativeResourceKind::dense) ==
	      NativeResourceCounts{1U, 1U, 0U});
	CHECK(api.counts(NativeResourceKind::diagonal) ==
	      NativeResourceCounts{1U, 1U, 0U});
}

TEST_CASE("Additive cache statistics use saturating arithmetic",
          "[quest_executor][cache][stats][boundary]") {
	constexpr auto maximum = std::numeric_limits<std::size_t>::max();
	auto const fields = std::array{
			&NativeMatrixCacheStats::native_matrix_compilations,
			&NativeMatrixCacheStats::native_matrix_cache_hits,
			&NativeMatrixCacheStats::dense_native_matrices,
			&NativeMatrixCacheStats::diagonal_native_matrices,
			&NativeMatrixCacheStats::live_native_handles,
	};
	for (auto const field : fields) {
		auto initial = NativeMatrixCacheStats{};
		initial.*field = maximum;
		auto const updated = NativeCacheProbe::add_stat(initial, field, 1U);
		CHECK(updated.*field == maximum);
		CHECK(updated.overflow);
		CHECK_FALSE(updated.host_arithmetic_overflow);
	}

	auto host_bytes = NativeMatrixCacheStats{};
	host_bytes.native_host_element_bytes = maximum;
	host_bytes = NativeCacheProbe::add_stat(
			host_bytes, &NativeMatrixCacheStats::native_host_element_bytes, 1U);
	CHECK(host_bytes.native_host_element_bytes == maximum);
	CHECK(host_bytes.overflow);
	CHECK(host_bytes.host_arithmetic_overflow);
}

TEST_CASE("Quest cache compiles exact forward and adjoint native values",
          "[quest_executor][cache][real]") {
	QuestNativeApi api;
	REQUIRE(api.environment_active());
	auto const dense = make_asymmetric_unitary();
	auto const diagonal = make_complex_diagonal();
	{
		auto cache = RealNativeCache::create(api, NativeCachePlan{2U, 2U});
		REQUIRE(cache);
		auto dense_forward =
				cache->get_or_compile(dense, gates::Orientation::forward);
		auto dense_adjoint =
				cache->get_or_compile(dense, gates::Orientation::adjoint);
		auto diagonal_forward =
				cache->get_or_compile(diagonal, gates::Orientation::forward);
		auto diagonal_adjoint =
				cache->get_or_compile(diagonal, gates::Orientation::adjoint);
		REQUIRE(dense_forward);
		REQUIRE(dense_adjoint);
		REQUIRE(diagonal_forward);
		REQUIRE(diagonal_adjoint);

		auto const& forward_matrix =
				NativeCacheProbe::dense_matrix(*cache, *dense_forward);
		auto const& adjoint_matrix =
				NativeCacheProbe::dense_matrix(*cache, *dense_adjoint);
		auto& forward_diagonal = cache->diagonal_at(*diagonal_forward);
		auto& adjoint_diagonal = cache->diagonal_at(*diagonal_adjoint);
		CHECK(forward_matrix.numQubits == 1);
		CHECK(forward_matrix.numRows == 2);
		CHECK(forward_diagonal.numElems == 2);
		for (auto const row : std::views::iota(std::size_t{}, std::size_t{2U})) {
			for (auto const column :
			     std::views::iota(std::size_t{}, std::size_t{2U})) {
				CHECK(forward_matrix.cpuElems[row][column] ==
				      as_qcomp(dense->value()(static_cast<Eigen::Index>(row),
				                              static_cast<Eigen::Index>(column))));
				CHECK(adjoint_matrix.cpuElems[row][column] ==
				      as_qcomp(
									std::conj(dense->value()(static_cast<Eigen::Index>(column),
				                                   static_cast<Eigen::Index>(row)))));
			}
		}
		for (auto const index : std::views::iota(std::size_t{}, std::size_t{2U})) {
			auto const eigen_index = static_cast<Eigen::Index>(index);
			CHECK(forward_diagonal.cpuElems[index] ==
			      as_qcomp(diagonal->value()[eigen_index]));
			CHECK(adjoint_diagonal.cpuElems[index] ==
			      as_qcomp(std::conj(diagonal->value()[eigen_index])));
		}
	}
}

}  // namespace
}  // namespace qsvt_tools::backend::quest::detail
