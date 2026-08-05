#pragma once

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <ranges>
#include <type_traits>
#include <utility>

namespace qsvt_tools::backend::quest::detail {

enum class PreparedStorageBank : std::uint8_t {
	bindings,
	metadata,
	targets,
	controls,
	states,
	structural_controls,
	structural_states,
	coordinate_cover_entries,
	coordinate_cover_cubes,
};

enum class PreparedStorageLimit : std::uint8_t { elements, bytes };

struct PreparedStorageIssue final {
	PreparedStorageBank bank{};
	PreparedStorageLimit limit{};
	std::size_t requested{};
	std::size_t element_size{};
	std::size_t capacity{};
	auto operator==(PreparedStorageIssue const&) const -> bool = default;
};

struct PreparedStorageCapacity final {
	std::size_t elements{std::numeric_limits<std::size_t>::max()};
	std::size_t bytes{std::numeric_limits<std::size_t>::max()};
	auto operator==(PreparedStorageCapacity const&) const -> bool = default;
};

inline constexpr auto prepared_storage_bank_count = std::size_t{9U};

struct PreparedStorageLimits final {
	std::array<PreparedStorageCapacity, prepared_storage_bank_count> by_bank{};

	[[nodiscard]] constexpr auto operator[](PreparedStorageBank bank) noexcept
			-> PreparedStorageCapacity& {
		return by_bank[std::to_underlying(bank)];
	}

	[[nodiscard]] constexpr auto operator[](PreparedStorageBank bank)
			const noexcept -> PreparedStorageCapacity const& {
		return by_bank[std::to_underlying(bank)];
	}

