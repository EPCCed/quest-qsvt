#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include <backend/quest/detail/prepared_storage.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <ranges>
#include <type_traits>
#include <utility>
#include <vector>

namespace qsvt_tools::backend::quest::detail {
namespace {

struct ThreeBytes final {
	std::array<std::byte, 3U> value{};
};

struct FiveBytes final {
	std::array<std::byte, 5U> value{};
};

struct SevenBytes final {
	std::array<std::byte, 7U> value{};
};

struct ElevenBytes final {
	std::array<std::byte, 11U> value{};
};

struct ThirteenBytes final {
	std::array<std::byte, 13U> value{};
};

constexpr auto banks = std::array{
		PreparedStorageBank::bindings,
		PreparedStorageBank::metadata,
		PreparedStorageBank::targets,
		PreparedStorageBank::controls,
		PreparedStorageBank::states,
		PreparedStorageBank::structural_controls,
		PreparedStorageBank::structural_states,
		PreparedStorageBank::coordinate_cover_entries,
		PreparedStorageBank::coordinate_cover_cubes,
};

constexpr auto element_sizes = std::array{
		sizeof(std::uint8_t),  sizeof(std::uint16_t), sizeof(std::uint32_t),
		sizeof(std::uint64_t), sizeof(ThreeBytes),    sizeof(FiveBytes),
		sizeof(SevenBytes),    sizeof(ElevenBytes),   sizeof(ThirteenBytes),
};

[[nodiscard]] auto make_requests(std::size_t requested = 3U)
		-> PreparedStorageRequests {
	auto bindings = std::vector<std::uint8_t>{};
	auto metadata = std::vector<std::uint16_t>{};
	auto targets = std::vector<std::uint32_t>{};
	auto controls = std::vector<std::uint64_t>{};
	auto states = std::vector<ThreeBytes>{};
	auto structural_controls = std::vector<FiveBytes>{};
	auto structural_states = std::vector<SevenBytes>{};
	auto coordinate_cover_entries = std::vector<ElevenBytes>{};
	auto coordinate_cover_cubes = std::vector<ThirteenBytes>{};
	return make_prepared_storage_requests(
			PreparedStorageCounts{
					.bindings = requested,
					.metadata = requested,
					.targets = requested,
					.controls = requested,
					.states = requested,
					.structural_controls = requested,
					.structural_states = requested,
					.coordinate_cover_entries = requested,
					.coordinate_cover_cubes = requested,
			},
			bindings, metadata, targets, controls, states, structural_controls,
			structural_states, coordinate_cover_entries, coordinate_cover_cubes);
}

[[nodiscard]] constexpr auto expected_issue(PreparedStorageBank bank,
                                            PreparedStorageLimit limit,
                                            std::size_t requested,
                                            std::size_t element_size,
                                            std::size_t capacity)
		-> PreparedStorageIssue {
	return {
			.bank = bank,
			.limit = limit,
			.requested = requested,
			.element_size = element_size,
			.capacity = capacity,
	};
}

void check_rejected(std::expected<void, PreparedStorageIssue> const& admitted,
                    PreparedStorageIssue const& expected) {
	REQUIRE_FALSE(admitted);
	CHECK(admitted.error() == expected);
}

TEST_CASE("Prepared storage reports admission evidence by bank",
          "[quest_executor_prepared_storage][prepared_storage][evidence]") {
	auto const bindings = std::vector<std::uint8_t>{};
	auto const metadata = std::vector<std::uint16_t>{};
	auto const targets = std::vector<std::uint32_t>{};
	auto const controls = std::vector<std::uint64_t>{};
	auto const states = std::vector<ThreeBytes>{};
	auto const structural_controls = std::vector<FiveBytes>{};
	auto const structural_states = std::vector<SevenBytes>{};
	auto const coordinate_cover_entries = std::vector<ElevenBytes>{};
	auto const coordinate_cover_cubes = std::vector<ThirteenBytes>{};
	auto const requests = make_prepared_storage_requests(
			PreparedStorageCounts{
					.bindings = 3U,
					.metadata = 3U,
					.targets = 3U,
					.controls = 3U,
					.states = 3U,
					.structural_controls = 3U,
					.structural_states = 3U,
					.coordinate_cover_entries = 3U,
					.coordinate_cover_cubes = 3U,
			},
			bindings, metadata, targets, controls, states, structural_controls,
			structural_states, coordinate_cover_entries, coordinate_cover_cubes);
	auto const evidence = prepared_storage_evidence(requests);
	auto const max_elements = std::array{
			bindings.max_size(),
			metadata.max_size(),
			targets.max_size(),
			controls.max_size(),
			states.max_size(),
			structural_controls.max_size(),
			structural_states.max_size(),
			coordinate_cover_entries.max_size(),
			coordinate_cover_cubes.max_size(),
	};
	REQUIRE(evidence.size() == banks.size());
	CHECK(std::ranges::equal(
			evidence | std::views::transform(&PreparedStorageEvidence::bank), banks));
	CHECK(std::ranges::equal(
			evidence | std::views::transform(&PreparedStorageEvidence::element_size),
			element_sizes));
	CHECK(std::ranges::equal(
			evidence | std::views::transform(&PreparedStorageEvidence::max_elements),
			max_elements));
	CHECK(std::ranges::all_of(
			evidence, [](auto const& request) { return request.requested == 3U; }));
}

TEST_CASE("Prepared storage limits every bank by elements and bytes",
          "[quest_executor_prepared_storage][prepared_storage][limits]") {
	auto const requests = make_requests();

	for (auto const index : std::views::iota(std::size_t{0}, banks.size())) {
		DYNAMIC_SECTION("bank " << index) {
			auto element_limits = PreparedStorageLimits{};
			element_limits[banks[index]].elements = 2U;
			check_rejected(
					admit_prepared_storage(requests, element_limits),
					expected_issue(banks[index], PreparedStorageLimit::elements, 3U,
			                   element_sizes[index], 2U));

			auto byte_limits = PreparedStorageLimits{};
			auto const capacity = 3U * element_sizes[index] - 1U;
			byte_limits[banks[index]].bytes = capacity;
			check_rejected(admit_prepared_storage(requests, byte_limits),
			               expected_issue(banks[index], PreparedStorageLimit::bytes,
			                              3U, element_sizes[index], capacity));
		}
	}
}

TEST_CASE("Prepared storage rejects the first exceeded limit",
          "[quest_executor_prepared_storage][prepared_storage][precedence]") {
	auto const requests = make_requests();

	for (auto const first_failure :
	     std::views::iota(std::size_t{0}, banks.size())) {
		DYNAMIC_SECTION("first failing bank " << first_failure) {
			auto limits = PreparedStorageLimits{};
			std::ranges::for_each(banks | std::views::drop(first_failure),
			                      [&](auto bank) { limits[bank].elements = 0U; });
			check_rejected(
					admit_prepared_storage(requests, limits),
					expected_issue(banks[first_failure], PreparedStorageLimit::elements,
			                   3U, element_sizes[first_failure], 0U));
		}
	}

	auto same_bank_limits = PreparedStorageLimits{};
	same_bank_limits[PreparedStorageBank::bindings] = {
			.elements = 2U,
			.bytes = 0U,
	};
	check_rejected(admit_prepared_storage(requests, same_bank_limits),
	               expected_issue(PreparedStorageBank::bindings,
	                              PreparedStorageLimit::elements, 3U,
	                              sizeof(std::uint8_t), 2U));

	auto cross_bank_limits = PreparedStorageLimits{};
	cross_bank_limits[PreparedStorageBank::bindings].bytes = 2U;
	cross_bank_limits[PreparedStorageBank::metadata].elements = 0U;
	check_rejected(
			admit_prepared_storage(requests, cross_bank_limits),
			expected_issue(PreparedStorageBank::bindings, PreparedStorageLimit::bytes,
	                   3U, sizeof(std::uint8_t), 2U));
}

TEST_CASE("Prepared storage accepts boundaries and rejects byte overflow",
          "[quest_executor_prepared_storage][prepared_storage][boundaries]") {
	auto const requests = make_requests();
	auto limits = PreparedStorageLimits{};
	for (auto const index : std::views::iota(std::size_t{0}, banks.size())) {
		limits[banks[index]] = {
				.elements = 3U,
				.bytes = 3U * element_sizes[index],
		};
	}
	CHECK(admit_prepared_storage(requests, limits));

	auto zero_limits = PreparedStorageLimits{};
	std::ranges::for_each(banks, [&](auto bank) {
		zero_limits[bank] = {.elements = 0U, .bytes = 0U};
	});
	CHECK(admit_prepared_storage(make_requests(0U), zero_limits));

	auto vector_limited = make_requests(0U);
	vector_limited.controls =
			make_prepared_storage_request<PreparedStorageBank::controls,
	                                  std::uint64_t>(4U, 3U);
	check_rejected(admit_prepared_storage(vector_limited),
	               expected_issue(PreparedStorageBank::controls,
	                              PreparedStorageLimit::elements, 4U,
	                              sizeof(std::uint64_t), 3U));

	constexpr auto maximum = std::numeric_limits<std::size_t>::max();
	constexpr auto overflow_request = maximum / sizeof(ThreeBytes) + 1U;
	auto overflowing = make_requests(0U);
	overflowing.states =
			make_prepared_storage_request<PreparedStorageBank::states, ThreeBytes>(
					overflow_request, maximum);
	check_rejected(
			admit_prepared_storage(overflowing),
			expected_issue(PreparedStorageBank::states, PreparedStorageLimit::bytes,
	                   overflow_request, sizeof(ThreeBytes), maximum));
}

}  // namespace
}  // namespace qsvt_tools::backend::quest::detail
