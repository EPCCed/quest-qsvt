//
// Created by Linnea Gilius on 06/11/2025.
//

#include "hadamard.hpp"

#include "encoding/block_encoding.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <functional>
#include <limits>
#include <numbers>
#include <variant>

namespace qsvt_tools::hadamard {
namespace {

constexpr double kProbTol = 1e-15;
constexpr double kNormTol = 1e-9;
constexpr double kOrthoTol = 1e-10;

template <typename... Operations>
auto gate_sequence(Operations&&... operations)
		-> std::optional<qsvt_tools::circuit::Circuit> {
	std::vector<qsvt_tools::circuit::Circuit> nodes;
	nodes.reserve(sizeof...(Operations));
	bool valid = true;
	auto append = [&](qsvt_tools::gates::QuantumGate operation) {
		auto node = qsvt_tools::circuit::Circuit::from_gate(std::move(operation));
		if (!node) {
			valid = false;
			return;
		}
		nodes.push_back(std::move(*node));
	};
	(append(qsvt_tools::gates::QuantumGate{std::forward<Operations>(operations)}),
	 ...);
	if (!valid) {
		return std::nullopt;
	}
	auto sequence = qsvt_tools::circuit::Circuit::from_sequence(nodes);
	return sequence ? std::optional{std::move(*sequence)} : std::nullopt;
}

struct ScopedQureg {
	explicit ScopedQureg(int num_qubits) : qureg(createQureg(num_qubits)) {}
	explicit ScopedQureg(Qureg const& source)
			: qureg(createQureg(source.numQubits)) {
		auto const amps = getQuregAmps(source, 0, source.numAmps);
		setQuregAmps(qureg, 0, amps);
	}
	~ScopedQureg() { destroyQureg(qureg); }

	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;
	ScopedQureg(ScopedQureg&&) = delete;
	auto operator=(ScopedQureg&&) -> ScopedQureg& = delete;

