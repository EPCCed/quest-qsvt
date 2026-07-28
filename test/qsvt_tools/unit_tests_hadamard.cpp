#include <hadamard.hpp>

#include <backend/quest_executor.hpp>
#include <circuit.hpp>
#include <gates.hpp>
#include <gqsvt.hpp>
#include <standard_qsvt.hpp>

#include "backend/quest/detail/prepared_transform_stages.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cfenv>
#include <cmath>
#include <complex>
#include <expected>
#include <numbers>
#include <utility>

namespace {

using qsvt_tools::backend::quest::QuESTExecutor;
using qsvt_tools::circuit::Qubit;
namespace circuit = qsvt_tools::circuit;
namespace hadamard = qsvt_tools::hadamard;

class QuregOwner final {
 public:
	explicit QuregOwner(std::uint32_t qubits)
			: value_{createQureg(static_cast<int>(qubits))} {}
	~QuregOwner() { destroyQureg(value_); }
	QuregOwner(QuregOwner const&) = delete;
	auto operator=(QuregOwner const&) -> QuregOwner& = delete;
	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

class ScopedRoundingMode final {
 public:
	explicit ScopedRoundingMode(int mode) : previous_{std::fegetround()} {
		REQUIRE(std::fesetround(mode) == 0);
	}
	~ScopedRoundingMode() { std::fesetround(previous_); }
	ScopedRoundingMode(ScopedRoundingMode const&) = delete;
	auto operator=(ScopedRoundingMode const&) -> ScopedRoundingMode& = delete;

 private:
	int previous_{};
};

auto identity_circuit() -> circuit::UnitaryCircuit {
	auto payload = circuit::make_unitary(Eigen::Matrix2cd::Identity());
	REQUIRE(payload);
	auto frozen = circuit::freeze(
			circuit::gate(qsvt_tools::gates::DenseUnitary{{Qubit{0U}}, *payload}),
			circuit::RegisterShape{1U});
	REQUIRE(frozen);
	return std::move(*frozen);
}

auto complex_states() -> hadamard::OverlapStates {
	auto psi = Eigen::Vector2cd::Zero().eval();
	psi(0) = 1.0;
	auto phi = Eigen::Vector2cd::Zero().eval();
	phi(0) = std::complex<double>{0.3, -0.4};
	phi(1) = std::sqrt(3.0) / 2.0;
	return {.psi = std::move(psi), .phi = std::move(phi)};
}

auto distinct_projected_encoding()
		-> qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit {
	auto constexpr inverse_sqrt_two = 0.707106781186547524400844362104849039;
	auto left = Eigen::MatrixXcd::Constant(2, 1, inverse_sqrt_two).eval();
	auto right = Eigen::MatrixXcd::Zero(2, 1).eval();
	right(0, 0) = inverse_sqrt_two;
	right(1, 0) = std::complex<double>{0.0, inverse_sqrt_two};
	auto encoding = qsvt_tools::encoding::from_block_encoding(
			qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
					.U = Eigen::Matrix2cd::Identity(),
					.PiL = std::move(left),
					.PiR = std::move(right),
					.alpha = 1.0,
			});
	REQUIRE(encoding);
	return std::move(*encoding);
}

auto identity_projected_encoding()
		-> qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit {
	auto encoding = qsvt_tools::encoding::from_block_encoding(
			qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
					.U = Eigen::Matrix2cd::Identity(),
					.PiL = Eigen::Matrix2cd::Identity(),
					.PiR = Eigen::Matrix2cd::Identity(),
					.alpha = 1.0,
			});
	REQUIRE(encoding);
	return std::move(*encoding);
}