	auto operator==(PreparedStorageLimits const&) const -> bool = default;
};

template <PreparedStorageBank Bank>
struct PreparedStorageRequest final {
	static constexpr auto bank = Bank;
	std::size_t requested{};
	std::size_t element_size{};
	std::size_t max_elements{};
	auto operator==(PreparedStorageRequest const&) const -> bool = default;
};

struct PreparedStorageCounts final {
	std::size_t bindings{};
	std::size_t metadata{};
	std::size_t targets{};
	std::size_t controls{};
	std::size_t states{};
	std::size_t structural_controls{};
	std::size_t structural_states{};
	std::size_t coordinate_cover_entries{};
	std::size_t coordinate_cover_cubes{};
	auto operator==(PreparedStorageCounts const&) const -> bool = default;
};

struct PreparedStorageRequests final {
	PreparedStorageRequest<PreparedStorageBank::bindings> bindings{};
	PreparedStorageRequest<PreparedStorageBank::metadata> metadata{};
	PreparedStorageRequest<PreparedStorageBank::targets> targets{};
	PreparedStorageRequest<PreparedStorageBank::controls> controls{};
	PreparedStorageRequest<PreparedStorageBank::states> states{};
	PreparedStorageRequest<PreparedStorageBank::structural_controls>
			structural_controls{};
	PreparedStorageRequest<PreparedStorageBank::structural_states>
			structural_states{};
	PreparedStorageRequest<PreparedStorageBank::coordinate_cover_entries>
			coordinate_cover_entries{};
	PreparedStorageRequest<PreparedStorageBank::coordinate_cover_cubes>
			coordinate_cover_cubes{};
	auto operator==(PreparedStorageRequests const&) const -> bool = default;
};

struct PreparedStorageEvidence final {
	PreparedStorageBank bank{};
	std::size_t requested{};
	std::size_t element_size{};
	std::size_t max_elements{};
	auto operator==(PreparedStorageEvidence const&) const -> bool = default;
};

template <PreparedStorageBank Bank, class Value>
	requires std::is_object_v<Value>
[[nodiscard]] constexpr auto make_prepared_storage_request(
		std::size_t requested,
		std::size_t max_elements) noexcept -> PreparedStorageRequest<Bank> {
	return {
			.requested = requested,
			.element_size = sizeof(Value),
			.max_elements = max_elements,
	};
}

template <class Storage>
concept PreparedStorageContainer = requires(Storage const& storage) {
	typename Storage::value_type;
	{ storage.max_size() } -> std::convertible_to<std::size_t>;
};

struct UnboundedPreparedStorage final {
	using value_type = std::byte;
	[[nodiscard]] static constexpr auto max_size() noexcept -> std::size_t {
		return std::numeric_limits<std::size_t>::max();
	}
};

template <PreparedStorageBank Bank, PreparedStorageContainer Storage>
[[nodiscard]] constexpr auto make_prepared_storage_request(
		Storage const& storage,
		std::size_t requested) noexcept(noexcept(storage.max_size()))
		-> PreparedStorageRequest<Bank> {
	return make_prepared_storage_request<Bank, typename Storage::value_type>(
			requested, static_cast<std::size_t>(storage.max_size()));
}

template <PreparedStorageContainer Bindings,
          PreparedStorageContainer Metadata,
          PreparedStorageContainer Targets,
          PreparedStorageContainer Controls,
          PreparedStorageContainer States,
          PreparedStorageContainer StructuralControls,
          PreparedStorageContainer StructuralStates,
          PreparedStorageContainer CoordinateCoverEntries,
          PreparedStorageContainer CoordinateCoverCubes>
[[nodiscard]] constexpr auto make_prepared_storage_requests(
		PreparedStorageCounts requested,
		Bindings const& bindings,
		Metadata const& metadata,
		Targets const& targets,
		Controls const& controls,
		States const& states,
		StructuralControls const& structural_controls,
		StructuralStates const& structural_states,
		CoordinateCoverEntries const& coordinate_cover_entries,
		CoordinateCoverCubes const&
				coordinate_cover_cubes) noexcept(noexcept(bindings.max_size()) &&
                                         noexcept(metadata.max_size()) &&
                                         noexcept(targets.max_size()) &&
                                         noexcept(controls.max_size()) &&
                                         noexcept(states.max_size()) &&
                                         noexcept(
																						 structural_controls.max_size()) &&
                                         noexcept(
																						 structural_states.max_size()) &&
                                         noexcept(coordinate_cover_entries
                                                      .max_size()) &&
                                         noexcept(
																						 coordinate_cover_cubes.max_size()))
		-> PreparedStorageRequests {
	return {
			.bindings = make_prepared_storage_request<PreparedStorageBank::bindings>(
					bindings, requested.bindings),
			.metadata = make_prepared_storage_request<PreparedStorageBank::metadata>(
					metadata, requested.metadata),
			.targets = make_prepared_storage_request<PreparedStorageBank::targets>(
					targets, requested.targets),
			.controls = make_prepared_storage_request<PreparedStorageBank::controls>(
					controls, requested.controls),
			.states = make_prepared_storage_request<PreparedStorageBank::states>(
					states, requested.states),
			.structural_controls = make_prepared_storage_request<
					PreparedStorageBank::structural_controls>(
					structural_controls, requested.structural_controls),
			.structural_states =
					make_prepared_storage_request<PreparedStorageBank::structural_states>(
							structural_states, requested.structural_states),
			.coordinate_cover_entries = make_prepared_storage_request<
					PreparedStorageBank::coordinate_cover_entries>(
					coordinate_cover_entries, requested.coordinate_cover_entries),
			.coordinate_cover_cubes = make_prepared_storage_request<
					PreparedStorageBank::coordinate_cover_cubes>(
					coordinate_cover_cubes, requested.coordinate_cover_cubes),
	};
}

template <PreparedStorageContainer Bindings,
          PreparedStorageContainer Metadata,
          PreparedStorageContainer Targets,
          PreparedStorageContainer Controls,
          PreparedStorageContainer States,
          PreparedStorageContainer StructuralControls,
          PreparedStorageContainer StructuralStates>
[[nodiscard]] constexpr auto make_prepared_storage_requests(
		PreparedStorageCounts requested,
		Bindings const& bindings,
		Metadata const& metadata,
		Targets const& targets,
		Controls const& controls,
		States const& states,
		StructuralControls const& structural_controls,
		StructuralStates const& structural_states) -> PreparedStorageRequests {
	return make_prepared_storage_requests(
			requested, bindings, metadata, targets, controls, states,
			structural_controls, structural_states, UnboundedPreparedStorage{},
			UnboundedPreparedStorage{});
}

template <PreparedStorageBank Bank>
[[nodiscard]] constexpr auto storage_evidence(
		PreparedStorageRequest<Bank> request) noexcept -> PreparedStorageEvidence {
	return {
			.bank = Bank,
			.requested = request.requested,
			.element_size = request.element_size,
			.max_elements = request.max_elements,
	};
}

[[nodiscard]] constexpr auto prepared_storage_evidence(
		PreparedStorageRequests const& requests) noexcept
		-> std::array<PreparedStorageEvidence, prepared_storage_bank_count> {
	return {
			storage_evidence(requests.bindings),
			storage_evidence(requests.metadata),
			storage_evidence(requests.targets),
			storage_evidence(requests.controls),
			storage_evidence(requests.states),
			storage_evidence(requests.structural_controls),
			storage_evidence(requests.structural_states),
			storage_evidence(requests.coordinate_cover_entries),
			storage_evidence(requests.coordinate_cover_cubes),
	};
}

namespace prepared_storage_detail {

[[nodiscard]] constexpr auto admission_issue(
		PreparedStorageEvidence request,
		PreparedStorageCapacity limits) noexcept
		-> std::optional<PreparedStorageIssue> {
	auto const element_capacity = std::min(request.max_elements, limits.elements);
	if (request.requested > element_capacity) {
		return PreparedStorageIssue{
				.bank = request.bank,
				.limit = PreparedStorageLimit::elements,
				.requested = request.requested,
				.element_size = request.element_size,
				.capacity = element_capacity,
		};
	}
	auto const maximum = std::numeric_limits<std::size_t>::max();
	if (request.requested > maximum / request.element_size ||
	    request.requested * request.element_size > limits.bytes) {
		return PreparedStorageIssue{
				.bank = request.bank,
				.limit = PreparedStorageLimit::bytes,
				.requested = request.requested,
				.element_size = request.element_size,
				.capacity = limits.bytes,
		};
	}
	return std::nullopt;
}

}  // namespace prepared_storage_detail

[[nodiscard]] constexpr auto admit_prepared_storage(
		PreparedStorageRequests const& requests,
		PreparedStorageLimits const& limits = {}) noexcept
		-> std::expected<void, PreparedStorageIssue> {
	auto const evidence = prepared_storage_evidence(requests);
	auto issues = evidence | std::views::transform([&](auto const& request) {
									return prepared_storage_detail::admission_issue(
											request, limits[request.bank]);
								});
	auto const rejected = std::ranges::find_if(
			issues, [](auto const& issue) { return issue.has_value(); });
	if (rejected != std::ranges::end(issues)) {
		return std::unexpected(**rejected);
	}
	return {};
}

}  // namespace qsvt_tools::backend::quest::detail