	Qureg qureg;
};

auto qubits_from_dimension(Eigen::Index dim) -> std::optional<int> {
	if (dim <= 0) {
		return std::nullopt;
	}
	auto const dim_u64 = static_cast<std::uint64_t>(dim);
	if (!std::has_single_bit(dim_u64)) {
		return std::nullopt;
	}
	return std::countr_zero(dim_u64);
}

auto contiguous_qubits(int first, int count) -> std::vector<int> {
	std::vector<int> qubits(static_cast<std::size_t>(count));
	for (int idx = 0; idx < count; ++idx) {
		qubits[static_cast<std::size_t>(idx)] = first + idx;
	}
	return qubits;
}

auto append_contiguous_qubits(std::vector<int>& qubits, int first, int count)
		-> void {
	for (int idx = 0; idx < count; ++idx) {
		qubits.push_back(first + idx);
	}
}

template <typename T, typename Error>
auto optional_cref_or(std::optional<T> const& opt, Error error)
		-> std::expected<std::reference_wrapper<T const>, Error> {
	return opt
	    .transform([](T const& value)
	                   -> std::expected<std::reference_wrapper<T const>, Error> {
				return std::cref(value);
			})
	    .value_or(std::unexpected(error));
}

auto has_controls(std::optional<qsvt_tools::GQSVTControls> const& values)
		-> bool {
	return values
	    .transform([](auto const& controls) {
				return !controls.sequence().gates.empty();
			})
	    .value_or(false);
}

auto normalized_overlap(double overlap_estimate, OverlapOptions const& options)
		-> std::optional<double> {
	return options.solution_norm.and_then(
			[&](double norm) -> std::optional<double> {
				if (norm <= 0.0) {
					return std::nullopt;
				}
				return overlap_estimate / norm;
			});
}

auto validate_normalized(Eigen::VectorXcd const& state)
		-> std::expected<void, HadamardError> {
	if (state.size() <= 0) {
		return std::unexpected(HadamardError::InvalidStateDimension);
	}
	double const sq_norm = state.squaredNorm();
	if (!std::isfinite(sq_norm) || std::abs(sq_norm - 1.0) > kNormTol) {
		return std::unexpected(HadamardError::StateNotNormalized);
	}
	return {};
}

auto fit_state_to_dimension(Eigen::VectorXcd const& state,
                            Eigen::Index target_dim)
		-> std::expected<Eigen::VectorXcd, HadamardError> {
	if (target_dim <= 0) {
		return std::unexpected(HadamardError::InvalidStateDimension);
	}
	if (state.size() > target_dim || state.size() <= 0) {
		return std::unexpected(HadamardError::InvalidStateDimension);
	}
	if (state.size() == target_dim) {
		return state;
	}
	Eigen::VectorXcd padded = Eigen::VectorXcd::Zero(target_dim);
	padded.head(state.size()) = state;
	return padded;
}

auto build_loader_unitary(Eigen::VectorXcd const& state)
		-> std::expected<Eigen::MatrixXcd, HadamardError> {
	auto norm_ok = validate_normalized(state);
	if (!norm_ok) {
		return std::unexpected(norm_ok.error());
	}
	auto const dim = state.size();
	if (qubits_from_dimension(dim).value_or(-1) < 0) {
		return std::unexpected(HadamardError::InvalidStateDimension);
	}

	Eigen::MatrixXcd unitary = Eigen::MatrixXcd::Zero(dim, dim);
	unitary.col(0) = state;
	if (dim == 1) {
		return unitary;
	}

	std::vector<Eigen::VectorXcd> canonical;
	canonical.reserve(static_cast<std::size_t>(dim));
	for (Eigen::Index i = 0; i < dim; ++i) {
		Eigen::VectorXcd basis = Eigen::VectorXcd::Zero(dim);
		basis(i) = 1.0;
		canonical.push_back(std::move(basis));
	}

	for (Eigen::Index col = 1; col < dim; ++col) {
		bool found = false;
		for (auto const& basis : canonical) {
			Eigen::VectorXcd candidate = basis;
			for (Eigen::Index prev = 0; prev < col; ++prev) {
				candidate -= unitary.col(prev) * unitary.col(prev).dot(candidate);
			}
			double const nrm = candidate.norm();
			if (nrm > kOrthoTol) {
				unitary.col(col) = candidate / nrm;
				found = true;
				break;
			}
		}
		if (!found) {
			return std::unexpected(HadamardError::LoaderConstructionFailed);
		}
	}

	Eigen::MatrixXcd const identity = Eigen::MatrixXcd::Identity(dim, dim);
	if ((unitary.adjoint() * unitary - identity).norm() >
	    1e-8 * std::sqrt(static_cast<double>(dim))) {
		return std::unexpected(HadamardError::LoaderConstructionFailed);
	}

	return unitary;
}

auto postselect_basis_state(Qureg& qureg,
                            std::vector<int> const& qubits,
                            std::vector<int> const& outcomes) -> double {
	if (qubits.empty()) {
		return calcTotalProb(qureg);
	}
	auto mutable_outcomes = outcomes;
	applyMultiQubitProjector(qureg, const_cast<int*>(qubits.data()),
	                         mutable_outcomes.data(),
	                         static_cast<int>(qubits.size()));
	return calcTotalProb(qureg);
}

auto postselect_all_zero(Qureg& qureg, std::vector<int> const& qubits)
		-> double {
	return postselect_basis_state(qureg, qubits,
	                              std::vector<int>(qubits.size(), 0));
}

auto probability_of_outcome(Qureg const& source,
                            std::vector<int> const& qubits,
                            std::vector<int> outcomes) -> double {
	ScopedQureg probe(source);
	if (!qubits.empty()) {
		applyMultiQubitProjector(probe.qureg, const_cast<int*>(qubits.data()),
		                         outcomes.data(), static_cast<int>(qubits.size()));
	}
	return calcTotalProb(probe.qureg);
}

auto max_gate_qubit(auto const& op) -> int {
	int result = -1;
	for (int q : op.target_qubits()) {
		result = std::max(result, q);
	}
	if constexpr (requires { op.control_qubits(); }) {
		for (int q : op.control_qubits()) {
			result = std::max(result, q);
		}
	}
	return result;
}

auto required_qubits(qsvt_tools::circuit::Circuit const& circuit) -> int {
	struct Frame {
		qsvt_tools::circuit::CircuitNodeHandle node;
		int shift = 0;
	};

	int max_index = -1;
	std::vector<Frame> stack{{.node = circuit.root_handle(), .shift = 0}};
	while (!stack.empty()) {
		auto frame = std::move(stack.back());
		stack.pop_back();
		std::visit(
				[&](auto const& node) {
					using node_type = std::remove_cvref_t<decltype(node)>;
					if constexpr (std::same_as<node_type,
			                               qsvt_tools::circuit::GateNode>) {
						max_index = std::max(
								max_index,
								std::visit([](auto const& op) { return max_gate_qubit(op); },
				                   node.gate) +
										frame.shift);
					} else if constexpr (std::same_as<
																	 node_type,
																	 qsvt_tools::circuit::SequenceNode>) {
						std::ranges::transform(node.children, std::back_inserter(stack),
				                           [&](auto const& child) {
																		 return Frame{.node = child,
					                                        .shift = frame.shift};
																	 });
					} else if constexpr (std::same_as<node_type,
			                                      qsvt_tools::circuit::ShiftedNode>) {
						stack.push_back(
								{.node = node.child, .shift = frame.shift + node.offset});
					} else if constexpr (std::same_as<
																	 node_type,
																	 qsvt_tools::circuit::ControlledNode>) {
						if (!node.control_qubits.empty()) {
							max_index = std::max(
									max_index,
									*std::ranges::max_element(node.control_qubits) + frame.shift);
						}
						stack.push_back({.node = node.child, .shift = frame.shift});
					} else if constexpr (std::same_as<node_type,
			                                      qsvt_tools::circuit::AdjointNode>) {
						stack.push_back({.node = node.child, .shift = frame.shift});
					}
				},
				frame.node->value);
	}
	return std::max(1, max_index + 1);
}

auto standard_pipeline(Eigen::VectorXcd const& psi,
                       Eigen::VectorXcd const& phi,
                       OverlapOptions const& options)
		-> std::expected<OverlapResult, HadamardError> {
	if (psi.size() != phi.size()) {
		return std::unexpected(HadamardError::InvalidStateDimension);
	}
	int const data_qubits = qubits_from_dimension(psi.size()).value_or(-1);
	if (data_qubits < 0) {
		return std::unexpected(HadamardError::InvalidStateDimension);
	}
	auto psi_norm = validate_normalized(psi);
	if (!psi_norm) {
		return std::unexpected(psi_norm.error());
	}
	auto phi_norm = validate_normalized(phi);
	if (!phi_norm) {
		return std::unexpected(phi_norm.error());
	}

	auto loader_psi = build_loader_unitary(psi);
	if (!loader_psi) {
		return std::unexpected(loader_psi.error());
	}
	auto loader_phi = build_loader_unitary(phi);
	if (!loader_phi) {
		return std::unexpected(loader_phi.error());
	}

	int const total_qubits = 1 + data_qubits;

	ScopedQureg qureg(total_qubits);
	initZeroState(qureg.qureg);

	auto const data_targets = contiguous_qubits(1, data_qubits);
	std::vector<int> const control_qubit = {0};

	auto circuit =
			gate_sequence(qsvt_tools::gates::HadamardOperation(0),
	                  qsvt_tools::gates::StateControlledUnitaryOperation(
												control_qubit, {1}, data_targets, *loader_psi),
	                  qsvt_tools::gates::StateControlledUnitaryOperation(
												control_qubit, {0}, data_targets, *loader_phi),
	                  qsvt_tools::gates::HadamardOperation(0));
	if (!circuit) {
		return std::unexpected(HadamardError::CircuitConstructionFailed);
	}
	circuit->apply(qureg.qureg);

	double const p_zero =
			std::clamp(probability_of_outcome(qureg.qureg, {0}, {0}), 0.0, 1.0);
	OverlapResult result{};
	result.p_zero = p_zero;
	result.e_success = 1.0;
	result.signal_2p_minus_1 = 2.0 * p_zero - 1.0;
	result.overlap_estimate = result.signal_2p_minus_1;
	result.normalized_overlap =
			normalized_overlap(result.overlap_estimate, options);
	return result;
}

auto matvec_pipeline(OverlapInputs const& inputs, OverlapOptions const& options)
		-> std::expected<OverlapResult, HadamardError> {
	auto matrix_ref =
			optional_cref_or(inputs.matrix, HadamardError::MatrixRequired);
	if (!matrix_ref) {
		return std::unexpected(matrix_ref.error());
	}
	auto const& matrix = matrix_ref->get();
	if (matrix.rows() != matrix.cols()) {
		return std::unexpected(HadamardError::InvalidMatrixDimensions);
	}

	auto block_encoding =
			qsvt_tools::block_encoding::create_block_encoding(matrix);
	if (!block_encoding) {
		return std::unexpected(HadamardError::CircuitConstructionFailed);
	}
	auto const& encoding = *block_encoding;

	auto const data_dim = encoding.PiR.cols();
	auto psi_fit = fit_state_to_dimension(inputs.psi, data_dim);
	if (!psi_fit) {
		return std::unexpected(psi_fit.error());
	}
	auto phi_fit = fit_state_to_dimension(inputs.phi, data_dim);
	if (!phi_fit) {
		return std::unexpected(phi_fit.error());
	}
	auto psi_norm = validate_normalized(*psi_fit);
	if (!psi_norm) {
		return std::unexpected(psi_norm.error());
	}
	auto phi_norm = validate_normalized(*phi_fit);
	if (!phi_norm) {
		return std::unexpected(phi_norm.error());
	}

	auto loader_psi = build_loader_unitary(*psi_fit);
	if (!loader_psi) {
		return std::unexpected(loader_psi.error());
	}
	auto loader_phi = build_loader_unitary(*phi_fit);
	if (!loader_phi) {
		return std::unexpected(loader_phi.error());
	}

	int const data_qubits = qubits_from_dimension(data_dim).value_or(-1);
	int const query_qubits =
			qubits_from_dimension(encoding.U.rows()).value_or(-1);
	if (data_qubits < 0 || query_qubits < 0) {
		return std::unexpected(HadamardError::InvalidMatrixDimensions);
	}
	if (query_qubits <= data_qubits) {
		return std::unexpected(HadamardError::InvalidMatrixDimensions);
	}

	int const total_qubits = 1 + query_qubits;
	auto const data_targets = contiguous_qubits(1, data_qubits);

	auto ancilla_targets = std::vector<int>{};
	std::vector<int> unitary_targets = data_targets;
	append_contiguous_qubits(ancilla_targets, data_qubits + 1,
	                         query_qubits - data_qubits);
	append_contiguous_qubits(unitary_targets, data_qubits + 1,
	                         query_qubits - data_qubits);

	ScopedQureg qureg(total_qubits);
	initZeroState(qureg.qureg);

	auto circuit =
			gate_sequence(qsvt_tools::gates::HadamardOperation(0),
	                  qsvt_tools::gates::StateControlledUnitaryOperation(
												{0}, {1}, data_targets, *loader_psi),
	                  // Target order is [data..., ancilla...] so the ancilla
	                  // qubits are the most significant tensor factors, matching
	                  // the top-left block interpretation.
	                  qsvt_tools::gates::StateControlledUnitaryOperation(
												{0}, {1}, unitary_targets, encoding.U),
	                  qsvt_tools::gates::StateControlledUnitaryOperation(
												{0}, {0}, data_targets, *loader_phi));
	if (!circuit) {
		return std::unexpected(HadamardError::CircuitConstructionFailed);
	}
	circuit->apply(qureg.qureg);

	double const e_success = postselect_all_zero(qureg.qureg, ancilla_targets);
	if (e_success <= kProbTol) {
		return std::unexpected(HadamardError::AncillaPostselectionFailed);
	}

	applyHadamard(qureg.qureg, 0);
	double const p_joint = probability_of_outcome(qureg.qureg, {0}, {0});
	double const p_zero = std::clamp(p_joint / e_success, 0.0, 1.0);

	OverlapResult result{};
	result.p_zero = p_zero;
	result.e_success = e_success;
	result.signal_2p_minus_1 = 2.0 * p_zero - 1.0;
	result.overlap_estimate = result.signal_2p_minus_1 *
	                          static_cast<double>(encoding.alpha) * e_success;
	result.normalized_overlap =
			normalized_overlap(result.overlap_estimate, options);
	return result;
}

auto qsvt_inverse_pipeline(OverlapInputs const& inputs,
                           OverlapOptions const& options)
		-> std::expected<OverlapResult, HadamardError> {
	auto matrix_ref =
			optional_cref_or(inputs.matrix, HadamardError::MatrixRequired);
	if (!matrix_ref) {
		return std::unexpected(matrix_ref.error());
	}
	auto const& matrix = matrix_ref->get();
	if (!has_controls(inputs.gqsvt_controls)) {
		return std::unexpected(HadamardError::ControlsRequired);
	}
	if (std::abs(options.explicit_scale_c) <= kProbTol) {
		return std::unexpected(HadamardError::ScaleFactorRequired);
	}
	if (matrix.rows() != matrix.cols()) {
		return std::unexpected(HadamardError::InvalidMatrixDimensions);
	}

	auto block_encoding =
			qsvt_tools::block_encoding::create_block_encoding(matrix);
	if (!block_encoding) {
		return std::unexpected(HadamardError::CircuitConstructionFailed);
	}
	auto projected_encoding =
			qsvt_tools::encoding::from_block_encoding(*block_encoding);
	if (!projected_encoding) {
		return std::unexpected(HadamardError::CircuitConstructionFailed);
	}
	auto const data_dim = block_encoding->PiR.cols();
	auto psi_fit = fit_state_to_dimension(inputs.psi, data_dim);
	if (!psi_fit) {
		return std::unexpected(psi_fit.error());
	}
	auto phi_fit = fit_state_to_dimension(inputs.phi, data_dim);
	if (!phi_fit) {
		return std::unexpected(phi_fit.error());
	}
	auto psi_norm = validate_normalized(*psi_fit);
	if (!psi_norm) {
		return std::unexpected(psi_norm.error());
	}
	auto phi_norm = validate_normalized(*phi_fit);
	if (!phi_norm) {
		return std::unexpected(phi_norm.error());
	}

	auto loader_psi = build_loader_unitary(*psi_fit);
	if (!loader_psi) {
		return std::unexpected(loader_psi.error());
	}
	auto loader_phi = build_loader_unitary(*phi_fit);
	if (!loader_phi) {
		return std::unexpected(loader_phi.error());
	}

	auto qsvt_circuit = [&]() -> qsvt_tools::circuit::CircuitBuildResult {
		if (!inputs.gqsvt_controls ||
		    inputs.gqsvt_controls->sequence().gates.empty()) {
			return std::unexpected(
					qsvt_tools::circuit::CircuitBuildError::EmptyControlSequence);
		}
		return qsvt_tools::create_gqsvt_circuit(
				*projected_encoding, *inputs.gqsvt_controls, inputs.postselection);
	}();
	if (!qsvt_circuit) {
		return std::unexpected(HadamardError::CircuitConstructionFailed);
	}

	auto controlled_qsvt = qsvt_circuit->shifted(1).controlled({0}, {1});
	if (!controlled_qsvt) {
		return std::unexpected(HadamardError::CircuitConstructionFailed);
	}
	int const total_qubits = required_qubits(*controlled_qsvt);
	int const data_qubits = qubits_from_dimension(data_dim).value_or(-1);
	if (data_qubits < 0) {
		return std::unexpected(HadamardError::InvalidStateDimension);
	}
	if (data_qubits >= total_qubits) {
		return std::unexpected(HadamardError::InvalidMatrixDimensions);
	}

	int const data_start = total_qubits - data_qubits;
	auto const data_targets = contiguous_qubits(data_start, data_qubits);

	ScopedQureg qureg(total_qubits);
	initZeroState(qureg.qureg);

	auto prefix =
			gate_sequence(qsvt_tools::gates::HadamardOperation(0),
	                  qsvt_tools::gates::StateControlledUnitaryOperation(
												{0}, {1}, data_targets, *loader_psi));
	auto suffix =
			gate_sequence(qsvt_tools::gates::StateControlledUnitaryOperation(
					{0}, {0}, data_targets, *loader_phi));
	if (!prefix || !suffix) {
		return std::unexpected(HadamardError::CircuitConstructionFailed);
	}
	auto circuit = qsvt_tools::circuit::Circuit::from_sequence(
			std::array{*prefix, *controlled_qsvt, *suffix});
	if (!circuit) {
		return std::unexpected(HadamardError::CircuitConstructionFailed);
	}
	circuit->apply(qureg.qureg);

	auto const gqsvt_layout = controlled_qsvt->gqsvt_layout();
	if (!gqsvt_layout || !gqsvt_layout->output.has_value()) {
		return std::unexpected(HadamardError::CircuitConstructionFailed);
	}
	auto const& output_layout = gqsvt_layout->output.value();
	double const e_success = postselect_basis_state(
			qureg.qureg, output_layout.ancilla_qubits, output_layout.ancilla_state);
	if (e_success <= kProbTol) {
		return std::unexpected(HadamardError::AncillaPostselectionFailed);
	}

	OverlapResult result{};
	result.e_success = e_success;

	if (options.compute_modulus_pass) {
		double const p_one_before_final_h =
				probability_of_outcome(qureg.qureg, {0}, {1});
		result.w_norm =
				std::abs(options.explicit_scale_c) *
				std::sqrt(std::max(0.0, 2.0 * e_success * p_one_before_final_h));
	}

	applyHadamard(qureg.qureg, 0);
	double const p_joint = probability_of_outcome(qureg.qureg, {0}, {0});
	double const p_zero = std::clamp(p_joint / e_success, 0.0, 1.0);

	result.p_zero = p_zero;
	result.signal_2p_minus_1 = 2.0 * p_zero - 1.0;
	result.overlap_estimate =
			result.signal_2p_minus_1 * options.explicit_scale_c * e_success;
	result.normalized_overlap =
			normalized_overlap(result.overlap_estimate, options);
	return result;
}

}  // namespace

auto to_string(HadamardError error) -> std::string_view {
	switch (error) {
		case HadamardError::UnsupportedMode:
			return "unsupported mode";
		case HadamardError::InvalidStateDimension:
			return "invalid state dimensions";
		case HadamardError::InvalidMatrixDimensions:
			return "invalid matrix dimensions";
		case HadamardError::StateNotNormalized:
			return "state vectors must be normalized";
		case HadamardError::MatrixRequired:
			return "matrix input required";
		case HadamardError::ControlsRequired:
			return "gqsvt controls required";
		case HadamardError::ScaleFactorRequired:
			return "non-zero scale factor required";
		case HadamardError::CircuitConstructionFailed:
			return "circuit construction failed";
		case HadamardError::AncillaPostselectionFailed:
			return "ancilla postselection failed";
		case HadamardError::LoaderConstructionFailed:
			return "state loader construction failed";
	}
	return "hadamard error";
}

auto run_overlap_test(OverlapInputs const& inputs,
                      OverlapOptions const& options)
		-> std::expected<OverlapResult, HadamardError> {
	if (inputs.psi.size() <= 0 || inputs.phi.size() <= 0 ||
	    inputs.psi.size() != inputs.phi.size()) {
		return std::unexpected(HadamardError::InvalidStateDimension);
	}

	switch (inputs.mode) {
		case HadamardMode::Standard:
			return standard_pipeline(inputs.psi, inputs.phi, options);
		case HadamardMode::MatVec:
			return matvec_pipeline(inputs, options);
		case HadamardMode::QsvtInverse:
			return qsvt_inverse_pipeline(inputs, options);
	}
	return std::unexpected(HadamardError::UnsupportedMode);
}

}  // namespace qsvt_tools::hadamard