auto direct_gqsvt_transform() -> qsvt_tools::GQSVTTransform {
	auto source = qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
			.U = (Eigen::Matrix2cd{} << 1.0, 0.0, 0.0, -1.0).finished(),
			.PiL = Eigen::Matrix2cd::Identity(),
			.PiR = Eigen::Matrix2cd::Identity(),
			.alpha = 1.0,
	};
	auto encoding = qsvt_tools::encoding::from_block_encoding(source);
	REQUIRE(encoding);
	auto const root_three_over_two = std::sqrt(3.0) / 2.0;
	auto control = (Eigen::Matrix2cd{} << std::complex<double>{0.0, 0.5},
	                -root_three_over_two, root_three_over_two,
	                std::complex<double>{0.0, -0.5})
	                   .finished();
	auto controls = qsvt_tools::GQSVTControls::direct(
			qsp_tools::solvers::GQSPControlSequence<double>{
					.gates = {std::move(control)}});
	REQUIRE(controls);
	auto transform = qsvt_tools::create_gqsvt_transform(
			*encoding, *controls, qsvt_tools::GQSVTPostselection::None,
			qsvt_tools::GQSVTStrategy::DirectHermitian);
	REQUIRE(transform);
	return std::move(*transform);
}

auto odd_multiplication_transform() -> qsvt_tools::GQSVTTransform {
	auto controls = qsvt_tools::GQSVTControls::reduced_odd(
			qsp_tools::solvers::GQSPControlSequence<double>{
					.gates = {Eigen::Matrix2cd::Identity(),
	                  Eigen::Matrix2cd::Identity()}});
	REQUIRE(controls);
	auto transform = qsvt_tools::create_gqsvt_transform(
			distinct_projected_encoding(), *controls,
			qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Multiplication);
	REQUIRE(transform);
	return std::move(*transform);
}

auto zero_odd_multiplication_transform() -> qsvt_tools::GQSVTTransform {
	auto source = qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
			.U = (Eigen::Matrix2cd{} << 1.0, 0.0, 0.0, std::complex<double>{0.0, 1.0})
	             .finished(),
			.PiL = Eigen::Vector2cd{1.0, 1.0} / std::sqrt(2.0),
			.PiR = Eigen::Vector2cd{1.0, std::complex<double>{0.0, 1.0}} /
	           std::sqrt(2.0),
			.alpha = 1.0,
	};
	auto encoding = qsvt_tools::encoding::from_block_encoding(source);
	REQUIRE(encoding);
	auto controls = qsvt_tools::GQSVTControls::reduced_odd(
			qsp_tools::solvers::GQSPControlSequence<double>{
					.gates = {Eigen::Matrix2cd::Identity(),
	                  Eigen::Matrix2cd::Identity()}});
	REQUIRE(controls);
	auto transform = qsvt_tools::create_gqsvt_transform(
			*encoding, *controls, qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Multiplication);
	REQUIRE(transform);
	return std::move(*transform);
}

auto rectangular_projected_encoding()
		-> qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit {
	auto left = Eigen::MatrixXcd::Zero(4, 2).eval();
	left.topRows(2).setIdentity();
	auto right = Eigen::MatrixXcd::Zero(4, 1).eval();
	right(0, 0) = 1.0;
	auto encoding = qsvt_tools::encoding::from_block_encoding(
			qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
					.U = Eigen::Matrix4cd::Identity(),
					.PiL = std::move(left),
					.PiR = std::move(right),
					.alpha = 1.0,
			});
	REQUIRE(encoding);
	return std::move(*encoding);
}

}  // namespace

