#pragma clang diagnostic ignored "-Wc2y-extensions"

#include <backend/quest/detail/native_api.hpp>
#include <backend/quest/detail/native_resource.hpp>

#include "support/failing_native_api.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace qsvt_tools::backend::quest::detail {
namespace {

using testing::FailingNativeApi;
using testing::FakeCompMatrix;
using testing::FakeDiagMatrix;
using testing::NativeAttemptRecord;
using testing::NativeDestroyRecord;
using testing::NativeResourceCounts;

using FakeCompOwner = UniqueNativeCompMatr<FailingNativeApi>;
using FakeDiagOwner = UniqueNativeDiagMatr<FailingNativeApi>;
using QuestCompOwner = UniqueNativeCompMatr<QuestNativeApi>;
using QuestDiagOwner = UniqueNativeDiagMatr<QuestNativeApi>;

template <class Owner>
concept CallerCanRecoverUnitaryFlagAddress = requires(Owner const& owner) {
	static_cast<int const*>(owner.unitary_flag_identity());
};

template <class Identity>
concept CallerCanBitCastUnitaryFlagAddress =
		requires(Identity identity) { std::bit_cast<int const*>(identity); };

template <class Identity>
concept CallerCanAccessUnitaryFlagAddress =
		requires(Identity identity) { identity.address_; };

struct NonConstEnvironmentApi final {
	using CompMatrix = FakeCompMatrix;
	using DiagMatrix = FakeDiagMatrix;

	[[nodiscard]] auto environment_active() noexcept -> bool;
	[[nodiscard]] auto create_comp_matrix(std::uint32_t)
			-> std::expected<CompMatrix, NativeError>;
	[[nodiscard]] auto write_comp(CompMatrix&, std::size_t, std::size_t, qcomp)
			-> std::expected<void, NativeError>;
	[[nodiscard]] auto sync_comp(CompMatrix&) -> std::expected<void, NativeError>;
	[[nodiscard]] auto comp_unitary_flag_identity(
			CompMatrix const&) const noexcept -> UnitaryFlagIdentity;
	void destroy_comp(CompMatrix&) noexcept;
	[[nodiscard]] auto create_diag_matrix(std::uint32_t)
			-> std::expected<DiagMatrix, NativeError>;
	[[nodiscard]] auto write_diag(DiagMatrix&, std::size_t, qcomp)
			-> std::expected<void, NativeError>;
	[[nodiscard]] auto sync_diag(DiagMatrix&) -> std::expected<void, NativeError>;
	void destroy_diag(DiagMatrix&) noexcept;
};

[[nodiscard]] auto fill_comp(FailingNativeApi& api, std::uint32_t qubits)
		-> std::expected<FakeCompOwner, NativeError> {
	auto owner = FakeCompOwner::create(api, qubits);
	if (!owner) {
		return std::unexpected(owner.error());
	}
	auto const dimension = std::size_t{1} << qubits;
	for (auto const row : std::views::iota(std::size_t{}, dimension)) {
		for (auto const column : std::views::iota(std::size_t{}, dimension)) {
			auto const index = row * dimension + column;
			auto written = api.write_comp(
					owner->get(), row, column,
					qcomp{static_cast<qreal>(index + 1U), -static_cast<qreal>(index)});
			if (!written) {
				return std::unexpected(written.error());
			}
		}
	}
	if (auto synced = api.sync_comp(owner->get()); !synced) {
		return std::unexpected(synced.error());
	}
	return std::move(*owner);
}

[[nodiscard]] auto fill_diag(FailingNativeApi& api, std::uint32_t qubits)
		-> std::expected<FakeDiagOwner, NativeError> {
	auto owner = FakeDiagOwner::create(api, qubits);
	if (!owner) {
		return std::unexpected(owner.error());
	}
	auto const dimension = std::size_t{1} << qubits;
	for (auto const index : std::views::iota(std::size_t{}, dimension)) {
		auto written = api.write_diag(
				owner->get(), index,
				qcomp{static_cast<qreal>(index + 1U), -static_cast<qreal>(index)});
		if (!written) {
			return std::unexpected(written.error());
		}
	}
	if (auto synced = api.sync_diag(owner->get()); !synced) {
		return std::unexpected(synced.error());
	}
	return std::move(*owner);
}

struct DenseResource final {};
struct DiagonalResource final {};

template <class Resource>
struct ResourceTraits;

template <>
struct ResourceTraits<DenseResource> final {
	using Owner = FakeCompOwner;
	inline static constexpr auto kind = NativeResourceKind::dense;

