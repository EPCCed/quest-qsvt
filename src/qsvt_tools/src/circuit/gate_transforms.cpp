#include "detail.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <deque>
#include <limits>
#include <numbers>
#include <ranges>
#include <unordered_map>
#include <unordered_set>

namespace qsvt_tools::circuit {
namespace {

template <typename Node>
auto node_handle(Node node) -> CircuitNodeHandle {
	return std::make_shared<CircuitNode const>(
			CircuitNode{CircuitNodeValue{std::move(node)}});
}

auto empty_handle() -> CircuitNodeHandle {
	static auto const empty = node_handle(EmptyNode{});
	return empty;
}

auto finite_matrix(Eigen::MatrixXcd const& matrix) -> bool {
	return matrix.array().isFinite().all();
}

auto valid_dense_payload(MatrixPayloadHandle const& payload) -> bool {
	if (!payload || payload->value.rows() <= 0 ||
	    payload->value.rows() != payload->value.cols()) {
		return false;
	}
	auto const rows = static_cast<std::uint64_t>(payload->value.rows());
	return std::has_single_bit(rows) && finite_matrix(payload->value);
}

auto unique_nonnegative(std::span<int const> qubits) -> bool {
	if (!std::ranges::all_of(qubits, [](int qubit) { return qubit >= 0; })) {
		return false;
	}
	auto sorted = std::vector<int>(qubits.begin(), qubits.end());
	std::ranges::sort(sorted);
	return std::ranges::adjacent_find(sorted) == sorted.end();
}

auto relative_unitarity_defect(Eigen::MatrixXcd const& matrix) -> double {
	auto const identity =
			Eigen::MatrixXcd::Identity(matrix.rows(), matrix.cols());
	auto const defect = (matrix.adjoint() * matrix - identity).norm();
	return defect / std::max(1.0, identity.norm());
}

auto relative_isometry_defect(Eigen::MatrixXcd const& isometry) -> double {
	auto const identity =
			Eigen::MatrixXcd::Identity(isometry.cols(), isometry.cols());
	return (isometry.adjoint() * isometry - identity).norm() /
	       std::max(1.0, identity.norm());
}

auto valid_projector_descriptor(ProjectorDescriptorHandle const& descriptor,
                                std::size_t target_count) -> bool {
	if (!descriptor || target_count >= std::numeric_limits<std::size_t>::digits) {
		return false;
	}
	auto const dimension = std::size_t{1} << target_count;
	return std::visit(
			[=](auto const& projector) {
				using projector_type = std::remove_cvref_t<decltype(projector)>;
				if constexpr (std::same_as<projector_type, CoordinateProjector>) {
					if (projector.dimension != dimension ||
			        projector.basis_indices.empty() ||
			        !std::ranges::all_of(
									projector.basis_indices,
									[=](std::size_t index) { return index < dimension; })) {
						return false;
					}
					auto indices = projector.basis_indices;
					std::ranges::sort(indices);
					return std::ranges::adjacent_find(indices) == indices.end();
				} else if constexpr (std::same_as<projector_type, IsometryProjector>) {
					if (!projector.isometry) {
						return false;
					}
					auto const& isometry = projector.isometry->value;
					return isometry.rows() == static_cast<Eigen::Index>(dimension) &&
			           isometry.cols() > 0 && isometry.cols() <= isometry.rows() &&
			           finite_matrix(isometry) &&
			           relative_isometry_defect(isometry) <= 1e-10;
				} else {
					if (!projector.projector) {
						return false;
					}
					auto const& matrix = projector.projector->value;
					if (matrix.rows() != static_cast<Eigen::Index>(dimension) ||
			        matrix.cols() != matrix.rows() || !finite_matrix(matrix)) {
						return false;
					}
					auto const scale = std::max(1.0, matrix.norm());
					auto const hermiticity = (matrix - matrix.adjoint()).norm() / scale;
					auto const idempotence = (matrix * matrix - matrix).norm() / scale;
					return hermiticity <= 1e-10 && idempotence <= 1e-10;
				}
			},
			descriptor->value);
}

auto validate_gate(gates::QuantumGate const& gate)
		-> std::expected<void, CircuitBuildError> {
	return std::visit(
			[](auto const& operation) -> std::expected<void, CircuitBuildError> {
				auto const targets = operation.target_qubits();
				if (!unique_nonnegative(targets)) {
					return std::unexpected(CircuitBuildError::DuplicateQubit);
				}

				if constexpr (std::derived_from<
													std::remove_cvref_t<decltype(operation)>,
													gates::ControlledGateOperation>) {
					auto const controls = operation.control_qubits();
					if (!unique_nonnegative(controls)) {
						return std::unexpected(CircuitBuildError::DuplicateQubit);
					}
					if (std::ranges::any_of(controls, [&](int control) {
								return std::ranges::find(targets, control) != targets.end();
							})) {
						return std::unexpected(
								CircuitBuildError::OverlappingControlsAndTargets);
					}
				}

				using operation_type = std::remove_cvref_t<decltype(operation)>;
				if constexpr (std::same_as<operation_type,
		                               gates::StateControlledUnitaryOperation>) {
					auto const controls = operation.control_qubits();
					auto const states = operation.control_states();
					if (controls.size() != states.size()) {
						return std::unexpected(CircuitBuildError::MismatchedControlState);
					}
					if (!std::ranges::all_of(
									states, [](int state) { return state == 0 || state == 1; })) {
						return std::unexpected(CircuitBuildError::InvalidControlState);
					}
					auto const& matrix = operation.unitary();
					auto const dimension =
							static_cast<Eigen::Index>(std::size_t{1} << targets.size());
					if (matrix.rows() != dimension || matrix.cols() != dimension) {
						return std::unexpected(CircuitBuildError::InvalidMatrixDimension);
					}
					if (relative_unitarity_defect(matrix) > 1e-10) {
						return std::unexpected(CircuitBuildError::NonUnitaryMatrix);
					}
				} else if constexpr (std::same_as<
																 operation_type,
																 gates::StateControlledReflectionOperation>) {
					auto const controls = operation.control_qubits();
					auto const states = operation.control_states();
					if (controls.size() != states.size()) {
						return std::unexpected(CircuitBuildError::MismatchedControlState);
					}
					if (!std::ranges::all_of(
									states, [](int state) { return state == 0 || state == 1; })) {
						return std::unexpected(CircuitBuildError::InvalidControlState);
					}
					auto const& isometry = operation.isometry();
					auto const rows =
							static_cast<Eigen::Index>(std::size_t{1} << targets.size());
					if (isometry.rows() != rows || isometry.cols() <= 0 ||
			        !finite_matrix(isometry)) {
						return std::unexpected(CircuitBuildError::InvalidIsometry);
					}
					auto const identity =
							Eigen::MatrixXcd::Identity(isometry.cols(), isometry.cols());
					auto const defect =
							(isometry.adjoint() * isometry - identity).norm() /
							std::max(1.0, identity.norm());
					if (defect > 1e-10) {
						return std::unexpected(CircuitBuildError::InvalidIsometry);
					}
				} else if constexpr (std::same_as<operation_type,
		                                      gates::ProjectorPhaseOperation> ||
		                         std::same_as<
																 operation_type,
																 gates::ProjectorReflectionOperation>) {
					auto const controls = operation.control_qubits();
					auto const& states = operation.control_states();
					if (controls.size() != states.size()) {
						return std::unexpected(CircuitBuildError::MismatchedControlState);
					}
					if (!std::ranges::all_of(
									states, [](int state) { return state == 0 || state == 1; })) {
						return std::unexpected(CircuitBuildError::InvalidControlState);
					}
					if (!valid_projector_descriptor(operation.projector(),
			                                    operation.target_qubits().size())) {
						return std::unexpected(CircuitBuildError::InvalidProjector);
					}
					if constexpr (std::same_as<operation_type,
			                               gates::ProjectorPhaseOperation>) {
						if (!std::isfinite(operation.phase())) {
							return std::unexpected(CircuitBuildError::InvalidProjector);
						}
					}
				}
				return {};
			},
			gate);
}

auto payloads_of(gates::QuantumGate const& gate)
		-> std::vector<MatrixPayloadHandle> {
	return std::visit(
			[](auto const& operation) -> std::vector<MatrixPayloadHandle> {
				using operation_type = std::remove_cvref_t<decltype(operation)>;
				if constexpr (std::same_as<operation_type,
		                               gates::StateControlledUnitaryOperation> ||
		                  std::same_as<operation_type,
		                               gates::StateControlledReflectionOperation>) {
					return {operation.matrix_payload()};
				} else if constexpr (std::same_as<operation_type,
		                                      gates::ProjectorPhaseOperation> ||
		                         std::same_as<
																 operation_type,
																 gates::ProjectorReflectionOperation>) {
					return std::visit(
							[](auto const& descriptor) -> std::vector<MatrixPayloadHandle> {
								using descriptor_type =
										std::remove_cvref_t<decltype(descriptor)>;
								if constexpr (std::same_as<descriptor_type,
				                                   CoordinateProjector>) {
									return {};
								} else if constexpr (std::same_as<descriptor_type,
				                                          IsometryProjector>) {
									return {descriptor.isometry};
								} else {
									return {descriptor.projector};
								}
							},
							operation.projector()->value);
				}
				return {};
			},
			gate);
}

struct TraversalFrame {
	CircuitNodeHandle node;
	int shift = 0;
	std::vector<int> controls;
	std::vector<int> states;
	bool adjoint = false;
};

auto occupied_qubits(CircuitNodeHandle const& root) -> std::vector<int> {
	std::vector<int> occupied;
	std::vector<std::pair<CircuitNodeHandle, int>> stack{{root, 0}};
	while (!stack.empty()) {
		auto [node, shift] = std::move(stack.back());
		stack.pop_back();
		std::visit(
				[&](auto const& value) {
					using node_type = std::remove_cvref_t<decltype(value)>;
					if constexpr (std::same_as<node_type, GateNode>) {
						std::visit(
								[&](auto const& operation) {
									auto add = [&](int qubit) {
										occupied.push_back(qubit + shift);
									};
									std::ranges::for_each(operation.target_qubits(), add);
									if constexpr (std::derived_from<
																		std::remove_cvref_t<decltype(operation)>,
																		gates::ControlledGateOperation>) {
										std::ranges::for_each(operation.control_qubits(), add);
									}
								},
								value.gate);
					} else if constexpr (std::same_as<node_type, SequenceNode>) {
						std::ranges::for_each(value.children, [&](auto const& child) {
							stack.emplace_back(child, shift);
						});
					} else if constexpr (std::same_as<node_type, AdjointNode>) {
						stack.emplace_back(value.child, shift);
					} else if constexpr (std::same_as<node_type, ShiftedNode>) {
						stack.emplace_back(value.child, shift + value.offset);
					} else if constexpr (std::same_as<node_type, ControlledNode>) {
						std::ranges::transform(value.control_qubits,
				                           std::back_inserter(occupied),
				                           [=](int qubit) { return qubit + shift; });
						stack.emplace_back(value.child, shift);
					}
				},
				node->value);
	}
	std::ranges::sort(occupied);
	occupied.erase(std::unique(occupied.begin(), occupied.end()), occupied.end());
	return occupied;
}

auto shifted_controls(std::span<int const> controls, int offset)
		-> std::vector<int> {
	std::vector<int> shifted(controls.size());
	std::ranges::transform(controls, shifted.begin(),
	                       [offset](int qubit) { return qubit + offset; });
	return shifted;
}

auto append_values(std::vector<int> lhs, std::span<int const> rhs)
		-> std::vector<int> {
	lhs.insert(lhs.end(), rhs.begin(), rhs.end());
	return lhs;
}

auto inverse_sqrt_swap_payload() -> MatrixPayloadHandle const& {
	static auto const payload = [] {
		auto const plus = std::complex<double>{0.5, -0.5};
		auto const minus = std::complex<double>{0.5, 0.5};
		Eigen::Matrix4cd matrix = Eigen::Matrix4cd::Zero();
		matrix(0, 0) = 1.0;
		matrix(1, 1) = plus;
		matrix(1, 2) = minus;
		matrix(2, 1) = minus;
		matrix(2, 2) = plus;
		matrix(3, 3) = 1.0;
		return std::make_shared<MatrixPayload const>(
				MatrixPayload{std::move(matrix)});
	}();
	return payload;
}

auto adjointed_dense_gate(gates::QuantumGate gate, bool adjoint)
		-> gates::QuantumGate {
	if (!adjoint) {
		return gate;
	}
	return std::visit(
			[](auto const& operation) -> gates::QuantumGate {
				using operation_type = std::remove_cvref_t<decltype(operation)>;
				if constexpr (std::same_as<operation_type,
		                               gates::StateControlledUnitaryOperation>) {
					return gates::StateControlledUnitaryOperation(
							operation.control_qubits(), operation.control_states(),
							operation.target_qubits(), operation.matrix_payload(),
							!operation.conjugate_transpose());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::RGateOperation>) {
					return gates::RGateOperation(operation.target_qubits().front(),
			                                 operation.theta(), -operation.lambda(),
			                                 -operation.phi());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::ControlledRGateOperation>) {
					return gates::ControlledRGateOperation(
							operation.target_qubits().front(), operation.control_qubits(),
							operation.theta(), -operation.lambda(), -operation.phi());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::PhaseOperation>) {
					return gates::MultiQubitPhaseShiftOperation(operation.target_qubits(),
			                                                -std::numbers::pi / 2.0);
				} else if constexpr (std::same_as<operation_type,
		                                      gates::TGateOperation>) {
					return gates::MultiQubitPhaseShiftOperation(operation.target_qubits(),
			                                                -std::numbers::pi / 4.0);
				} else if constexpr (std::same_as<operation_type,
		                                      gates::ControlledPhaseOperation>) {
					return gates::ControlledDiagonalMatrixOperation(
							operation.control_qubits(), operation.target_qubits(),
							(Eigen::Vector2cd{} << std::complex<double>{1.0, 0.0},
			         std::exp(std::complex<double>{0.0, -std::numbers::pi / 2.0}))
									.finished());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::ControlledTGateOperation>) {
					return gates::ControlledDiagonalMatrixOperation(
							operation.control_qubits(), operation.target_qubits(),
							(Eigen::Vector2cd{} << std::complex<double>{1.0, 0.0},
			         std::exp(std::complex<double>{0.0, -std::numbers::pi / 4.0}))
									.finished());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::RotateXOperation>) {
					return gates::RotateXOperation(operation.target_qubits().front(),
			                                   -operation.angle());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::RotateYOperation>) {
					return gates::RotateYOperation(operation.target_qubits().front(),
			                                   -operation.angle());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::RotateZOperation>) {
					return gates::RotateZOperation(operation.target_qubits().front(),
			                                   -operation.angle());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::RotateAroundAxisOperation>) {
					return gates::RotateAroundAxisOperation(
							operation.target_qubits().front(), -operation.angle(),
							operation.axis());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::ControlledRotateXOperation>) {
					return gates::ControlledRotateXOperation(
							operation.target_qubits().front(), operation.control_qubits(),
							-operation.angle());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::ControlledRotateYOperation>) {
					return gates::ControlledRotateYOperation(
							operation.target_qubits().front(), operation.control_qubits(),
							-operation.angle());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::ControlledRotateZOperation>) {
					return gates::ControlledRotateZOperation(
							operation.target_qubits().front(), operation.control_qubits(),
							-operation.angle());
				} else if constexpr (std::same_as<
																 operation_type,
																 gates::ControlledAxisRotationOperation>) {
					return gates::ControlledAxisRotationOperation(
							operation.target_qubits().front(), operation.control_qubits(),
							-operation.angle(), operation.axis());
				} else if constexpr (std::same_as<
																 operation_type,
																 gates::MultiQubitPhaseShiftOperation>) {
					return gates::MultiQubitPhaseShiftOperation(operation.target_qubits(),
			                                                -operation.angle());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::PhaseGadgetOperation>) {
					return gates::PhaseGadgetOperation(operation.target_qubits(),
			                                       -operation.angle());
				} else if constexpr (std::same_as<
																 operation_type,
																 gates::ControlledPhaseGadgetOperation>) {
					return gates::ControlledPhaseGadgetOperation(
							operation.control_qubits(), operation.target_qubits(),
							-operation.angle());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::PauliGadgetOperation>) {
					return gates::PauliGadgetOperation(operation.paulis(),
			                                       operation.target_qubits(),
			                                       -operation.angle());
				} else if constexpr (std::same_as<
																 operation_type,
																 gates::ControlledPauliGadgetOperation>) {
					return gates::ControlledPauliGadgetOperation(
							operation.control_qubits(), operation.paulis(),
							operation.target_qubits(), -operation.angle());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::DiagonalMatrixOperation>) {
					return gates::DiagonalMatrixOperation(
							operation.target_qubits(), operation.diagonal().conjugate());
				} else if constexpr (std::same_as<
																 operation_type,
																 gates::ControlledDiagonalMatrixOperation>) {
					return gates::ControlledDiagonalMatrixOperation(
							operation.control_qubits(), operation.target_qubits(),
							operation.diagonal().conjugate());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::ProjectorPhaseOperation>) {
					return gates::ProjectorPhaseOperation(
							operation.control_qubits(), operation.control_states(),
							operation.target_qubits(), operation.projector(),
							-operation.phase());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::SqrtSwapOperation>) {
					return gates::StateControlledUnitaryOperation(
							{}, {}, operation.target_qubits(), inverse_sqrt_swap_payload());
				} else if constexpr (std::same_as<operation_type,
		                                      gates::ControlledSqrtSwapOperation>) {
					return gates::StateControlledUnitaryOperation(
							operation.control_qubits(),
							std::vector<int>(operation.control_qubits().size(), 1),
							operation.target_qubits(), inverse_sqrt_swap_payload());
				} else {
					// Pauli gates, Hadamards, swaps, reflections and projectors are
			    // Hermitian.
					return operation;
				}
			},
			std::move(gate));
}

struct NativeMatrixKey {
	MatrixPayload const* payload = nullptr;
	bool adjoint = false;