TEST_CASE("Typed Hadamard overlap preserves the 0.3+0.4i convention",
          "[unit][hadamard][typed][complex]") {
	auto const unitary = identity_circuit();
	auto const states = complex_states();

	for (auto const active_state : {false, true}) {
		CAPTURE(active_state);
		auto result = hadamard::run_overlap(
				QuESTExecutor{}, unitary, states,
				hadamard::OverlapOptions{.active_state = active_state,
		                             .scale = 1.0,
		                             .solution_norm = std::nullopt});
		REQUIRE(result);
		CHECK_THAT(result->overlap.real(), Catch::Matchers::WithinAbs(0.3, 2e-10));
		CHECK_THAT(result->overlap.imag(), Catch::Matchers::WithinAbs(0.4, 2e-10));
		CHECK_THAT(result->overlap_modulus, Catch::Matchers::WithinAbs(0.5, 2e-10));
		CHECK_THAT(result->transformed_state_norm,
		           Catch::Matchers::WithinAbs(1.0, 2e-10));
		CHECK_THAT(result->total_success_probability,
		           Catch::Matchers::WithinAbs(1.0, 2e-10));
		CHECK_THAT(result->active_probability_absolute,
		           Catch::Matchers::WithinAbs(0.5, 2e-10));
		CHECK_THAT(result->real.zero_probability_absolute,
		           Catch::Matchers::WithinAbs(0.65, 2e-10));
		CHECK_THAT(result->imaginary.zero_probability_absolute,
		           Catch::Matchers::WithinAbs(0.70, 2e-10));
	}
}

TEST_CASE("Typed Hadamard overlap prepares once and remains warm",
          "[unit][hadamard][typed][prepared]") {
	auto const unitary = identity_circuit();
	auto prepared =
			hadamard::prepare_overlap(QuESTExecutor{}, unitary, complex_states());
	REQUIRE(prepared);
	auto const cold = prepared->stats();
	CHECK(cold.prepared_programs == 3U);
	CHECK(cold.observation_count == 0U);
	CHECK(cold.real_readout_program.instruction_count == 1U);
	CHECK(cold.imaginary_readout_program.instruction_count == 2U);

	auto first = prepared->observe();
	REQUIRE(first);
	auto const after_first = prepared->stats();
	REQUIRE(after_first.last_coherent_execution);
	REQUIRE(after_first.last_real_readout_execution);
	REQUIRE(after_first.last_imaginary_readout_execution);
	CHECK(after_first.last_coherent_execution->preparation_storage_blocks == 0U);
	CHECK(after_first.last_coherent_execution->application_storage_blocks == 0U);
	CHECK(after_first.last_coherent_execution->native_matrix_compilations == 0U);
	CHECK(after_first.last_real_readout_execution->preparation_storage_blocks ==
	      0U);
	CHECK(after_first.last_real_readout_execution->application_storage_blocks ==
	      0U);
	CHECK(after_first.last_real_readout_execution->native_matrix_compilations ==
	      0U);
	CHECK(after_first.last_imaginary_readout_execution
	          ->preparation_storage_blocks == 0U);
	CHECK(after_first.last_imaginary_readout_execution
	          ->application_storage_blocks == 0U);
	CHECK(after_first.last_imaginary_readout_execution
	          ->native_matrix_compilations == 0U);
	CHECK(after_first.prepared_programs == cold.prepared_programs);
	CHECK(after_first.coherent_program.instruction_count ==
	      cold.coherent_program.instruction_count);
	CHECK(after_first.coherent_program.native_matrix_compilations ==
	      cold.coherent_program.native_matrix_compilations);
	CHECK(after_first.coherent_program.live_native_handles ==
	      cold.coherent_program.live_native_handles);
	CHECK(after_first.real_readout_program.instruction_count ==
	      cold.real_readout_program.instruction_count);
	CHECK(after_first.real_readout_program.native_matrix_compilations ==
	      cold.real_readout_program.native_matrix_compilations);
	CHECK(after_first.imaginary_readout_program.instruction_count ==
	      cold.imaginary_readout_program.instruction_count);
	CHECK(after_first.imaginary_readout_program.native_matrix_compilations ==
	      cold.imaginary_readout_program.native_matrix_compilations);

	auto second = prepared->observe();
	REQUIRE(second);
	auto const after_second = prepared->stats();
	CHECK(after_second.observation_count == 2U);
	REQUIRE(after_second.last_coherent_execution);
	REQUIRE(after_second.last_real_readout_execution);
	REQUIRE(after_second.last_imaginary_readout_execution);
	CHECK(after_second.last_coherent_execution->preparation_storage_blocks == 0U);
	CHECK(after_second.last_coherent_execution->application_storage_blocks == 0U);
	CHECK(after_second.last_coherent_execution->native_matrix_compilations == 0U);
	CHECK(after_second.last_real_readout_execution->preparation_storage_blocks ==
	      0U);
	CHECK(after_second.last_real_readout_execution->application_storage_blocks ==
	      0U);
	CHECK(after_second.last_real_readout_execution->native_matrix_compilations ==
	      0U);
	CHECK(after_second.last_imaginary_readout_execution
	          ->preparation_storage_blocks == 0U);
	CHECK(after_second.last_imaginary_readout_execution
	          ->application_storage_blocks == 0U);
	CHECK(after_second.last_imaginary_readout_execution
	          ->native_matrix_compilations == 0U);
	CHECK(after_second.coherent_program.native_matrix_compilations ==
	      cold.coherent_program.native_matrix_compilations);
	CHECK(after_second.real_readout_program.native_matrix_compilations ==
	      cold.real_readout_program.native_matrix_compilations);
	CHECK(after_second.imaginary_readout_program.native_matrix_compilations ==
	      cold.imaginary_readout_program.native_matrix_compilations);
	CHECK_THAT(second->overlap.real(),
	           Catch::Matchers::WithinAbs(first->overlap.real(), 2e-10));
	CHECK_THAT(second->overlap.imag(),
	           Catch::Matchers::WithinAbs(first->overlap.imag(), 2e-10));
}