namespace {

struct ScopedCompatibilityQureg {
	explicit ScopedCompatibilityQureg(int num_qubits)
			: qureg(createQureg(num_qubits)) {}
	~ScopedCompatibilityQureg() { destroyQureg(qureg); }

	ScopedCompatibilityQureg(ScopedCompatibilityQureg const&) = delete;
	auto operator=(ScopedCompatibilityQureg const&)
			-> ScopedCompatibilityQureg& = delete;
	ScopedCompatibilityQureg(ScopedCompatibilityQureg&&) = delete;
	auto operator=(ScopedCompatibilityQureg&&)
			-> ScopedCompatibilityQureg& = delete;

	Qureg qureg;
};

}  // namespace

auto hadamard_unitary(Qureg& target, Eigen::MatrixXcd unitary)
		-> std::tuple<int, qreal> {
	if (unitary.rows() <= 0 || unitary.rows() != unitary.cols()) {
		return {1, 0.0};
	}
	Eigen::VectorXcd phi = Eigen::VectorXcd::Zero(unitary.rows());
	phi(0) = 1.0;
	Eigen::VectorXcd psi = unitary * phi;

	qsvt_tools::hadamard::OverlapInputs inputs{};
	inputs.mode = qsvt_tools::hadamard::HadamardMode::Standard;
	inputs.psi = psi;
	inputs.phi = phi;
	auto result = qsvt_tools::hadamard::run_overlap_test(inputs);
	if (!result) {
		return {1, 0.0};
	}

	qreal const probability = static_cast<qreal>(result->p_zero);
	int const outcome = probability >= qreal{0.5} ? 0 : 1;
	(void)target;
	return {outcome, probability};
}