	[[nodiscard]] static auto create(FailingNativeApi& api)
			-> std::expected<Owner, NativeError> {
		return Owner::create(api, 1U);
	}
};

template <>
struct ResourceTraits<DiagonalResource> final {
	using Owner = FakeDiagOwner;
	inline static constexpr auto kind = NativeResourceKind::diagonal;

	[[nodiscard]] static auto create(FailingNativeApi& api)
			-> std::expected<Owner, NativeError> {
		return Owner::create(api, 1U);
	}
};

template <class Resource>
void check_one_destroy(FailingNativeApi const& api, std::size_t id) {
	using Traits = ResourceTraits<Resource>;
	auto const records = api.destroy_records();
	REQUIRE(records.size() == 1U);
	CHECK(records.front() == NativeDestroyRecord{Traits::kind, id});
	CHECK(api.counts(Traits::kind) == NativeResourceCounts{1U, 1U, 0U});
	CHECK_FALSE(api.destroy_trace_overflowed());
}

TEST_CASE("Native resource types expose the exact private contract",
          "[quest_executor][resources][types]") {
	STATIC_REQUIRE(
			std::same_as<std::underlying_type_t<NativeErrorCode>, std::uint8_t>);
	STATIC_REQUIRE(
			static_cast<std::uint8_t>(NativeErrorCode::environment_inactive) == 0U);
	STATIC_REQUIRE(static_cast<std::uint8_t>(NativeErrorCode::operation_failed) ==
	               1U);
	STATIC_REQUIRE(
			std::same_as<std::underlying_type_t<NativeOperation>, std::uint8_t>);
	STATIC_REQUIRE(static_cast<std::uint8_t>(NativeOperation::create) == 0U);
	STATIC_REQUIRE(static_cast<std::uint8_t>(NativeOperation::write) == 1U);
	STATIC_REQUIRE(static_cast<std::uint8_t>(NativeOperation::sync) == 2U);
	STATIC_REQUIRE(static_cast<std::uint8_t>(NativeOperation::apply) == 3U);
	STATIC_REQUIRE(
			std::same_as<std::underlying_type_t<NativeResourceKind>, std::uint8_t>);
	STATIC_REQUIRE(static_cast<std::uint8_t>(NativeResourceKind::none) == 0U);
	STATIC_REQUIRE(static_cast<std::uint8_t>(NativeResourceKind::dense) == 1U);
	STATIC_REQUIRE(static_cast<std::uint8_t>(NativeResourceKind::diagonal) == 2U);

	STATIC_REQUIRE(std::same_as<decltype(NativeError::code), NativeErrorCode>);
	STATIC_REQUIRE(
			std::same_as<decltype(NativeError::operation), NativeOperation>);
	STATIC_REQUIRE(
			std::same_as<decltype(NativeError::resource), NativeResourceKind>);
	STATIC_REQUIRE(std::same_as<decltype(NativeError::attempt_ordinal),
	                            std::optional<std::size_t>>);
	STATIC_REQUIRE(std::equality_comparable<NativeError>);

	STATIC_REQUIRE(NativeCompMatrApi<QuestNativeApi>);
	STATIC_REQUIRE(NativeDiagMatrApi<QuestNativeApi>);
	STATIC_REQUIRE(std::default_initializable<QuestNativeApi>);
	STATIC_REQUIRE(std::destructible<QuestNativeApi>);
	STATIC_REQUIRE_FALSE(std::copy_constructible<QuestNativeApi>);
	STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<QuestNativeApi>);
	STATIC_REQUIRE_FALSE(std::move_constructible<QuestNativeApi>);
	STATIC_REQUIRE_FALSE(std::is_move_assignable_v<QuestNativeApi>);
	STATIC_REQUIRE(sizeof(UnitaryFlagIdentity) <= 2U * sizeof(std::uintptr_t));
	STATIC_REQUIRE(std::equality_comparable<UnitaryFlagIdentity>);
	STATIC_REQUIRE(std::is_nothrow_copy_constructible_v<UnitaryFlagIdentity>);
	STATIC_REQUIRE(std::is_nothrow_copy_assignable_v<UnitaryFlagIdentity>);
	STATIC_REQUIRE_FALSE(std::default_initializable<UnitaryFlagIdentity>);
	STATIC_REQUIRE_FALSE(std::is_standard_layout_v<UnitaryFlagIdentity>);
	STATIC_REQUIRE_FALSE(std::is_trivially_copyable_v<UnitaryFlagIdentity>);
	STATIC_REQUIRE_FALSE(
			std::constructible_from<UnitaryFlagIdentity, int const*>);
	STATIC_REQUIRE_FALSE(std::convertible_to<UnitaryFlagIdentity, int const*>);
	STATIC_REQUIRE_FALSE(std::convertible_to<UnitaryFlagIdentity, void const*>);
	STATIC_REQUIRE_FALSE(CallerCanBitCastUnitaryFlagAddress<UnitaryFlagIdentity>);
	STATIC_REQUIRE_FALSE(CallerCanAccessUnitaryFlagAddress<UnitaryFlagIdentity>);
	STATIC_REQUIRE_FALSE(CallerCanRecoverUnitaryFlagAddress<QuestCompOwner>);
	STATIC_REQUIRE(NativeCompMatrApi<FailingNativeApi>);
	STATIC_REQUIRE(NativeDiagMatrApi<FailingNativeApi>);
	STATIC_REQUIRE(std::default_initializable<FailingNativeApi>);
	STATIC_REQUIRE(std::destructible<FailingNativeApi>);
	STATIC_REQUIRE_FALSE(std::copy_constructible<FailingNativeApi>);
	STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<FailingNativeApi>);
	STATIC_REQUIRE_FALSE(std::move_constructible<FailingNativeApi>);
	STATIC_REQUIRE_FALSE(std::is_move_assignable_v<FailingNativeApi>);
	STATIC_REQUIRE_FALSE(NativeCompMatrApi<NonConstEnvironmentApi>);
	STATIC_REQUIRE_FALSE(NativeDiagMatrApi<NonConstEnvironmentApi>);

	STATIC_REQUIRE(std::same_as<QuestNativeApi::CompMatrix, CompMatr>);
	STATIC_REQUIRE(std::same_as<QuestNativeApi::DiagMatrix, DiagMatr>);
	STATIC_REQUIRE_FALSE(
			std::same_as<QuestNativeApi::CompMatrix, QuestNativeApi::DiagMatrix>);
	STATIC_REQUIRE_FALSE(std::constructible_from<QuestNativeApi::CompMatrix,
	                                             QuestNativeApi::DiagMatrix>);
	STATIC_REQUIRE_FALSE(std::assignable_from<QuestNativeApi::CompMatrix&,
	                                          QuestNativeApi::DiagMatrix>);
	STATIC_REQUIRE_FALSE(std::same_as<FakeCompMatrix, FakeDiagMatrix>);
	STATIC_REQUIRE_FALSE(std::constructible_from<FakeCompMatrix, FakeDiagMatrix>);
	STATIC_REQUIRE_FALSE(std::assignable_from<FakeCompMatrix&, FakeDiagMatrix>);

	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<QuestNativeApi&>().create_comp_matrix(
											 1U)),
	                 std::expected<QuestNativeApi::CompMatrix, NativeError>>);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<QuestNativeApi&>().write_comp(
											 std::declval<QuestNativeApi::CompMatrix&>(), 0U, 0U,
											 qcomp{})),
	                 std::expected<void, NativeError>>);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<QuestNativeApi&>().sync_comp(
											 std::declval<QuestNativeApi::CompMatrix&>())),
	                 std::expected<void, NativeError>>);
	STATIC_REQUIRE(
			std::same_as<
					decltype(std::declval<QuestNativeApi const&>()
	                     .comp_unitary_flag_identity(
													 std::declval<QuestNativeApi::CompMatrix const&>())),
					UnitaryFlagIdentity>);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<QuestNativeApi&>().create_diag_matrix(
											 1U)),
	                 std::expected<QuestNativeApi::DiagMatrix, NativeError>>);
	STATIC_REQUIRE(std::same_as<
								 decltype(std::declval<QuestNativeApi&>().write_diag(
										 std::declval<QuestNativeApi::DiagMatrix&>(), 0U, qcomp{})),
								 std::expected<void, NativeError>>);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<QuestNativeApi&>().sync_diag(
											 std::declval<QuestNativeApi::DiagMatrix&>())),
	                 std::expected<void, NativeError>>);

	STATIC_REQUIRE_FALSE(std::copy_constructible<FakeCompOwner>);
	STATIC_REQUIRE_FALSE(std::copy_constructible<FakeDiagOwner>);
	STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<FakeCompOwner>);
	STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<FakeDiagOwner>);
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<FakeCompOwner>);
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<FakeDiagOwner>);
	STATIC_REQUIRE(std::is_nothrow_move_assignable_v<FakeCompOwner>);
	STATIC_REQUIRE(std::is_nothrow_move_assignable_v<FakeDiagOwner>);
	STATIC_REQUIRE(std::is_nothrow_destructible_v<FakeCompOwner>);
	STATIC_REQUIRE(std::is_nothrow_destructible_v<FakeDiagOwner>);
	STATIC_REQUIRE_FALSE(std::constructible_from<FakeCompOwner, FakeDiagOwner>);
	STATIC_REQUIRE_FALSE(std::constructible_from<FakeDiagOwner, FakeCompOwner>);
	STATIC_REQUIRE_FALSE(std::assignable_from<FakeCompOwner&, FakeDiagOwner>);
	STATIC_REQUIRE_FALSE(std::assignable_from<FakeDiagOwner&, FakeCompOwner>);
	STATIC_REQUIRE_FALSE(std::constructible_from<QuestCompOwner, QuestDiagOwner>);
	STATIC_REQUIRE_FALSE(std::constructible_from<QuestDiagOwner, QuestCompOwner>);
	STATIC_REQUIRE_FALSE(std::assignable_from<QuestCompOwner&, QuestDiagOwner>);
	STATIC_REQUIRE_FALSE(std::assignable_from<QuestDiagOwner&, QuestCompOwner>);
	STATIC_REQUIRE(std::same_as<decltype(std::declval<FakeCompOwner&>().get()),
	                            FakeCompMatrix&>);
	STATIC_REQUIRE(std::same_as<decltype(std::declval<FakeDiagOwner&>().get()),
	                            FakeDiagMatrix&>);
}

