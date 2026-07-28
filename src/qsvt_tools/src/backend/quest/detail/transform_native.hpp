#pragma once

#include "native_api.hpp"

#include <concepts>
#include <expected>
#include <span>

namespace qsvt_tools::backend::quest::detail {

template <class Api>
concept TransformNativeApi =
		NativeCompMatrApi<Api> && NativeDiagMatrApi<Api> &&
		requires(Api& api,
             Qureg qureg,
             std::span<int> qubits,
             std::span<int> states,
             typename Api::CompMatrix const& matrix,
             typename Api::DiagMatrix const& diagonal,
             double factor) {
			{
				api.apply_basis_projector(qureg, qubits, states)
			} -> std::same_as<std::expected<void, NativeError>>;
			{
				api.left_apply_comp(qureg, qubits, matrix)
			} -> std::same_as<std::expected<void, NativeError>>;
			{
				api.left_apply_diag(qureg, qubits, diagonal)
			} -> std::same_as<std::expected<void, NativeError>>;
			{
				api.total_probability(qureg)
			} -> std::same_as<std::expected<double, NativeError>>;
			{
				api.scale_statevector(qureg, factor)
			} -> std::same_as<std::expected<void, NativeError>>;
		};

template <class Api>
concept BranchNativeApi =
		TransformNativeApi<Api> && requires(Api& api,
                                        Qureg destination,
                                        Qureg source,
                                        std::span<qcomp> coefficients,
                                        std::span<Qureg> components) {
			{
				api.clone_statevector(destination, source)
			} -> std::same_as<std::expected<void, NativeError>>;
			{
				api.weighted_sum_statevectors(destination, coefficients, components)
			} -> std::same_as<std::expected<void, NativeError>>;
		};

template <TransformNativeApi Api>
[[nodiscard]] auto apply_logical_projector(
		Api& api,
		Qureg qureg,
		std::span<int> ancillas,
		std::span<int> states,
		std::span<int> query,
		typename Api::CompMatrix const& projector)
		-> std::expected<void, NativeError> {
	if (!ancillas.empty()) {
		if (auto applied = api.apply_basis_projector(qureg, ancillas, states);
		    !applied) {
			return std::unexpected(applied.error());
		}
	}
	return api.left_apply_comp(qureg, query, projector);
}

template <TransformNativeApi Api>
[[nodiscard]] auto read_total_probability(Api& api, Qureg qureg)
		-> std::expected<double, NativeError> {
	return api.total_probability(qureg);
}

template <TransformNativeApi Api>
[[nodiscard]] auto scale_by_recorded_probability(Api& api,
                                                 Qureg qureg,
                                                 double factor)
		-> std::expected<void, NativeError> {
	return api.scale_statevector(qureg, factor);
}

static_assert(TransformNativeApi<QuestNativeApi>);
static_assert(BranchNativeApi<QuestNativeApi>);

}  // namespace qsvt_tools::backend::quest::detail
