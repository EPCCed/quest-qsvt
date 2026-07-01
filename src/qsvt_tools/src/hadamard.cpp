//
// Created by Linnea Gilius on 06/11/2025.
//
module;

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <expected>
#include <functional>
#include <limits>
#include <numbers>
#include <variant>

#include <Eigen/Dense>

module qsvt.tools.hadamard_test;
import qsvt.tools.encoding;
import qsvt.tools.encoding.projected;
import qsvt.tools.generalised;
import quest;

namespace qsvt_tools::hadamard {
namespace {

constexpr double kProbTol = 1e-15;
constexpr double kNormTol = 1e-9;
constexpr double kOrthoTol = 1e-10;

struct ScopedQureg {
	explicit ScopedQureg(int num_qubits) : qureg(quest::createQureg(num_qubits)) {}
	explicit ScopedQureg(quest::Qureg const& source) : qureg(quest::createQureg(source.numQubits)) {
		auto const amps = quest::getQuregAmps(source, 0, source.numAmps);
		quest::setQuregAmps(qureg, 0, amps);
	}
	~ScopedQureg() { quest::destroyQureg(qureg); }

	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;
	ScopedQureg(ScopedQureg&&) = delete;
	auto operator=(ScopedQureg&&) -> ScopedQureg& = delete;