TEST_CASE("Unitary flag identities expose equality without their address",
          "[quest_executor][resources][identity]") {
	auto first_flag = -1;
	auto second_flag = -1;
	auto const first =
			testing::UnitaryFlagIdentityProbe::capture(std::addressof(first_flag));
	auto const first_again =
			testing::UnitaryFlagIdentityProbe::capture(std::addressof(first_flag));
	auto const second =
			testing::UnitaryFlagIdentityProbe::capture(std::addressof(second_flag));

	CHECK(first == first_again);
	CHECK_FALSE(first == second);
}

TEMPLATE_TEST_CASE("Inactive environments reject native owner creation",
                   "[quest_executor][resources][failure]",
                   DenseResource,
                   DiagonalResource) {
	using Traits = ResourceTraits<TestType>;
	FailingNativeApi api;
	api.set_environment_active(false);

	auto owner = Traits::create(api);

	REQUIRE_FALSE(owner);
	CHECK(owner.error() == NativeError{NativeErrorCode::environment_inactive,
	                                   NativeOperation::create, Traits::kind,
	                                   std::nullopt});
	CHECK(api.attempt_records().empty());
	CHECK(api.destroy_records().empty());
	CHECK(api.counts(Traits::kind) == NativeResourceCounts{});
}

TEMPLATE_TEST_CASE("Injected create failure publishes no native owner",
                   "[quest_executor][resources][failure]",
                   DenseResource,
                   DiagonalResource) {
	using Traits = ResourceTraits<TestType>;
	FailingNativeApi api{0U};

	auto owner = Traits::create(api);

	REQUIRE_FALSE(owner);
	CHECK(owner.error() == NativeError{NativeErrorCode::operation_failed,
	                                   NativeOperation::create, Traits::kind,
	                                   0U});
	CHECK(api.attempt_records().size() == 1U);
	CHECK(api.destroy_records().empty());
	CHECK(api.counts(Traits::kind) == NativeResourceCounts{});
}