TEST_CASE("Prepared overlap move and execution failures stay structured",
          "[unit][hadamard][typed][prepared][errors]") {
	auto unitary = identity_circuit();
	auto prepared =
			hadamard::prepare_overlap(QuESTExecutor{}, unitary, complex_states());
	REQUIRE(prepared);
	auto moved = std::move(*prepared);
	CHECK_FALSE(prepared->valid());
	auto moved_from = prepared->observe();
	REQUIRE_FALSE(moved_from);
	CHECK(moved_from.error().code ==
	      hadamard::HadamardErrorCode::resource_preparation_failed);

	{
		auto rounding = ScopedRoundingMode{FE_DOWNWARD};
		auto rejected = moved.observe();
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error().code ==
		      hadamard::HadamardErrorCode::execution_failed);
		REQUIRE(std::holds_alternative<qsvt_tools::backend::quest::ExecutionError>(
				rejected.error().cause));
		CHECK(std::get<qsvt_tools::backend::quest::ExecutionError>(
							rejected.error().cause)
		          .code == qsvt_tools::backend::quest::ExecutionErrorCode::
		                       numeric_environment_changed);
	}
	auto recovered = moved.observe();
	REQUIRE(recovered);
}

TEST_CASE("Typed Hadamard admission rejects invalid states and scales",
          "[unit][hadamard][typed][admission]") {
	auto unitary = identity_circuit();
	auto states = complex_states();
	auto unequal = states;
	unequal.phi = Eigen::VectorXcd::Ones(1).eval();
	auto bad_dimension =
			hadamard::prepare_overlap(QuESTExecutor{}, unitary, unequal);
	REQUIRE_FALSE(bad_dimension);
	CHECK(bad_dimension.error().code ==
	      hadamard::HadamardErrorCode::invalid_state_dimension);

	auto nonfinite = states;
	nonfinite.psi(0) = std::numeric_limits<double>::infinity();
	auto bad_state =
			hadamard::prepare_overlap(QuESTExecutor{}, unitary, nonfinite);
	REQUIRE_FALSE(bad_state);
	CHECK(bad_state.error().code ==
	      hadamard::HadamardErrorCode::state_not_normalized);

	auto bad_scale = hadamard::prepare_overlap(
			QuESTExecutor{}, unitary, states,
			hadamard::OverlapOptions{
					.active_state = true, .scale = 0.0, .solution_norm = std::nullopt});
	REQUIRE_FALSE(bad_scale);
	CHECK(bad_scale.error().code == hadamard::HadamardErrorCode::invalid_scale);

	auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
			std::array{0.26179938779914946, 0.26179938779914946});
	REQUIRE(phases);
	auto transform = qsvt_tools::create_qsvt_transform(
			rectangular_projected_encoding(), *phases);
	REQUIRE(transform);
	auto wrong_logical = hadamard::prepare_overlap(
			QuESTExecutor{}, *transform,
			hadamard::OverlapStates{.psi = Eigen::Vector2cd{1.0, 0.0},
	                            .phi = Eigen::Vector2cd{1.0, 0.0}});
	REQUIRE_FALSE(wrong_logical);
	CHECK(wrong_logical.error().code ==
	      hadamard::HadamardErrorCode::invalid_state_dimension);
}