	auto operator==(NativeMatrixKey const&) const -> bool = default;
};

struct NativeMatrixKeyHash {
	auto operator()(NativeMatrixKey const& key) const noexcept -> std::size_t {
		auto const pointer_hash = std::hash<MatrixPayload const*>{}(key.payload);
		return pointer_hash ^ (static_cast<std::size_t>(key.adjoint) << 1U);
	}
};

class ExecutionContext {
 public:
	ExecutionContext() = default;
	ExecutionContext(ExecutionContext const&) = delete;
	auto operator=(ExecutionContext const&) -> ExecutionContext& = delete;

	~ExecutionContext() {
		std::ranges::for_each(native_matrices_,
		                      [](CompMatr matrix) { destroyCompMatr(matrix); });
		if (scratch_.has_value()) {
			destroyCompMatr(*scratch_);
		}
	}

	auto matrix(MatrixPayloadHandle const& payload, bool adjoint) -> CompMatr {
		auto const key = NativeMatrixKey{payload.get(), adjoint};
		if (auto const found = cache_.find(key); found != cache_.end()) {
			++stats_.native_matrix_cache_hits;
			return native_matrices_[found->second];
		}

		auto const num_qubits = static_cast<int>(
				std::countr_zero(static_cast<std::uint64_t>(payload->value.rows())));
		auto native = createCompMatr(num_qubits);
		for (Eigen::Index row = 0; row < payload->value.rows(); ++row) {
			for (Eigen::Index col = 0; col < payload->value.cols(); ++col) {
				native.cpuElems[row][col] = adjoint
				                                ? std::conj(payload->value(col, row))
				                                : payload->value(row, col);
			}
		}
		syncCompMatr(native);
		cache_.emplace(key, native_matrices_.size());
		native_matrices_.push_back(native);
		++stats_.native_matrix_compilations;
		return native;
	}

