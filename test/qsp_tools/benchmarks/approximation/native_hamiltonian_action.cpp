// Independent, separately invoked application validation of saved phase
// artifacts.
#include <algorithm>
#include <array>
#include <backend/quest_executor.hpp>
#include <chrono>
#include <circuit.hpp>
#include <CLI/CLI.hpp>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <gates.hpp>
#include <glaze/glaze.hpp>
#include <iterator>
#include <numbers>
#include <standard_qsvt.hpp>
#include <stdexcept>
#include "../../../qsvt_tools/support/standard_qsvt_reference.hpp"
#include "native_contract.hpp"

namespace {
namespace bench = test::approximation_bench;
namespace circuit = qsvt_tools::circuit;
namespace gates = qsvt_tools::gates;
namespace reference = test::standard_qsvt_reference;
using Clock = std::chrono::steady_clock;
using Complex = std::complex<double>;
struct Input final {
	std::string case_id, candidate_id, executor;
	double effective_time{}, physical_time{}, encoding_alpha{2},
			output_scale{0.46875};
	double normalized_accuracy_threshold{1e-6};
	std::vector<std::string> cosine_phases, sine_phases;
};
struct Output final {
	std::string schema_version{"1.0.0"}, case_id, candidate_id, executor;
	std::string status{"completed"};
	std::string reference{
			"independent_closed_form_2x2_matrix_exponential_checked_by_Mathematica"};
	double effective_time{}, physical_time{}, encoding_alpha{},
			application_amplitude{};
	double matrix_frobenius_error{}, normalized_matrix_frobenius_error{};
	double wrong_sign_reference_distance{}, double_alpha_reference_distance{};
	std::array<double, 2> logical_success_mass{}, full_register_mass{};
	double ideal_logical_success_mass{};
	bool accuracy_accepted{};
	std::size_t source_oracle_occurrences{}, expected_source_oracle_occurrences{};
	std::size_t circuit_persistent_host_bytes{}, statevector_payload_bytes{};
	std::size_t prepared_host_model_bytes{}, native_host_element_bytes{},
			prepared_workspace_capacity_bytes{}, prepared_instructions{};
	std::size_t executed_basis_vectors{2};
	std::int64_t transform_build_ns{}, combination_build_ns{}, preparation_ns{},
			execution_ns{};
	std::array<bench::ComplexText, 4> extracted_logical_matrix{};
};
auto require(bool value, char const* detail) -> void {
	if (!value)
		throw std::runtime_error{detail};
}
auto ns(Clock::time_point begin, Clock::time_point end) -> std::int64_t {
	return std::chrono::duration_cast<std::chrono::nanoseconds>(end - begin)
	    .count();
}
struct Environment final {
	Environment() { initQuESTEnv(); }
	~Environment() { finalizeQuESTEnv(); }
	Environment(Environment const&) = delete;
};
struct Register final {
	Qureg value;
	explicit Register(int qubits) : value{createQureg(qubits)} {}
	~Register() { destroyQureg(value); }
	Register(Register const&) = delete;
};
auto hamiltonian() -> Eigen::Matrix2cd {
	return (Eigen::Matrix2cd{} << Complex{0.25, 0}, Complex{0.25, -0.5},
	        Complex{0.25, 0.5}, Complex{-0.5, 0})
	    .finished();
}
auto propagator(double time) -> Eigen::Matrix2cd {
	// H = c I + B with B^2=(29/64)I. This formula contains no Chebyshev,
	// Bessel, QSP response or production transform computation.
	auto const center = -0.125;
	auto const radius = std::sqrt(29.0) / 8;
	auto const identity = Eigen::Matrix2cd::Identity().eval();
	auto const traceless = (hamiltonian() - center * identity).eval();
	return (std::polar(1.0, -time * center) *
	        (std::cos(time * radius) * identity -
	         Complex{0, std::sin(time * radius) / radius} * traceless))
	    .eval();
}
auto run(Input const& input) -> Output {
	// Independent Mathematica 15.0.1 MatrixExp[-I H/2], 80-digit input.
	auto const matrix_reference =
			(Eigen::Matrix2cd{} << Complex{0.95354037698983426690,
			                               -0.12466588526908781143},
			 Complex{-0.23716681027970779488, -0.13773550958960608062},
			 Complex{0.25248849383950954142, -0.10709214247000258753},
			 Complex{0.93055785165013164709, 0.24257559282032519080})
					.finished();
	require((propagator(0.5) - matrix_reference).norm() < 1e-15,
	        "independent matrix exponential convention check failed");
	require(std::isfinite(input.physical_time) &&
	            std::isfinite(input.effective_time) &&
	            std::isfinite(input.encoding_alpha) &&
	            input.encoding_alpha >= 1 && std::isfinite(input.output_scale) &&
	            input.output_scale > 0 && input.output_scale < 1 &&
	            std::isfinite(input.normalized_accuracy_threshold) &&
	            input.normalized_accuracy_threshold > 0,
	        "invalid physical application parameters");
	require(input.encoding_alpha * input.physical_time == input.effective_time &&
	            (input.physical_time == 0 || input.effective_time != 0),
	        "physical-time product mismatch or underflow");
	require(!input.cosine_phases.empty() && !input.sine_phases.empty() &&
	            input.cosine_phases.size() <= 1025 &&
	            input.sine_phases.size() <= 1025,
	        "invalid phase support");
	auto phases = [](auto const& text) {
		auto values = std::vector<double>{};
		std::ranges::transform(text, std::back_inserter(values),
		                       bench::parse_scalar);
		return qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(values);
	};
	auto cosine_phases = phases(input.cosine_phases);
	auto sine_phases = phases(input.sine_phases);
	require(cosine_phases.has_value() && sine_phases.has_value(),
	        "phase convention rejected");
	auto const normalized = (hamiltonian() / input.encoding_alpha).eval();
	auto root = qsvt_tools::block_encoding::matrix_sqrt(
			(Eigen::Matrix2cd::Identity() - normalized * normalized).eval());
	require(root.has_value(), "Hermitian block encoding square root rejected");
	Eigen::MatrixXcd oracle = Eigen::Matrix4cd::Zero();
	oracle.topLeftCorner<2, 2>() = normalized;
	oracle.topRightCorner<2, 2>() = *root;
	oracle.bottomLeftCorner<2, 2>() = *root;
	oracle.bottomRightCorner<2, 2>() = -normalized;
	Eigen::MatrixXcd isometry = Eigen::MatrixXcd::Zero(4, 2);
	isometry.topRows(2).setIdentity();
	auto block = qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
			.U = std::move(oracle),
			.PiL = isometry,
			.PiR = isometry,
			.alpha = input.encoding_alpha};
	auto encoding = qsvt_tools::encoding::from_block_encoding(block);
	require(encoding.has_value(), "projected encoding rejected");
	auto output = Output{};
	output.case_id = input.case_id;
	output.candidate_id = input.candidate_id;
	output.executor = input.executor;
	output.physical_time = input.physical_time;
	output.effective_time = input.effective_time;
	output.encoding_alpha = input.encoding_alpha;
	output.application_amplitude = input.output_scale / 2;
	auto const transform_start = Clock::now();
	auto cosine = qsvt_tools::create_qsvt_transform(*encoding, *cosine_phases);
	auto sine = qsvt_tools::create_qsvt_transform(*encoding, *sine_phases);
	auto const transform_end = Clock::now();
	require(cosine.has_value() && sine.has_value(),
	        "standard transform rejected");
	require(cosine->circuit().shape().qubits == sine->circuit().shape().qubits,
	        "component layouts disagree");
	auto zero = circuit::Controls::make(
			std::array{circuit::Control{circuit::Qubit{0}, false}});
	auto one = circuit::Controls::make(
			std::array{circuit::Control{circuit::Qubit{0}, true}});
	require(zero.has_value() && one.has_value(), "selector controls rejected");
	auto const combination_start = Clock::now();
	auto combined = circuit::freeze(
			circuit::sequence(
					circuit::gate(gates::Hadamard{circuit::Qubit{0}}),
					circuit::control(
							circuit::shift(cosine->circuit(), circuit::QubitOffset{1}),
							*zero),
					circuit::control(
							circuit::shift(sine->circuit(), circuit::QubitOffset{1}), *one),
					circuit::gate(gates::MultiQubitPhaseShift{
							{circuit::Qubit{0}}, circuit::Radians{-std::numbers::pi / 2}}),
					circuit::gate(gates::Hadamard{circuit::Qubit{0}})),
			circuit::RegisterShape{cosine->circuit().shape().qubits + 1});
	auto const combination_end = Clock::now();
	require(combined.has_value(), "coherent SELECT freezing rejected");
	circuit::walk(*combined, [&](circuit::NodeView const& node) {
		if (node.gate_name == "dense_unitary")
			++output.source_oracle_occurrences;
	});
	output.expected_source_oracle_occurrences =
			2 * (cosine->degree() + sine->degree());
	require(output.source_oracle_occurrences ==
	            output.expected_source_oracle_occurrences,
	        "source-oracle count disagrees with the actual composed circuit");
	output.circuit_persistent_host_bytes =
			circuit::storage_stats(*combined).total_unique_persistent_host_bytes;
	auto const preparation_start = Clock::now();
	auto prepared =
			qsvt_tools::backend::quest::QuESTExecutor{}.prepare(*combined);
	auto const preparation_end = Clock::now();
	require(prepared.has_value(), "QuEST preparation rejected");
	auto const prepared_stats = prepared->stats();
	require(
			prepared_stats.host_model_arithmetic_complete && !prepared_stats.overflow,
			"prepared memory model incomplete");
	output.prepared_host_model_bytes =
			prepared_stats.total_modeled_prepared_host_bytes;
	output.native_host_element_bytes = prepared_stats.native_host_element_bytes;
	output.prepared_workspace_capacity_bytes =
			prepared_stats.host_capacity_bytes.execution_workspace_capacity_bytes;
	output.prepared_instructions = prepared_stats.instruction_count;
	auto reg = Register{static_cast<int>(combined->shape().qubits)};
	auto const dimension = static_cast<std::size_t>(reg.value.numAmps);
	output.statevector_payload_bytes = dimension * sizeof(qcomp);
	auto logical = Eigen::Matrix2cd{};
	for (Eigen::Index column = 0; column < 2; ++column) {
		Eigen::VectorXcd basis = Eigen::VectorXcd::Zero(2);
		basis(column) = 1;
		auto embedded = reference::embed(*cosine->input_layout(), basis,
		                                 cosine->circuit().shape().qubits);
		auto amplitudes = std::vector<qcomp>(dimension);
		for (Eigen::Index index = 0; index < embedded.size(); ++index)
			amplitudes[2 * static_cast<std::size_t>(index)] =
					qcomp{embedded(index).real(), embedded(index).imag()};
		setQuregAmps(reg.value, 0, amplitudes);
		auto const execution_start = Clock::now();
		auto executed = prepared->execute(reg.value);
		auto const execution_end = Clock::now();
		require(executed.has_value(), "QuEST SELECT execution rejected");
		output.execution_ns += ns(execution_start, execution_end);
		auto actual = getQuregAmps(reg.value, 0, reg.value.numAmps);
		auto selected = Eigen::VectorXcd{embedded.size()};
		for (std::size_t index = 0; index < actual.size(); ++index)
			output.full_register_mass[static_cast<std::size_t>(column)] +=
					std::norm(actual[index]);
		for (Eigen::Index index = 0; index < selected.size(); ++index) {
			auto const value = actual[2 * static_cast<std::size_t>(index)];
			selected(index) = Complex{std::real(value), std::imag(value)};
		}
		logical.col(column) =
				reference::extract(*cosine->output_layout(), selected);
		output.logical_success_mass[static_cast<std::size_t>(column)] =
				logical.col(column).squaredNorm();
		require(
				std::abs(output.full_register_mass[static_cast<std::size_t>(column)] -
				         1) < 1e-11,
				"coherent circuit lost full-register norm");
	}
	auto const ideal =
			(output.application_amplitude * propagator(input.physical_time)).eval();
	output.matrix_frobenius_error = (logical - ideal).norm();
	output.normalized_matrix_frobenius_error =
			output.matrix_frobenius_error / output.application_amplitude;
	output.wrong_sign_reference_distance =
			(logical -
			 output.application_amplitude * propagator(-input.physical_time))
					.norm();
	output.double_alpha_reference_distance =
			(logical - output.application_amplitude *
			               propagator(input.encoding_alpha * input.physical_time))
					.norm();
	output.ideal_logical_success_mass =
			output.application_amplitude * output.application_amplitude;
	output.accuracy_accepted =
			output.normalized_matrix_frobenius_error <=
			std::sqrt(2.0) * input.normalized_accuracy_threshold + 1e-7;
	for (Eigen::Index row = 0; row < 2; ++row)
		for (Eigen::Index col = 0; col < 2; ++col) {
			auto const value = logical(row, col);
			output.extracted_logical_matrix[static_cast<std::size_t>(2 * row + col)] =
					{bench::scalar_text(value.real()), bench::scalar_text(value.imag())};
		}
	output.transform_build_ns = ns(transform_start, transform_end);
	output.combination_build_ns = ns(combination_start, combination_end);
	output.preparation_ns = ns(preparation_start, preparation_end);
	return output;
}
}  // namespace

auto main(int argc, char** argv) -> int {
	auto app = CLI::App{
			"Validate saved Hamiltonian phase artifacts by coherent QuEST SELECT"};
	auto input_path = std::string{}, output_path = std::string{};
	app.add_option("--input", input_path)->required();
	app.add_option("--output", output_path)->required();
	CLI11_PARSE(app, argc, argv);
	try {
		auto source = std::ifstream{input_path};
		auto text = std::string{std::istreambuf_iterator<char>{source},
		                        std::istreambuf_iterator<char>{}};
		auto input = Input{};
		require(!glz::read_json(input, text), "cannot parse action input");
		auto environment = Environment{};
		auto output =
				run(input);  // All native resource owners die before environment.
		auto serialized = glz::write_json(output);
		require(serialized.has_value(), "cannot serialize action result");
		auto destination = std::ofstream{output_path};
		destination << *serialized << '\n';
		require(static_cast<bool>(destination), "cannot write action result");
		return 0;
	} catch (std::exception const& error) {
		std::fprintf(stderr, "Hamiltonian action: %s\n", error.what());
		return 1;
	}
}