auto hadamard_circuit(Qureg& target, qsvt_tools::circuit::Circuit input)
		-> std::tuple<int, qreal> {
	if (target.numQubits <= 0 || target.numAmps <= 0) {
		return {1, 0.0};
	}

	ScopedCompatibilityQureg prepared(target.numQubits);
	initZeroState(prepared.qureg);
	input.apply(prepared.qureg);
	auto const amps = getQuregAmps(prepared.qureg, 0, prepared.qureg.numAmps);

	Eigen::VectorXcd psi(prepared.qureg.numAmps);
	for (Eigen::Index i = 0; i < psi.size(); ++i) {
		psi(i) = amps[static_cast<std::size_t>(i)];
	}
	Eigen::VectorXcd phi = Eigen::VectorXcd::Zero(prepared.qureg.numAmps);
	phi(0) = 1.0;

	qsvt_tools::hadamard::OverlapInputs inputs{};
	inputs.mode = qsvt_tools::hadamard::HadamardMode::Standard;
	inputs.psi = psi;
	inputs.phi = phi;
	auto result = qsvt_tools::hadamard::run_overlap_test(inputs);
	if (!result) {
		return {1, 0.0};
	}

	qreal const probability = static_cast<qreal>(result->p_zero);
	int const outcome = probability >= qreal{0.5} ? 0 : 1;
	return {outcome, probability};
}