	void apply(Qureg& qureg,
	           gates::StateControlledUnitaryOperation const& operation) {
		auto native =
				matrix(operation.matrix_payload(), operation.conjugate_transpose());
		auto const controls = operation.control_qubits();
		auto const states = operation.control_states();
		auto const targets = operation.target_qubits();
		if (controls.empty()) {
			applyCompMatr(qureg, targets, native);
		} else {
			applyMultiStateControlledCompMatr(qureg, controls, states, targets,
			                                  native);
		}
	}

	void apply(Qureg& qureg, gates::ProjectorPhaseOperation const& operation) {
		std::visit(
				[&](auto const& projector) {
					using projector_type = std::remove_cvref_t<decltype(projector)>;
					if constexpr (std::same_as<projector_type, CoordinateProjector>) {
						apply_coordinate_projector_phase(qureg, operation, projector);
					} else {
						fill_structured_scratch(projector, operation.phase(), false);
						apply_scratch(qureg, operation.control_qubits(),
				                  operation.control_states(),
				                  operation.target_qubits());
					}
				},
				operation.projector()->value);
	}

	void apply(Qureg& qureg,
	           gates::ProjectorReflectionOperation const& operation) {
		std::visit(
				[&](auto const& projector) {
					using projector_type = std::remove_cvref_t<decltype(projector)>;
					if constexpr (std::same_as<projector_type, CoordinateProjector>) {
						apply_coordinate_reflection(qureg, operation, projector);
					} else {
						fill_structured_scratch(projector, 0.0, true);
						apply_scratch(qureg, operation.control_qubits(),
				                  operation.control_states(),
				                  operation.target_qubits());
					}
				},
				operation.projector()->value);
	}