	quest::Qureg qureg;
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
	return opt.transform(
			         [](T const& value)
					         -> std::expected<std::reference_wrapper<T const>, Error> {
				         return std::cref(value);
			         })
	        .value_or(std::unexpected(error));
}

template <typename Range>
auto has_values(std::optional<Range> const& values) -> bool {
	return values.transform([](auto const& range) { return !range.empty(); })
	        .value_or(false);
}

auto normalized_overlap(double overlap_estimate, OverlapOptions const& options)
		-> std::optional<double> {
	return options.solution_norm.and_then([&](double norm) -> std::optional<double> {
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

auto fit_state_to_dimension(Eigen::VectorXcd const& state, Eigen::Index target_dim)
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

auto postselect_basis_state(quest::Qureg& qureg,
                            std::vector<int> const& qubits,
                            std::vector<int> const& outcomes) -> double {
	if (qubits.empty()) {
		return quest::calcTotalProb(qureg);
	}
	auto mutable_outcomes = outcomes;
	quest::applyMultiQubitProjector(qureg, const_cast<int*>(qubits.data()),
	                         mutable_outcomes.data(),
	                         static_cast<int>(qubits.size()));
	return quest::calcTotalProb(qureg);
}

auto postselect_all_zero(quest::Qureg& qureg, std::vector<int> const& qubits) -> double {
	return postselect_basis_state(qureg, qubits,
	                              std::vector<int>(qubits.size(), 0));
}

auto probability_of_outcome(quest::Qureg const& source,
                            std::vector<int> const& qubits,
                            std::vector<int> outcomes) -> double {
	ScopedQureg probe(source);
	if (!qubits.empty()) {
		quest::applyMultiQubitProjector(probe.qureg, const_cast<int*>(qubits.data()),
		                         outcomes.data(),
		                         static_cast<int>(qubits.size()));
	}
	return quest::calcTotalProb(probe.qureg);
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

auto required_qubits(qsvt_tools::circuit::Circuit circuit) -> int {
	int max_index = -1;
	for (auto const& gate : circuit.operations()) {
		max_index = std::max(
				max_index, std::visit([](auto const& op) { return max_gate_qubit(op); }, gate));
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
	quest::initZeroState(qureg.qureg);

	auto const data_targets = contiguous_qubits(1, data_qubits);
	std::vector<int> const control_qubit = {0};

	qsvt_tools::circuit::Circuit circuit;
	circuit.add_hadamard(0);
	circuit.add_state_controlled_unitary(control_qubit, {1}, data_targets,
	                                     *loader_psi);
	circuit.add_state_controlled_unitary(control_qubit, {0}, data_targets,
	                                     *loader_phi);
	circuit.add_hadamard(0);
	circuit.apply(qureg.qureg);

	double const p_zero = std::clamp(probability_of_outcome(qureg.qureg, {0}, {0}), 0.0, 1.0);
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
	auto matrix_ref = optional_cref_or(inputs.matrix, HadamardError::MatrixRequired);
	if (!matrix_ref) {
		return std::unexpected(matrix_ref.error());
	}
	auto const& matrix = matrix_ref->get();
	if (matrix.rows() != matrix.cols()) {
		return std::unexpected(HadamardError::InvalidMatrixDimensions);
	}

	auto block_encoding = qsvt_tools::block_encoding::create_block_encoding(matrix);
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
	int const query_qubits = qubits_from_dimension(encoding.U.rows()).value_or(-1);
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
	quest::initZeroState(qureg.qureg);

	qsvt_tools::circuit::Circuit circuit;
	circuit.add_hadamard(0);
	circuit.add_state_controlled_unitary({0}, {1}, data_targets, *loader_psi);
	// Target order is [data..., ancilla...] so the ancilla qubits are the most
	// significant tensor factors, matching the top-left block interpretation.
	circuit.add_state_controlled_unitary({0}, {1}, unitary_targets, encoding.U);
	circuit.add_state_controlled_unitary({0}, {0}, data_targets, *loader_phi);
	circuit.apply(qureg.qureg);

	double const e_success = postselect_all_zero(qureg.qureg, ancilla_targets);
	if (e_success <= kProbTol) {
		return std::unexpected(HadamardError::AncillaPostselectionFailed);
	}

	quest::applyHadamard(qureg.qureg, 0);
	double const p_joint = probability_of_outcome(qureg.qureg, {0}, {0});
	double const p_zero = std::clamp(p_joint / e_success, 0.0, 1.0);

	OverlapResult result{};
	result.p_zero = p_zero;
	result.e_success = e_success;
	result.signal_2p_minus_1 = 2.0 * p_zero - 1.0;
	result.overlap_estimate =
			result.signal_2p_minus_1 * static_cast<double>(encoding.alpha) *
			e_success;
	result.normalized_overlap =
			normalized_overlap(result.overlap_estimate, options);
	return result;
}

auto qsvt_inverse_pipeline(OverlapInputs const& inputs,
                           OverlapOptions const& options)
		-> std::expected<OverlapResult, HadamardError> {
	auto matrix_ref = optional_cref_or(inputs.matrix, HadamardError::MatrixRequired);
	if (!matrix_ref) {
		return std::unexpected(matrix_ref.error());
	}
	auto const& matrix = matrix_ref->get();
	if (!has_values(inputs.gqsvt_controls)) {
		return std::unexpected(HadamardError::ControlsRequired);
	}
	if (std::abs(options.explicit_scale_c) <= kProbTol) {
		return std::unexpected(HadamardError::ScaleFactorRequired);
	}
	if (matrix.rows() != matrix.cols()) {
		return std::unexpected(HadamardError::InvalidMatrixDimensions);
	}

	auto block_encoding = qsvt_tools::block_encoding::create_block_encoding(matrix);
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

	auto qsvt_circuit = inputs.gqsvt_controls
	                            .and_then([&](auto const& controls)
	                                              -> std::optional<qsvt_tools::circuit::Circuit> {
		                            if (controls.empty()) {
			                            return std::nullopt;
		                            }
		                            return qsvt_tools::create_gqsvt_circuit(
			                                    *projected_encoding, controls,
			                                    inputs.postselection);
	                            });
	if (!qsvt_circuit) {
		return std::unexpected(HadamardError::CircuitConstructionFailed);
	}

	auto controlled_qsvt = qsvt_circuit->make_controlled();
	int const total_qubits = required_qubits(controlled_qsvt);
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
	quest::initZeroState(qureg.qureg);

	qsvt_tools::circuit::Circuit circuit;
	circuit.add_hadamard(0);
	circuit.add_state_controlled_unitary({0}, {1}, data_targets, *loader_psi);
	circuit.operations().insert(circuit.operations().end(),
	                            controlled_qsvt.operations().begin(),
	                            controlled_qsvt.operations().end());
	circuit.add_state_controlled_unitary({0}, {0}, data_targets, *loader_phi);
	circuit.apply(qureg.qureg);

	auto const gqsvt_layout = controlled_qsvt.gqsvt_layout();
	if (!gqsvt_layout || !gqsvt_layout->output.has_value()) {
		return std::unexpected(HadamardError::CircuitConstructionFailed);
	}
	auto const& output_layout = gqsvt_layout->output.value();
	double const e_success =
			postselect_basis_state(qureg.qureg, output_layout.ancilla_qubits,
			                       output_layout.ancilla_state);
	if (e_success <= kProbTol) {
		return std::unexpected(HadamardError::AncillaPostselectionFailed);
	}

	OverlapResult result{};
	result.e_success = e_success;

	if (options.compute_modulus_pass) {
		double const p_one_before_final_h =
				probability_of_outcome(qureg.qureg, {0}, {1});
		result.w_norm = std::abs(options.explicit_scale_c) *
		                std::sqrt(std::max(0.0, 2.0 * e_success * p_one_before_final_h));
	}

	quest::applyHadamard(qureg.qureg, 0);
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

auto run_overlap_test(OverlapInputs const& inputs, OverlapOptions const& options)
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
			: qureg(quest::createQureg(num_qubits)) {}
	~ScopedCompatibilityQureg() { quest::destroyQureg(qureg); }

	ScopedCompatibilityQureg(ScopedCompatibilityQureg const&) = delete;
	auto operator=(ScopedCompatibilityQureg const&)
			-> ScopedCompatibilityQureg& = delete;
	ScopedCompatibilityQureg(ScopedCompatibilityQureg&&) = delete;
	auto operator=(ScopedCompatibilityQureg&&) -> ScopedCompatibilityQureg& =
			delete;

	quest::Qureg qureg;
};

}  // namespace

auto hadamard_unitary(quest::Qureg& target, Eigen::MatrixXcd unitary)
		-> std::tuple<int, quest::qreal> {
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

	quest::qreal const probability = static_cast<quest::qreal>(result->p_zero);
	int const outcome = probability >= quest::qreal{0.5} ? 0 : 1;
	(void)target;
	return {outcome, probability};
}

auto hadamard_circuit(quest::Qureg& target, qsvt_tools::circuit::Circuit input)
		-> std::tuple<int, quest::qreal> {
	if (target.numQubits <= 0 || target.numAmps <= 0) {
		return {1, 0.0};
	}

	ScopedCompatibilityQureg prepared(target.numQubits);
	quest::initZeroState(prepared.qureg);
	input.apply(prepared.qureg);
	auto const amps = quest::getQuregAmps(prepared.qureg, 0, prepared.qureg.numAmps);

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

	quest::qreal const probability = static_cast<quest::qreal>(result->p_zero);
	int const outcome = probability >= quest::qreal{0.5} ? 0 : 1;
	return {outcome, probability};
}
