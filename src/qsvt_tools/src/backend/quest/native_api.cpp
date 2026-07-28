#include "detail/native_api.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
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

auto QuestNativeApi::apply_basis_projector(Qureg qureg,
                                           std::span<int> qubits,
                                           std::span<int> states)
		-> std::expected<void, NativeError> {
	if (!environment_active()) {
		return std::unexpected(NativeError{
				.code = NativeErrorCode::environment_inactive,
				.operation = NativeOperation::apply,
				.resource = NativeResourceKind::none,
		});
	}
	assert(!qubits.empty());
	assert(qubits.size() == states.size());
	leftapplyMultiQubitProjector(qureg, qubits.data(), states.data(),
	                             static_cast<int>(qubits.size()));
	return {};
}

auto QuestNativeApi::left_apply_comp(Qureg qureg,
                                     std::span<int> targets,
                                     CompMatrix const& matrix)
		-> std::expected<void, NativeError> {
	if (!environment_active()) {
		return std::unexpected(NativeError{
				.code = NativeErrorCode::environment_inactive,
				.operation = NativeOperation::apply,
				.resource = NativeResourceKind::dense,
		});
	}
	assert(!targets.empty());
	leftapplyCompMatr(qureg, targets.data(), static_cast<int>(targets.size()),
	                  matrix);
	return {};
}

auto QuestNativeApi::left_apply_diag(Qureg qureg,
                                     std::span<int> targets,
                                     DiagMatrix const& matrix)
		-> std::expected<void, NativeError> {
	if (!environment_active()) {
		return std::unexpected(NativeError{
				.code = NativeErrorCode::environment_inactive,
				.operation = NativeOperation::apply,
				.resource = NativeResourceKind::diagonal,
		});
	}
	assert(!targets.empty());
	leftapplyDiagMatr(qureg, targets.data(), static_cast<int>(targets.size()),
	                  matrix);
	return {};
}

auto QuestNativeApi::total_probability(Qureg qureg)
		-> std::expected<double, NativeError> {
	if (!environment_active()) {
		return std::unexpected(NativeError{
				.code = NativeErrorCode::environment_inactive,
				.operation = NativeOperation::probability,
				.resource = NativeResourceKind::none,
		});
	}
	return static_cast<double>(calcTotalProb(qureg));
}

auto QuestNativeApi::scale_statevector(Qureg qureg, double factor)
		-> std::expected<void, NativeError> {
	if (!environment_active()) {
		return std::unexpected(NativeError{
				.code = NativeErrorCode::environment_inactive,
				.operation = NativeOperation::scale,
				.resource = NativeResourceKind::none,
		});
	}
	auto coefficient = qcomp{factor, 0.0};
	setQuregToWeightedSum(qureg, &coefficient, &qureg, 1);
	return {};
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