	[[nodiscard]] auto stats() const -> CircuitExecutionStats { return stats_; }

 private:
	static auto diagonal(std::complex<double> zero, std::complex<double> one)
			-> CompMatr1 {
		CompMatr1 matrix{};
		matrix.numQubits = 1;
		matrix.numRows = 2;
		matrix.elems[0][0] = zero;
		matrix.elems[0][1] = 0.0;
		matrix.elems[1][0] = 0.0;
		matrix.elems[1][1] = one;
		return matrix;
	}

	static void apply_conditioned_diagonal(Qureg& qureg,
	                                       std::vector<int> const& controls,
	                                       std::vector<int> const& states,
	                                       int target,
	                                       CompMatr1 matrix) {
		if (controls.empty()) {
			applyCompMatr1(qureg, target, matrix);
		} else {
			applyMultiStateControlledCompMatr1(qureg, controls, states, target,
			                                   matrix);
		}
	}

	static auto target_bit(std::size_t basis_index, std::size_t position) -> int {
		return static_cast<int>((basis_index >> position) & std::size_t{1});
	}

	template <typename Operation>
	static void apply_selected_coordinate_phase(
			Qureg& qureg,
			Operation const& operation,
			CoordinateProjector const& projector,
			std::complex<double> phase) {
		auto const& targets = operation.target_qubits();
		if (targets.empty()) {
			return;
		}
		auto const pivot_position = targets.size() - 1U;
		auto const pivot = targets[pivot_position];
		std::ranges::for_each(projector.basis_indices, [&](std::size_t index) {
			auto controls = operation.control_qubits();
			auto states = operation.control_states();
			for (std::size_t position = 0; position < pivot_position; ++position) {
				controls.push_back(targets[position]);
				states.push_back(target_bit(index, position));
			}
			auto const matrix = target_bit(index, pivot_position) == 0
			                        ? diagonal(phase, 1.0)
			                        : diagonal(1.0, phase);
			apply_conditioned_diagonal(qureg, controls, states, pivot, matrix);
		});
	}