TEST_CASE(
		"Transform overlap admits unequal input and output logical dimensions",
		"[unit][hadamard][typed][standard][rectangular]") {
	auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
			std::array{0.26179938779914946, 0.26179938779914946});
	REQUIRE(phases);
	auto transform = qsvt_tools::create_qsvt_transform(
			rectangular_projected_encoding(), *phases);
	REQUIRE(transform);
	auto psi = Eigen::VectorXcd::Ones(1).eval();
	auto phi = Eigen::VectorXcd::Zero(2).eval();
	phi(0) = 1.0;
	auto result = hadamard::run_overlap(
			QuESTExecutor{}, *transform,
			hadamard::OverlapStates{.psi = std::move(psi), .phi = std::move(phi)});
	REQUIRE(result);
	CHECK_THAT(result->overlap.real(), Catch::Matchers::WithinAbs(0.5, 2e-10));
	CHECK_THAT(result->overlap.imag(), Catch::Matchers::WithinAbs(0.0, 2e-10));
	CHECK_THAT(result->transformed_state_norm,
	           Catch::Matchers::WithinAbs(0.5, 2e-10));
	CHECK_THAT(result->total_success_probability,
	           Catch::Matchers::WithinAbs(5.0 / 8.0, 2e-10));
	CHECK_THAT(result->active_probability_absolute,
	           Catch::Matchers::WithinAbs(1.0 / 8.0, 2e-10));
}

TEST_CASE("Standard QSVT overlap uses distinct input and output layouts",
          "[unit][hadamard][typed][standard]") {
	auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
			std::array{0.26179938779914946, 0.26179938779914946});
	REQUIRE(phases);
	auto transform =
			qsvt_tools::create_qsvt_transform(distinct_projected_encoding(), *phases);
	REQUIRE(transform);
	auto logical = Eigen::VectorXcd::Ones(1).eval();
	auto result = hadamard::run_overlap(
			QuESTExecutor{}, *transform,
			hadamard::OverlapStates{.psi = logical, .phi = logical});
	REQUIRE(result);
	CHECK_THAT(result->overlap.real(), Catch::Matchers::WithinAbs(0.25, 2e-10));
	CHECK_THAT(result->overlap.imag(), Catch::Matchers::WithinAbs(0.25, 2e-10));
	CHECK_THAT(result->transformed_state_norm,
	           Catch::Matchers::WithinAbs(1.0 / (2.0 * std::sqrt(2.0)), 2e-10));
	CHECK_THAT(result->total_success_probability,
	           Catch::Matchers::WithinAbs(9.0 / 16.0, 2e-10));
	CHECK_THAT(result->active_probability_absolute,
	           Catch::Matchers::WithinAbs(1.0 / 16.0, 2e-10));
	CHECK_THAT(result->real.zero_probability_absolute,
	           Catch::Matchers::WithinAbs(13.0 / 32.0, 2e-10));
	CHECK_THAT(result->imaginary.zero_probability_absolute,
	           Catch::Matchers::WithinAbs(13.0 / 32.0, 2e-10));
}