TEMPLATE_TEST_CASE(
		"Engaged owners destroy after the environment becomes inactive",
		"[quest_executor][resources][lifetime]",
		DenseResource,
		DiagonalResource) {
	using Traits = ResourceTraits<TestType>;
	FailingNativeApi api;
	{
		auto owner = Traits::create(api);
		REQUIRE(owner);
		api.set_environment_active(false);
	}
	check_one_destroy<TestType>(api, 1U);
}

TEST_CASE("Dense native transaction cleans every partial failure",
          "[quest_executor][resources][failure]") {
	constexpr auto attempt_count = std::size_t{6U};
	for (auto const failure : std::views::iota(std::size_t{}, attempt_count)) {
		FailingNativeApi api{failure};
		{
			auto owner = fill_comp(api, 1U);
			REQUIRE_FALSE(owner);
			auto const operation = failure == 0U ? NativeOperation::create
			                       : failure + 1U == attempt_count
			                           ? NativeOperation::sync
			                           : NativeOperation::write;
			CHECK(owner.error() == NativeError{NativeErrorCode::operation_failed,
			                                   operation, NativeResourceKind::dense,
			                                   failure});
		}
		auto const expected_count = failure == 0U
		                                ? NativeResourceCounts{}
		                                : NativeResourceCounts{1U, 1U, 0U};
		CHECK(api.counts(NativeResourceKind::dense) == expected_count);
		CHECK(api.destroy_records().size() == (failure == 0U ? 0U : 1U));
	}
}

