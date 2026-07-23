#include "detail/native_api.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <utility>

namespace qsvt_tools::backend::quest::detail {

auto QuestNativeApi::environment_active() const noexcept -> bool {
	return isQuESTEnvInit() != 0;
}

void QuestNativeApi::set_lifetime_observer(
		NativeLifetimeObserverRef observer) noexcept {
	lifetime_observer_ = observer;
}

auto QuestNativeApi::create_comp_matrix(std::uint32_t qubits)
		-> std::expected<CompMatrix, NativeError> {
	// The preparation boundary rejects arities above INT_MAX before calling this
	// source-private adapter.
	assert(std::in_range<int>(qubits));
	auto matrix = createCompMatr(static_cast<int>(qubits));
	lifetime_observer_.observe_created(NativeResourceKind::dense);
	return matrix;
}

auto QuestNativeApi::write_comp(CompMatrix& matrix,
                                std::size_t row,
                                std::size_t column,
                                qcomp value)
		-> std::expected<void, NativeError> {
	matrix.cpuElems[row][column] = value;
	return {};
}

auto QuestNativeApi::sync_comp(CompMatrix& matrix)
		-> std::expected<void, NativeError> {
	syncCompMatr(matrix);
	return {};
}

auto QuestNativeApi::comp_unitary_flag_identity(
		CompMatrix const& matrix) const noexcept -> UnitaryFlagIdentity {
	return UnitaryFlagIdentity{matrix.isApproxUnitary};
}

void QuestNativeApi::invalidate_comp_unitary(CompMatrix& matrix) noexcept {
	assert(matrix.isApproxUnitary != nullptr);
	*matrix.isApproxUnitary = -1;
}

void QuestNativeApi::destroy_comp(CompMatrix& matrix) noexcept {
	destroyCompMatr(matrix);
	lifetime_observer_.observe_destroyed(NativeResourceKind::dense);
}

auto QuestNativeApi::create_diag_matrix(std::uint32_t qubits)
		-> std::expected<DiagMatrix, NativeError> {
	// The preparation boundary rejects arities above INT_MAX before calling this
	// source-private adapter.
	assert(std::in_range<int>(qubits));
	auto matrix = createDiagMatr(static_cast<int>(qubits));
	lifetime_observer_.observe_created(NativeResourceKind::diagonal);
	return matrix;
}

auto QuestNativeApi::write_diag(DiagMatrix& matrix,
                                std::size_t index,
                                qcomp value)
		-> std::expected<void, NativeError> {
	matrix.cpuElems[index] = value;
	return {};
}

auto QuestNativeApi::sync_diag(DiagMatrix& matrix)
		-> std::expected<void, NativeError> {
	syncDiagMatr(matrix);
	return {};
}

void QuestNativeApi::destroy_diag(DiagMatrix& matrix) noexcept {
	destroyDiagMatr(matrix);
	lifetime_observer_.observe_destroyed(NativeResourceKind::diagonal);
}

}  // namespace qsvt_tools::backend::quest::detail