TEST_CASE("Typed Hadamard overlap preserves controlled global phase",
          "[unit][hadamard][typed][controls][global-phase]") {
	auto const phase = std::polar(1.0, std::numbers::pi / 3.0);
	auto payload = circuit::make_unitary(phase * Eigen::Matrix4cd::Identity());
	REQUIRE(payload);
	auto inner_controls = circuit::Controls::make(std::array{
			circuit::Control{.qubit = Qubit{1U}, .on = true},
			circuit::Control{.qubit = Qubit{3U}, .on = false},
	});
	REQUIRE(inner_controls);
	auto unitary = circuit::freeze(
			circuit::control(circuit::gate(qsvt_tools::gates::DenseUnitary{
													 {Qubit{4U}, Qubit{2U}}, *payload}),
	                     std::move(*inner_controls)),
			circuit::RegisterShape{5U});
	REQUIRE(unitary);
	auto state = Eigen::VectorXcd::Zero(32).eval();
	state(Eigen::Index{1} << 1) = 1.0;
	for (auto const active_state : {false, true}) {
		auto result = hadamard::run_overlap(
				QuESTExecutor{}, *unitary,
				hadamard::OverlapStates{.psi = state, .phi = state},
				hadamard::OverlapOptions{.active_state = active_state,
		                             .scale = 1.0,
		                             .solution_norm = std::nullopt});
		REQUIRE(result);
		CHECK_THAT(result->overlap.real(), Catch::Matchers::WithinAbs(0.5, 2e-10));
		CHECK_THAT(result->overlap.imag(),
		           Catch::Matchers::WithinAbs(std::sqrt(3.0) / 2.0, 2e-10));
		CHECK_THAT(result->overlap_modulus, Catch::Matchers::WithinAbs(1.0, 2e-10));
	}
}

TEST_CASE("Typed Hadamard overlap preserves noncanonical target order",
          "[unit][hadamard][typed][controls][target-order]") {
	auto const phase = std::polar(1.0, std::numbers::pi / 3.0);
	auto ordered = Eigen::Matrix4cd::Zero().eval();
	for (auto basis = Eigen::Index{}; basis < ordered.rows(); ++basis) {
		ordered(basis ^ Eigen::Index{1}, basis) = phase;
	}
	auto payload = circuit::make_unitary(std::move(ordered));
	REQUIRE(payload);
	auto inner_controls = circuit::Controls::make(std::array{
			circuit::Control{.qubit = Qubit{1U}, .on = true},
			circuit::Control{.qubit = Qubit{3U}, .on = false},
	});
	REQUIRE(inner_controls);
	auto unitary = circuit::freeze(
			circuit::control(circuit::gate(qsvt_tools::gates::DenseUnitary{
													 {Qubit{4U}, Qubit{2U}}, *payload}),
	                     std::move(*inner_controls)),
			circuit::RegisterShape{5U});
	REQUIRE(unitary);
	auto psi = Eigen::VectorXcd::Zero(32).eval();
	psi((Eigen::Index{1} << 1) | (Eigen::Index{1} << 2)) = 1.0;
	auto phi = Eigen::VectorXcd::Zero(32).eval();
	phi((Eigen::Index{1} << 1) | (Eigen::Index{1} << 2) |
	    (Eigen::Index{1} << 4)) = 1.0;
	for (auto const active_state : {false, true}) {
		auto result = hadamard::run_overlap(
				QuESTExecutor{}, *unitary,
				hadamard::OverlapStates{.psi = psi, .phi = phi},
				hadamard::OverlapOptions{.active_state = active_state,
		                             .scale = 1.0,
		                             .solution_norm = std::nullopt});
		REQUIRE(result);
		CHECK_THAT(result->overlap.real(), Catch::Matchers::WithinAbs(0.5, 2e-10));
		CHECK_THAT(result->overlap.imag(),
		           Catch::Matchers::WithinAbs(std::sqrt(3.0) / 2.0, 2e-10));
	}
}