TEST_CASE("Diagonal native transaction cleans every partial failure",
          "[quest_executor][resources][failure]") {
	constexpr auto attempt_count = std::size_t{4U};
	for (auto const failure : std::views::iota(std::size_t{}, attempt_count)) {
		FailingNativeApi api{failure};
		{
			auto owner = fill_diag(api, 1U);
			REQUIRE_FALSE(owner);
			auto const operation = failure == 0U ? NativeOperation::create
			                       : failure + 1U == attempt_count
			                           ? NativeOperation::sync
			                           : NativeOperation::write;
			CHECK(owner.error() ==
			      NativeError{NativeErrorCode::operation_failed, operation,
			                  NativeResourceKind::diagonal, failure});
		}
		auto const expected_count = failure == 0U
		                                ? NativeResourceCounts{}
		                                : NativeResourceCounts{1U, 1U, 0U};
		CHECK(api.counts(NativeResourceKind::diagonal) == expected_count);
		CHECK(api.destroy_records().size() == (failure == 0U ? 0U : 1U));
	}
}

TEST_CASE("Successful fake transactions retain every written value",
          "[quest_executor][resources][behavior]") {
	SECTION("dense") {
		FailingNativeApi api;
		{
			auto owner = fill_comp(api, 1U);
			REQUIRE(owner);
			auto const values = api.comp_values(owner->get());
			REQUIRE(values.size() == 4U);
			CHECK(values[0] == qcomp{1.0, 0.0});
			CHECK(values[1] == qcomp{2.0, -1.0});
			CHECK(values[2] == qcomp{3.0, -2.0});
			CHECK(values[3] == qcomp{4.0, -3.0});
			auto const records = api.attempt_records();
			auto const operations =
					std::array{NativeOperation::create, NativeOperation::write,
			               NativeOperation::write,  NativeOperation::write,
			               NativeOperation::write,  NativeOperation::sync};
			REQUIRE(records.size() == operations.size());
			for (auto const index :
			     std::views::iota(std::size_t{}, operations.size())) {
				CHECK(records[index] == NativeAttemptRecord{operations[index],
				                                            NativeResourceKind::dense,
				                                            1U, index});
			}
		}
		check_one_destroy<DenseResource>(api, 1U);
	}

	SECTION("diagonal") {
		FailingNativeApi api;
		{
			auto owner = fill_diag(api, 1U);
			REQUIRE(owner);
			auto const values = api.diag_values(owner->get());
			REQUIRE(values.size() == 2U);
			CHECK(values[0] == qcomp{1.0, 0.0});
			CHECK(values[1] == qcomp{2.0, -1.0});
			auto const records = api.attempt_records();
			auto const operations =
					std::array{NativeOperation::create, NativeOperation::write,
			               NativeOperation::write, NativeOperation::sync};
			REQUIRE(records.size() == operations.size());
			for (auto const index :
			     std::views::iota(std::size_t{}, operations.size())) {
				CHECK(records[index] ==
				      NativeAttemptRecord{operations[index],
				                          NativeResourceKind::diagonal, 1U, index});
			}
		}
		check_one_destroy<DiagonalResource>(api, 1U);
	}
}