	static void apply_coordinate_projector_phase(
			Qureg& qureg,
			gates::ProjectorPhaseOperation const& operation,
			CoordinateProjector const& projector) {
		if (operation.target_qubits().empty()) {
			return;
		}
		auto const negative =
				std::exp(std::complex<double>{0.0, -operation.phase()});
		auto const relative =
				std::exp(std::complex<double>{0.0, 2.0 * operation.phase()});
		apply_conditioned_diagonal(
				qureg, operation.control_qubits(), operation.control_states(),
				operation.target_qubits().front(), diagonal(negative, negative));
		apply_selected_coordinate_phase(qureg, operation, projector, relative);
	}

	static void apply_coordinate_reflection(
			Qureg& qureg,
			gates::ProjectorReflectionOperation const& operation,
			CoordinateProjector const& projector) {
		if (operation.target_qubits().empty()) {
			return;
		}
		// 2P-I is a global -1 followed by a -1 phase on P.
		apply_conditioned_diagonal(
				qureg, operation.control_qubits(), operation.control_states(),
				operation.target_qubits().front(), diagonal(-1.0, -1.0));
		apply_selected_coordinate_phase(qureg, operation, projector, -1.0);
	}

	void ensure_scratch(std::size_t num_qubits) {
		if (scratch_.has_value() && scratch_qubits_ == num_qubits) {
			return;
		}
		if (scratch_.has_value()) {
			destroyCompMatr(*scratch_);
		}
		scratch_ = createCompMatr(static_cast<int>(num_qubits));
		scratch_qubits_ = num_qubits;
		++stats_.scratch_allocations;
		auto const dimension = std::size_t{1} << num_qubits;
		stats_.peak_scratch_bytes = std::max(stats_.peak_scratch_bytes,
		                                     dimension * dimension * sizeof(qcomp));
	}