TEST_CASE("QSVT inverse scaling uses absolute active probability",
          "[unit][hadamard][typed][inverse]") {
	auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
			std::array{0.25268025514207865});
	REQUIRE(phases);
	auto transform =
			qsvt_tools::create_qsvt_transform(identity_projected_encoding(), *phases);
	REQUIRE(transform);
	auto result = hadamard::run_overlap(
			QuESTExecutor{}, *transform, complex_states(),
			hadamard::OverlapOptions{
					.active_state = true, .scale = 4.0, .solution_norm = std::nullopt});
	REQUIRE(result);
	CHECK_THAT(result->overlap.real(), Catch::Matchers::WithinAbs(0.3, 2e-10));
	CHECK_THAT(result->overlap.imag(), Catch::Matchers::WithinAbs(0.4, 2e-10));
	CHECK_THAT(result->transformed_state_norm,
	           Catch::Matchers::WithinAbs(1.0, 2e-10));
	CHECK_THAT(result->overlap_modulus, Catch::Matchers::WithinAbs(0.5, 2e-10));
	CHECK_THAT(result->total_success_probability,
	           Catch::Matchers::WithinAbs(17.0 / 32.0, 2e-10));
	CHECK_THAT(result->active_probability_absolute,
	           Catch::Matchers::WithinAbs(1.0 / 32.0, 2e-10));
	CHECK_THAT(result->real.zero_probability_absolute,
	           Catch::Matchers::WithinAbs(97.0 / 320.0, 2e-10));
	CHECK_THAT(result->imaginary.zero_probability_absolute,
	           Catch::Matchers::WithinAbs(101.0 / 320.0, 2e-10));
}

TEST_CASE("Direct GQSVT overlap preserves its absolute degree-zero phase",
          "[unit][hadamard][typed][gqsvt][direct]") {
	auto transform = direct_gqsvt_transform();
	auto psi = Eigen::Vector2cd::Zero().eval();
	psi(0) = 1.0;
	auto phi = Eigen::Vector2cd::Zero().eval();
	phi(0) = std::complex<double>{0.6, -0.8};
	for (auto const active_state : {false, true}) {
		auto result = hadamard::run_overlap(
				QuESTExecutor{}, transform,
				hadamard::OverlapStates{.psi = psi, .phi = phi},
				hadamard::OverlapOptions{.active_state = active_state,
		                             .scale = 1.0,
		                             .solution_norm = std::nullopt});
		REQUIRE(result);
		CHECK_THAT(result->overlap.real(), Catch::Matchers::WithinAbs(-0.4, 2e-10));
		CHECK_THAT(result->overlap.imag(), Catch::Matchers::WithinAbs(0.3, 2e-10));
		CHECK_THAT(result->transformed_state_norm,
		           Catch::Matchers::WithinAbs(0.5, 2e-10));
		CHECK_THAT(result->total_success_probability,
		           Catch::Matchers::WithinAbs(5.0 / 8.0, 2e-10));
	}
}