TEST_CASE("The absent native resource kind has independent zero counts",
          "[quest_executor][resources][behavior]") {
	FailingNativeApi api;
	auto owner = FakeDiagOwner::create(api, 1U);
	REQUIRE(owner);
	CHECK(api.counts(NativeResourceKind::diagonal) ==
	      NativeResourceCounts{1U, 0U, 1U});
	CHECK(api.counts(NativeResourceKind::none) == NativeResourceCounts{});
}

TEST_CASE("Fixed destroy trace overflow still completes every teardown",
          "[quest_executor][resources][lifetime]") {
	constexpr auto owner_count = std::size_t{257U};
	FailingNativeApi api;
	auto owners = std::vector<FakeDiagOwner>{};
	owners.reserve(owner_count);
	for ([[maybe_unused]] auto const index :
	     std::views::iota(std::size_t{}, owner_count)) {
		auto owner = FakeDiagOwner::create(api, 0U);
		REQUIRE(owner);
		owners.push_back(std::move(*owner));
	}
	CHECK(api.counts(NativeResourceKind::diagonal) ==
	      NativeResourceCounts{owner_count, 0U, owner_count});

	owners.clear();

	CHECK(api.destroy_records().size() == owner_count - 1U);
	CHECK(api.destroy_trace_overflowed());
	CHECK(api.counts(NativeResourceKind::diagonal) ==
	      NativeResourceCounts{owner_count, owner_count, 0U});
}

TEMPLATE_TEST_CASE("Native owner move construction transfers exact ownership",
                   "[quest_executor][resources][move]",
                   DenseResource,
                   DiagonalResource) {
	using Traits = ResourceTraits<TestType>;
	FailingNativeApi api;
	{
		auto created = Traits::create(api);
		REQUIRE(created);
		typename Traits::Owner moved{std::move(*created)};
		CHECK(api.destroy_records().empty());
		CHECK(moved.get().id == 1U);
	}
	check_one_destroy<TestType>(api, 1U);
}

TEMPLATE_TEST_CASE("Moved-from native owner destruction is empty",
                   "[quest_executor][resources][move]",
                   DenseResource,
                   DiagonalResource) {
	using Traits = ResourceTraits<TestType>;
	FailingNativeApi api;
	std::optional<typename Traits::Owner> destination;
	{
		auto source = Traits::create(api);
		REQUIRE(source);
		destination.emplace(std::move(*source));
	}
	CHECK(api.destroy_records().empty());
	CHECK(destination->get().id == 1U);
	destination.reset();
	check_one_destroy<TestType>(api, 1U);
}