	static auto projector_element(IsometryProjector const& projector,
	                              Eigen::Index row,
	                              Eigen::Index col) -> std::complex<double> {
		auto const& isometry = projector.isometry->value;
		return (isometry.row(row) * isometry.row(col).adjoint())(0, 0);
	}

	static auto projector_element(DenseProjector const& projector,
	                              Eigen::Index row,
	                              Eigen::Index col) -> std::complex<double> {
		return projector.projector->value(row, col);
	}

	template <typename Projector>
	void fill_structured_scratch(Projector const& projector,
	                             double phase,
	                             bool reflection) {
		auto const dimension = [&] {
			if constexpr (std::same_as<Projector, IsometryProjector>) {
				return projector.isometry->value.rows();
			} else {
				return projector.projector->value.rows();
			}
		}();
		ensure_scratch(static_cast<std::size_t>(
				std::countr_zero(static_cast<std::uint64_t>(dimension))));
		auto const positive = std::exp(std::complex<double>{0.0, phase});
		auto const negative = std::conj(positive);
		for (Eigen::Index row = 0; row < dimension; ++row) {
			for (Eigen::Index col = 0; col < dimension; ++col) {
				auto const projector_value = projector_element(projector, row, col);
				if (reflection) {
					(*scratch_).cpuElems[row][col] =
							2.0 * projector_value - (row == col ? 1.0 : 0.0);
				} else {
					(*scratch_).cpuElems[row][col] =
							negative * (row == col ? 1.0 : 0.0) +
							(positive - negative) * projector_value;
				}
			}
		}
		syncCompMatr(*scratch_);
	}

	void apply_scratch(Qureg& qureg,
	                   std::vector<int> const& controls,
	                   std::vector<int> const& states,
	                   std::vector<int> const& targets) {
		if (controls.empty()) {
			applyCompMatr(qureg, targets, *scratch_);
		} else {
			applyMultiStateControlledCompMatr(qureg, controls, states, targets,
			                                  *scratch_);
		}
	}

