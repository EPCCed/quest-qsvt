#pragma once

#include "isometry_projector.hpp"
#include "transform_native.hpp"

#include <circuit/payloads.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <ranges>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {

[[nodiscard]] constexpr auto projector_storage_bytes(
		std::size_t elements) noexcept -> std::size_t {
	return elements > std::numeric_limits<std::size_t>::max() / sizeof(qcomp)
	           ? std::numeric_limits<std::size_t>::max()
	           : elements * sizeof(qcomp);
}

[[nodiscard]] constexpr auto square_projector_storage_bytes(
		std::size_t dimension) noexcept -> std::size_t {
	return dimension != 0U &&
	               dimension > std::numeric_limits<std::size_t>::max() / dimension
	           ? std::numeric_limits<std::size_t>::max()
	           : projector_storage_bytes(dimension * dimension);
}

enum class LogicalProjectorStorage : std::uint8_t {
	coordinate_diagonal,
	isometry_dense,
	dense_fallback,
};

template <NativeDiagMatrApi Api>
[[nodiscard]] auto compile_coordinate_projector(
		Api& api,
		circuit::CoordinateProjector const& projector)
		-> std::expected<UniqueNativeDiagMatr<Api>, NativeError> {
	auto const arity =
			static_cast<std::uint32_t>(std::countr_zero(projector.dimension));
	auto owner = UniqueNativeDiagMatr<Api>::create(api, arity);
	if (!owner) {
		return std::unexpected(owner.error());
	}
	auto selected = std::vector<bool>(projector.dimension, false);
	for (auto const index : projector.basis_indices) {
		selected[index] = true;
	}
	for (auto const index :
	     std::views::iota(std::size_t{}, projector.dimension)) {
		if (auto written =
		        api.write_diag(owner->get(), index,
		                       selected[index] ? qcomp{1.0, 0.0} : qcomp{0.0, 0.0});
		    !written) {
			return std::unexpected(written.error());
		}
	}
	if (auto synchronized = api.sync_diag(owner->get()); !synchronized) {
		return std::unexpected(synchronized.error());
	}
	return std::move(*owner);
}

template <NativeCompMatrApi Api>
[[nodiscard]] auto compile_dense_projector(Api& api,
                                           Eigen::MatrixXcd const& projector)
		-> std::expected<UniqueNativeCompMatr<Api>, NativeError> {
	auto const arity = static_cast<std::uint32_t>(
			std::countr_zero(static_cast<std::size_t>(projector.rows())));
	auto owner = UniqueNativeCompMatr<Api>::create(api, arity);
	if (!owner) {
		return std::unexpected(owner.error());
	}
	for (auto const row : std::views::iota(Eigen::Index{}, projector.rows())) {
		for (auto const column :
		     std::views::iota(Eigen::Index{}, projector.cols())) {
			auto const value = projector(row, column);
			if (auto written =
			        api.write_comp(owner->get(), static_cast<std::size_t>(row),
			                       static_cast<std::size_t>(column),
			                       qcomp{value.real(), value.imag()});
			    !written) {
				return std::unexpected(written.error());
			}
		}
	}
	if (auto synchronized = api.sync_comp(owner->get()); !synchronized) {
		return std::unexpected(synchronized.error());
	}
	api.invalidate_comp_unitary(owner->get());
	return std::move(*owner);
}

/**
 * One identity-keyed logical projector prepared without changing its semantic
 * representation. Coordinate descriptors retain O(N) diagonal storage;
 * isometry and dense descriptors use the explicit O(N^2) fallbacks.
 */
template <TransformNativeApi Api>
class PreparedLogicalProjector final {
 public:
	using DiagonalOwner = UniqueNativeDiagMatr<Api>;
	using DenseOwner = UniqueNativeCompMatr<Api>;
	using Owner = std::variant<DiagonalOwner, DenseOwner>;

	[[nodiscard]] static auto prepare(Api& api,
	                                  circuit::ProjectorHandle descriptor)
			-> std::expected<PreparedLogicalProjector, NativeError> {
		return std::visit(
				[&](auto const& projector)
						-> std::expected<PreparedLogicalProjector, NativeError> {
					using Projector = std::remove_cvref_t<decltype(projector)>;
					if constexpr (std::same_as<Projector, circuit::CoordinateProjector>) {
						auto owner = compile_coordinate_projector(api, projector);
						if (!owner)
							return std::unexpected(owner.error());
						return PreparedLogicalProjector{
								std::move(descriptor), Owner{std::move(*owner)},
								LogicalProjectorStorage::coordinate_diagonal,
								projector_storage_bytes(projector.dimension)};
					} else if constexpr (std::same_as<Projector,
			                                      circuit::IsometryProjector>) {
						auto owner =
								compile_isometry_projector(api, projector.isometry->value());
						if (!owner)
							return std::unexpected(owner.error());
						auto const dimension =
								static_cast<std::size_t>(projector.isometry->value().rows());
						return PreparedLogicalProjector{
								std::move(descriptor), Owner{std::move(*owner)},
								LogicalProjectorStorage::isometry_dense,
								square_projector_storage_bytes(dimension)};
					} else {
						auto owner =
								compile_dense_projector(api, projector.projector->value());
						if (!owner)
							return std::unexpected(owner.error());
						auto const dimension =
								static_cast<std::size_t>(projector.projector->value().rows());
						return PreparedLogicalProjector{
								std::move(descriptor), Owner{std::move(*owner)},
								LogicalProjectorStorage::dense_fallback,
								square_projector_storage_bytes(dimension)};
					}
				},
				*descriptor);
	}