TEST_CASE("Odd multiplication overlap consumes the entire staged plan",
          "[unit][hadamard][typed][gqsvt][multiplication][odd]") {
	auto transform = odd_multiplication_transform();
	auto logical = Eigen::VectorXcd::Ones(1).eval();
	for (auto const active_state : {false, true}) {
		auto prepared = hadamard::prepare_overlap(
				QuESTExecutor{}, transform,
				hadamard::OverlapStates{.psi = logical, .phi = logical},
				hadamard::OverlapOptions{.active_state = active_state,
		                             .scale = 1.0,
		                             .solution_norm = std::nullopt});
		REQUIRE(prepared);
		auto const cold = prepared->stats();
		REQUIRE(cold.staged_transform);
		CHECK(cold.staged_transform->unique_projectors == 2U);
		CHECK(cold.staged_transform->projector_cache_hits == 1U);
		CHECK(cold.staged_transform->continuation_instruction_count > 0U);
		auto result = prepared->observe();
		REQUIRE(result);
		auto const warm = prepared->stats();
		REQUIRE(warm.last_coherent_execution);
		CHECK(warm.last_coherent_execution->preparation_storage_blocks == 0U);
		CHECK(warm.last_coherent_execution->application_storage_blocks == 0U);
		CHECK(warm.last_coherent_execution->native_matrix_compilations == 0U);
		REQUIRE(warm.staged_transform);
		CHECK(warm.staged_transform->last_execution.preparation_storage_blocks ==
		      0U);
		CHECK(warm.staged_transform->last_execution.application_storage_blocks ==
		      0U);
		CHECK(warm.staged_transform->last_execution.native_matrix_compilations ==
		      0U);
		CHECK_THAT(result->overlap.real(), Catch::Matchers::WithinAbs(0.25, 2e-10));
		CHECK_THAT(result->overlap.imag(), Catch::Matchers::WithinAbs(0.25, 2e-10));
		CHECK_THAT(result->transformed_state_norm,
		           Catch::Matchers::WithinAbs(1.0 / (2.0 * std::sqrt(2.0)), 2e-10));
		CHECK_THAT(result->total_success_probability,
		           Catch::Matchers::WithinAbs(9.0 / 16.0, 2e-10));
		CHECK_THAT(result->active_probability_absolute,
		           Catch::Matchers::WithinAbs(1.0 / 16.0, 2e-10));
	}
}

TEST_CASE("Controlled transform stages preserve an inactive sentinel bitwise",
          "[unit][hadamard][typed][gqsvt][stages][sentinel]") {
	namespace detail = qsvt_tools::backend::quest::detail;
	auto transform = odd_multiplication_transform();
	auto stages = detail::prepare_transform_stages(
			QuESTExecutor{}, transform,
			detail::TransformBranch{
					.outer = Qubit{0U}, .on = true, .offset = circuit::QubitOffset{1}});
	REQUIRE(stages);
	auto state = QuregOwner{(*stages)->required_qubits};
	auto const sentinel = (qindex{1} << (*stages)->required_qubits) - qindex{2};
	initClassicalState(state.get(), sentinel);
	auto const before = getQuregAmps(state.get(), 0, state.get().numAmps);
	for (auto const stage : {
					 detail::testing::TransformStage::input_projector,
					 detail::testing::TransformStage::main_unitary,
					 detail::testing::TransformStage::bridge_projector,
					 detail::testing::TransformStage::continuation_unitary,
					 detail::testing::TransformStage::output_projector,
			 }) {
		auto executed =
				detail::testing::execute_transform_stage(**stages, stage, state.get());
		REQUIRE(executed);
		CHECK(getQuregAmps(state.get(), 0, state.get().numAmps) == before);
	}
}

TEST_CASE("Odd multiplication returns a valid zero active-success row",
          "[unit][hadamard][typed][gqsvt][multiplication][zero]") {
	auto transform = zero_odd_multiplication_transform();
	auto logical = Eigen::VectorXcd::Ones(1).eval();
	for (auto const active_state : {false, true}) {
		auto result = hadamard::run_overlap(
				QuESTExecutor{}, transform,
				hadamard::OverlapStates{.psi = logical, .phi = logical},
				hadamard::OverlapOptions{.active_state = active_state,
		                             .scale = 1.0,
		                             .solution_norm = std::nullopt});
		REQUIRE(result);
		CHECK_THAT(result->overlap.real(), Catch::Matchers::WithinAbs(0.0, 2e-10));
		CHECK_THAT(result->overlap.imag(), Catch::Matchers::WithinAbs(0.0, 2e-10));
		CHECK_THAT(result->transformed_state_norm,
		           Catch::Matchers::WithinAbs(0.0, 2e-10));
		CHECK_THAT(result->total_success_probability,
		           Catch::Matchers::WithinAbs(0.5, 2e-10));
		CHECK_THAT(result->active_probability_absolute,
		           Catch::Matchers::WithinAbs(0.0, 2e-10));
	}
}