TEMPLATE_TEST_CASE("Native owner same-API assignment destroys before adoption",
                   "[quest_executor][resources][move]",
                   DenseResource,
                   DiagonalResource) {
	using Traits = ResourceTraits<TestType>;
	FailingNativeApi api;
	{
		auto first_result = Traits::create(api);
		auto second_result = Traits::create(api);
		REQUIRE(first_result);
		REQUIRE(second_result);
		typename Traits::Owner first{std::move(*first_result)};
		typename Traits::Owner second{std::move(*second_result)};

		first = std::move(second);

		auto const records = api.destroy_records();
		REQUIRE(records.size() == 1U);
		CHECK(records.front() == NativeDestroyRecord{Traits::kind, 1U});
		CHECK(first.get().id == 2U);
		CHECK(api.counts(Traits::kind) == NativeResourceCounts{2U, 1U, 1U});
	}
	auto const records = api.destroy_records();
	REQUIRE(records.size() == 2U);
	CHECK(records[1] == NativeDestroyRecord{Traits::kind, 2U});
	CHECK(api.counts(Traits::kind) == NativeResourceCounts{2U, 2U, 0U});
}

TEMPLATE_TEST_CASE(
		"Native owner cross-API assignment preserves destroy routing",
		"[quest_executor][resources][move]",
		DenseResource,
		DiagonalResource) {
	using Traits = ResourceTraits<TestType>;
	FailingNativeApi first_api;
	FailingNativeApi second_api;
	{
		auto first_result = Traits::create(first_api);
		auto second_result = Traits::create(second_api);
		REQUIRE(first_result);
		REQUIRE(second_result);
		typename Traits::Owner destination{std::move(*first_result)};
		typename Traits::Owner source{std::move(*second_result)};

		destination = std::move(source);

		check_one_destroy<TestType>(first_api, 1U);
		CHECK(second_api.destroy_records().empty());
		CHECK(destination.get().id == 1U);
	}
	check_one_destroy<TestType>(second_api, 1U);
}

TEMPLATE_TEST_CASE("Native owner self-move keeps exact ownership",
                   "[quest_executor][resources][move]",
                   DenseResource,
                   DiagonalResource) {
	using Traits = ResourceTraits<TestType>;
	FailingNativeApi api;
	{
		auto result = Traits::create(api);
		REQUIRE(result);
		typename Traits::Owner owner{std::move(*result)};
		auto& same_owner = owner;

		owner = std::move(same_owner);

		CHECK(api.destroy_records().empty());
		CHECK(owner.get().id == 1U);
	}
	check_one_destroy<TestType>(api, 1U);
}

TEST_CASE("Quest native adapter creates, fills, syncs, and destroys both kinds",
          "[quest_executor][resources][real]") {
	QuestNativeApi api;
	REQUIRE(api.environment_active());

	SECTION("dense") {
		auto owner = UniqueNativeCompMatr<QuestNativeApi>::create(api, 1U);
		REQUIRE(owner);
		for (auto const row : std::views::iota(std::size_t{}, std::size_t{2U})) {
			for (auto const column :
			     std::views::iota(std::size_t{}, std::size_t{2U})) {
				auto const value = row == column ? qcomp{1.0, 0.0} : qcomp{0.0, 0.0};
				REQUIRE(api.write_comp(owner->get(), row, column, value));
			}
		}
		REQUIRE(api.sync_comp(owner->get()));
		CHECK(owner->get().cpuElems[0][0] == qcomp{1.0, 0.0});
		CHECK(owner->get().cpuElems[0][1] == qcomp{0.0, 0.0});
	}

	SECTION("diagonal") {
		auto owner = UniqueNativeDiagMatr<QuestNativeApi>::create(api, 1U);
		REQUIRE(owner);
		REQUIRE(api.write_diag(owner->get(), 0U, qcomp{1.0, 0.0}));
		REQUIRE(api.write_diag(owner->get(), 1U, qcomp{-1.0, 0.0}));
		REQUIRE(api.sync_diag(owner->get()));
		CHECK(owner->get().cpuElems[0] == qcomp{1.0, 0.0});
		CHECK(owner->get().cpuElems[1] == qcomp{-1.0, 0.0});
	}
}

}  // namespace
}  // namespace qsvt_tools::backend::quest::detail