	std::unordered_map<NativeMatrixKey, std::size_t, NativeMatrixKeyHash> cache_;
	std::vector<CompMatr> native_matrices_;
	std::optional<CompMatr> scratch_;
	std::size_t scratch_qubits_ = 0;
	CircuitExecutionStats stats_{};
};

}  // namespace

auto make_matrix_payload(Eigen::MatrixXcd matrix)
		-> std::expected<MatrixPayloadHandle, CircuitBuildError> {
	if (matrix.rows() <= 0 || matrix.rows() != matrix.cols()) {
		return std::unexpected(CircuitBuildError::InvalidMatrixDimension);
	}
	auto const rows = static_cast<std::uint64_t>(matrix.rows());
	if (!std::has_single_bit(rows)) {
		return std::unexpected(CircuitBuildError::InvalidMatrixDimension);
	}
	if (!finite_matrix(matrix)) {
		return std::unexpected(CircuitBuildError::InvalidMatrix);
	}
	return std::make_shared<MatrixPayload const>(
			MatrixPayload{std::move(matrix)});
}

Circuit::Circuit() : root_(empty_handle()) {}

auto Circuit::from_gate(gates::QuantumGate gate)
		-> std::expected<Circuit, CircuitBuildError> {
	auto const invalid_unitary_payload = std::visit(
			[](auto const& operation) {
				using operation_type = std::remove_cvref_t<decltype(operation)>;
				if constexpr (std::same_as<operation_type,
		                               gates::StateControlledUnitaryOperation>) {
					return !valid_dense_payload(operation.matrix_payload());
				}
				return false;
			},
			gate);
	if (invalid_unitary_payload) {
		return std::unexpected(CircuitBuildError::InvalidMatrix);
	}
	if (auto validation = validate_gate(gate); !validation) {
		return std::unexpected(validation.error());
	}
	return Circuit{node_handle(GateNode{std::move(gate)})};
}

auto Circuit::from_children(std::vector<CircuitNodeHandle> children)
		-> std::expected<Circuit, CircuitBuildError> {
	if (children.empty()) {
		return Circuit{};
	}
	if (children.size() == 1U) {
		return Circuit{std::move(children.front())};
	}
	return Circuit{node_handle(SequenceNode{std::move(children)})};
}

auto Circuit::adjoint() const -> Circuit {
	return Circuit{node_handle(AdjointNode{root_}), gqsvt_layout_};
}

auto Circuit::shifted(int offset) const -> Circuit {
	if (offset == 0) {
		return *this;
	}
	auto layout = gqsvt_layout_ ? std::optional{gqsvt_layout_->shifted(offset)}
	                            : std::nullopt;
	return Circuit{node_handle(ShiftedNode{root_, offset}), std::move(layout)};
}

auto Circuit::controlled(std::vector<int> control_qubits,
                         std::vector<int> control_states) const
		-> std::expected<Circuit, CircuitBuildError> {
	if (control_qubits.size() != control_states.size()) {
		return std::unexpected(CircuitBuildError::MismatchedControlState);
	}
	if (!std::ranges::all_of(
					control_states, [](int state) { return state == 0 || state == 1; })) {
		return std::unexpected(CircuitBuildError::InvalidControlState);
	}
	if (!unique_nonnegative(control_qubits)) {
		return std::unexpected(CircuitBuildError::DuplicateQubit);
	}
	auto const occupied = occupied_qubits(root_);
	if (std::ranges::any_of(control_qubits, [&](int control) {
				return std::ranges::binary_search(occupied, control);
			})) {
		return std::unexpected(CircuitBuildError::OverlappingControlsAndTargets);
	}
	return Circuit{node_handle(ControlledNode{root_, std::move(control_qubits),
	                                          std::move(control_states)}),
	               gqsvt_layout_};
}

auto Circuit::with_gqsvt_layout(GQSVTLayout layout) const -> Circuit {
	return Circuit{root_, std::move(layout)};
}

auto Circuit::storage_stats() const -> CircuitStorageStats {
	CircuitStorageStats stats;
	std::unordered_set<CircuitNode const*> graph_nodes;
	std::unordered_set<MatrixPayload const*> payloads;
	std::vector<CircuitNodeHandle> stack{root_};
	while (!stack.empty()) {
		auto current = std::move(stack.back());
		stack.pop_back();
		if (graph_nodes.insert(current.get()).second) {
			++stats.graph_node_count;
			stats.graph_metadata_bytes += sizeof(CircuitNode);
		}
		std::visit(
				[&](auto const& node) {
					using node_type = std::remove_cvref_t<decltype(node)>;
					if constexpr (std::same_as<node_type, GateNode>) {
						++stats.logical_operation_count;
						std::ranges::for_each(
								payloads_of(node.gate), [&](auto const& payload) {
									if (payload && payloads.insert(payload.get()).second) {
										++stats.unique_dense_payload_count;
										stats.unique_dense_payload_bytes += payload->bytes();
									}
								});
					} else if constexpr (std::same_as<node_type, SequenceNode>) {
						stack.insert(stack.end(), node.children.begin(),
				                 node.children.end());
						stats.graph_metadata_bytes +=
								node.children.capacity() * sizeof(CircuitNodeHandle);
					} else if constexpr (std::same_as<node_type, AdjointNode> ||
			                         std::same_as<node_type, ShiftedNode> ||
			                         std::same_as<node_type, ControlledNode>) {
						stack.push_back(node.child);
					}
				},
				current->value);
	}
	return stats;
}

auto Circuit::size() const -> std::size_t {
	return storage_stats().logical_operation_count;
}

auto Circuit::apply_with_stats(Qureg& qureg) const -> CircuitExecutionStats {
	ExecutionContext context;
	std::vector<TraversalFrame> stack{{.node = root_,
	                                   .shift = 0,
	                                   .controls = {},
	                                   .states = {},
	                                   .adjoint = false}};
	while (!stack.empty()) {
		auto frame = std::move(stack.back());
		stack.pop_back();
		std::visit(
				[&](auto const& node) {
					using node_type = std::remove_cvref_t<decltype(node)>;
					if constexpr (std::same_as<node_type, EmptyNode>) {
						return;
					} else if constexpr (std::same_as<node_type, GateNode>) {
						auto gate = detail::shifted_gate(node.gate, frame.shift);
						gate = adjointed_dense_gate(std::move(gate), frame.adjoint);
						auto const zero_controls =
								std::views::iota(std::size_t{0}, frame.states.size()) |
								std::views::filter(
										[&](std::size_t i) { return frame.states[i] == 0; }) |
								std::views::transform(
										[&](std::size_t i) { return frame.controls[i]; }) |
								ranges::to<std::vector>();
						std::ranges::for_each(zero_controls,
				                          [&](int q) { applyPauliX(qureg, q); });
						if (!frame.controls.empty()) {
							gate = detail::controlled_gate_on_ones(gate, frame.controls);
						}
						std::visit(
								[&](auto const& op) {
									using operation_type = std::remove_cvref_t<decltype(op)>;
									if constexpr (std::same_as<
																		operation_type,
																		gates::StateControlledUnitaryOperation>) {
										context.apply(qureg, op);
									} else if constexpr (
											std::same_as<operation_type,
					                         gates::ProjectorPhaseOperation> ||
											std::same_as<operation_type,
					                         gates::ProjectorReflectionOperation>) {
										context.apply(qureg, op);
									} else {
										op.apply(qureg);
									}
								},
								gate);
						std::ranges::for_each(zero_controls,
				                          [&](int q) { applyPauliX(qureg, q); });
					} else if constexpr (std::same_as<node_type, SequenceNode>) {
						auto push_child = [&](CircuitNodeHandle const& child) {
							auto child_frame = frame;
							child_frame.node = child;
							stack.push_back(std::move(child_frame));
						};
						if (frame.adjoint) {
							std::ranges::for_each(node.children, push_child);
						} else {
							std::ranges::for_each(node.children | std::views::reverse,
					                          push_child);
						}
					} else if constexpr (std::same_as<node_type, AdjointNode>) {
						frame.node = node.child;
						frame.adjoint = !frame.adjoint;
						stack.push_back(std::move(frame));
					} else if constexpr (std::same_as<node_type, ShiftedNode>) {
						frame.node = node.child;
						frame.shift += node.offset;
						stack.push_back(std::move(frame));
					} else if constexpr (std::same_as<node_type, ControlledNode>) {
						frame.node = node.child;
						frame.controls = append_values(
								std::move(frame.controls),
								shifted_controls(node.control_qubits, frame.shift));
						frame.states =
								append_values(std::move(frame.states), node.control_states);
						stack.push_back(std::move(frame));
					}
				},
				frame.node->value);
	}
	return context.stats();
}

void Circuit::apply(Qureg& qureg) const {
	(void)apply_with_stats(qureg);
}

auto Circuit::to_string() const -> std::string {
	return fmt::format(
			"Immutable circuit DAG: {} logical operations, {} graph nodes, {} dense "
			"payloads ({} bytes)",
			size(), storage_stats().graph_node_count,
			storage_stats().unique_dense_payload_count,
			storage_stats().unique_dense_payload_bytes);
}

}  // namespace qsvt_tools::circuit