	PreparedLogicalProjector(PreparedLogicalProjector&&) noexcept = default;
	auto operator=(PreparedLogicalProjector&&) noexcept
			-> PreparedLogicalProjector& = default;
	PreparedLogicalProjector(PreparedLogicalProjector const&) = delete;
	auto operator=(PreparedLogicalProjector const&)
			-> PreparedLogicalProjector& = delete;

	[[nodiscard]] auto descriptor() const noexcept
			-> circuit::ProjectorHandle const& {
		return descriptor_;
	}
	[[nodiscard]] auto storage() const noexcept -> LogicalProjectorStorage {
		return storage_;
	}
	[[nodiscard]] auto host_element_bytes() const noexcept -> std::size_t {
		return host_element_bytes_;
	}

	[[nodiscard]] auto apply(Api& api,
	                         Qureg qureg,
	                         std::span<int> ancillas,
	                         std::span<int> states,
	                         std::span<int> query)
			-> std::expected<void, NativeError> {
		if (!ancillas.empty()) {
			if (auto applied = api.apply_basis_projector(qureg, ancillas, states);
			    !applied) {
				return std::unexpected(applied.error());
			}
		}
		return std::visit(
				[&](auto const& owner) -> std::expected<void, NativeError> {
					using OwnerType = std::remove_cvref_t<decltype(owner)>;
					if constexpr (std::same_as<OwnerType, DiagonalOwner>) {
						return api.left_apply_diag(qureg, query, owner.get());
					} else {
						return api.left_apply_comp(qureg, query, owner.get());
					}
				},
				owner_);
	}

 private:
	PreparedLogicalProjector(circuit::ProjectorHandle descriptor,
	                         Owner owner,
	                         LogicalProjectorStorage storage,
	                         std::size_t host_element_bytes) noexcept
			: descriptor_{std::move(descriptor)},
				owner_{std::move(owner)},
				storage_{storage},
				host_element_bytes_{host_element_bytes} {}

	circuit::ProjectorHandle descriptor_;
	Owner owner_;
	LogicalProjectorStorage storage_{};
	std::size_t host_element_bytes_{};
};

/**
 * Project only one outer-control branch and commit the recombined state after
 * every fallible native operation succeeds. The outer control is deliberately
 * separate from the logical layout ancillas.
 */
enum class BranchTransactionStep : std::uint8_t {
	active_snapshot,
	inactive_snapshot,
	active_selection,
	logical_projection,
	inactive_selection,
	recombination,
	commit,
};

[[nodiscard]] constexpr auto to_string(BranchTransactionStep step) noexcept
		-> std::string_view {
	switch (step) {
		case BranchTransactionStep::active_snapshot:
			return "active snapshot";
		case BranchTransactionStep::inactive_snapshot:
			return "inactive snapshot";
		case BranchTransactionStep::active_selection:
			return "active selection";
		case BranchTransactionStep::logical_projection:
			return "logical projection";
		case BranchTransactionStep::inactive_selection:
			return "inactive selection";
		case BranchTransactionStep::recombination:
			return "recombination";
		case BranchTransactionStep::commit:
			return "commit";
	}
	return "unknown branch transaction step";
}

struct BranchTransactionError final {
	BranchTransactionStep step{};
	NativeError cause{};
};

template <BranchNativeApi Api>
[[nodiscard]] auto apply_branch_preserving_logical_projector(
		Api& api,
		PreparedLogicalProjector<Api>& projector,
		Qureg target,
		Qureg active_scratch,
		Qureg inactive_scratch,
		int outer_qubit,
		bool active_state,
		std::span<int> ancillas,
		std::span<int> states,
		std::span<int> query) -> std::expected<void, BranchTransactionError> {
	if (auto cloned = api.clone_statevector(active_scratch, target); !cloned) {
		return std::unexpected(BranchTransactionError{
				.step = BranchTransactionStep::active_snapshot,
				.cause = cloned.error(),
		});
	}
	if (auto cloned = api.clone_statevector(inactive_scratch, target); !cloned) {
		return std::unexpected(BranchTransactionError{
				.step = BranchTransactionStep::inactive_snapshot,
				.cause = cloned.error(),
		});
	}
	auto outer = std::array{outer_qubit};
	auto active = std::array{active_state ? 1 : 0};
	auto inactive = std::array{active_state ? 0 : 1};
	if (auto selected = api.apply_basis_projector(active_scratch, outer, active);
	    !selected) {
		return std::unexpected(BranchTransactionError{
				.step = BranchTransactionStep::active_selection,
				.cause = selected.error(),
		});
	}
	if (auto projected =
	        projector.apply(api, active_scratch, ancillas, states, query);
	    !projected) {
		return std::unexpected(BranchTransactionError{
				.step = BranchTransactionStep::logical_projection,
				.cause = projected.error(),
		});
	}
	if (auto selected =
	        api.apply_basis_projector(inactive_scratch, outer, inactive);
	    !selected) {
		return std::unexpected(BranchTransactionError{
				.step = BranchTransactionStep::inactive_selection,
				.cause = selected.error(),
		});
	}
	auto coefficients = std::array{qcomp{1.0, 0.0}, qcomp{1.0, 0.0}};
	auto components = std::array{inactive_scratch, active_scratch};
	if (auto recombined = api.weighted_sum_statevectors(active_scratch,
	                                                    coefficients, components);
	    !recombined) {
		return std::unexpected(BranchTransactionError{
				.step = BranchTransactionStep::recombination,
				.cause = recombined.error(),
		});
	}
	if (auto committed = api.clone_statevector(target, active_scratch);
	    !committed) {
		return std::unexpected(BranchTransactionError{
				.step = BranchTransactionStep::commit,
				.cause = committed.error(),
		});
	}
	return {};
}

}  // namespace qsvt_tools::backend::quest::detail
