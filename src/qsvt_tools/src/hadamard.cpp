#include <hadamard.hpp>

#include <circuit.hpp>
#include <gates.hpp>

#include "backend/quest/detail/logical_projector.hpp"
#include "backend/quest/detail/native_api.hpp"
#include "backend/quest/detail/prepared_transform_stages.hpp"
#include "backend/quest/detail/statevector.hpp"
#include "backend/quest/detail/transform_transaction.hpp"
#include "hadamard_test_access.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <quest.h>
#include <Eigen/QR>

namespace qsvt_tools::hadamard {
namespace {

constexpr auto state_norm_tolerance = 1e-10;

[[nodiscard]] auto error(HadamardErrorCode code, std::string detail)
		-> HadamardError {
	return {.code = code, .detail = std::move(detail), .cause = {}};
}

template <class Cause>
[[nodiscard]] auto error(HadamardErrorCode code,
                         std::string detail,
                         Cause cause) -> HadamardError {
	return {.code = code, .detail = std::move(detail), .cause = std::move(cause)};
}

[[nodiscard]] auto native_prepare_error(
		backend::quest::detail::NativeError const& cause,
		std::string detail) -> HadamardError {
	auto prepared = backend::quest::PrepareError{
			.code =
					cause.code ==
									backend::quest::detail::NativeErrorCode::environment_inactive
							? backend::quest::PrepareErrorCode::environment_inactive
							: backend::quest::PrepareErrorCode::quest_validation_incompatible,
			.instruction_index = std::nullopt,
			.detail = detail,
	};
	return error(HadamardErrorCode::resource_preparation_failed,
	             std::move(detail), std::move(prepared));
}

[[nodiscard]] auto native_execution_error(
		backend::quest::detail::NativeError const& cause,
		std::string detail) -> backend::quest::ExecutionError {
	return {
			.code =
					cause.code ==
									backend::quest::detail::NativeErrorCode::environment_inactive
							? backend::quest::ExecutionErrorCode::environment_inactive
							: backend::quest::ExecutionErrorCode::preparation_failed,
			.instruction_index = std::nullopt,
			.qureg_invariant = std::nullopt,
			.preparation_cause = std::nullopt,
			.detail = std::move(detail),
	};
}

using NativeProjector = backend::quest::detail::PreparedLogicalProjector<
		backend::quest::detail::QuestNativeApi>;
using NativeStatevector = backend::quest::detail::UniqueStatevector<
		backend::quest::detail::QuestNativeApi>;

struct PreparedOutputProjector final {
	std::optional<NativeProjector> projector;
	std::vector<int> query;
	std::vector<int> ancillas;
	std::vector<int> states;
	std::optional<NativeStatevector> active_scratch;
	std::optional<NativeStatevector> inactive_scratch;
};

struct PreparedObservationResources final {
	backend::quest::PreparedCircuit real_readout;
	backend::quest::PreparedCircuit imaginary_readout;
	NativeStatevector state;
	NativeStatevector real_probe;
	NativeStatevector imaginary_probe;
};

[[nodiscard]] auto state_qubits(Eigen::Index dimension)
		-> std::optional<std::uint32_t> {
	if (dimension <= 0) {
		return std::nullopt;
	}
	auto const value = static_cast<std::uint64_t>(dimension);
	if (!std::has_single_bit(value)) {
		return std::nullopt;
	}
	return static_cast<std::uint32_t>(std::countr_zero(value));
}

[[nodiscard]] auto validate_state(Eigen::VectorXcd const& state,
                                  std::string_view name)
		-> std::expected<std::uint32_t, HadamardError> {
	auto const qubits = state_qubits(state.size());
	if (!qubits) {
		return std::unexpected(error(
				HadamardErrorCode::invalid_state_dimension,
				std::string{name} + " must have a nonempty power-of-two dimension"));
	}
	if (!state.allFinite()) {
		return std::unexpected(error(HadamardErrorCode::state_not_normalized,
		                             std::string{name} + " must be finite"));
	}
	if (std::abs(state.squaredNorm() - 1.0) > state_norm_tolerance) {
		return std::unexpected(error(HadamardErrorCode::state_not_normalized,
		                             std::string{name} + " must be normalized"));
	}
	return *qubits;
}

[[nodiscard]] auto validate_unitary_states(OverlapStates const& states)
		-> std::expected<std::uint32_t, HadamardError> {
	auto psi = validate_state(states.psi, "psi");
	auto phi = validate_state(states.phi, "phi");
	if (!psi || !phi) {
		return std::unexpected(psi ? phi.error() : psi.error());
	}
	if (states.psi.size() != states.phi.size()) {
		return std::unexpected(
				error(HadamardErrorCode::invalid_state_dimension,
		          "low-level unitary psi and phi dimensions must match"));
	}
	return *psi;
}

[[nodiscard]] auto validate_options(OverlapOptions const& options)
		-> std::expected<void, HadamardError> {
	if (!std::isfinite(options.scale) || options.scale == 0.0) {
		return std::unexpected(error(HadamardErrorCode::invalid_scale,
		                             "overlap scale must be finite and nonzero"));
	}
	if (options.solution_norm && (!std::isfinite(*options.solution_norm) ||
	                              *options.solution_norm <= 0.0)) {
		return std::unexpected(
				error(HadamardErrorCode::invalid_scale,
		          "solution norm must be finite and positive when supplied"));
	}
	return {};
}

[[nodiscard]] auto loader_payload(Eigen::VectorXcd const& state)
		-> std::expected<circuit::UnitaryHandle, HadamardError> {
	auto seed = Eigen::MatrixXcd::Identity(state.size(), state.size()).eval();
	seed.col(0) = state;
	auto qr = Eigen::HouseholderQR<Eigen::MatrixXcd>{seed};
	auto unitary = (qr.householderQ() *
	                Eigen::MatrixXcd::Identity(state.size(), state.size()))
	                   .eval();
	auto const alignment = state.dot(unitary.col(0));
	if (!std::isfinite(alignment.real()) || !std::isfinite(alignment.imag()) ||
	    std::abs(alignment) <= state_norm_tolerance) {
		return std::unexpected(error(
				HadamardErrorCode::circuit_construction_failed,
				"state loader orthogonalization produced an invalid first column"));
	}
	unitary.col(0) *= std::conj(alignment) / std::abs(alignment);
	if (!unitary.col(0).isApprox(state, state_norm_tolerance)) {
		return std::unexpected(error(
				HadamardErrorCode::circuit_construction_failed,
				"state loader does not map the zero state to the requested vector"));
	}
	auto payload = circuit::make_unitary(std::move(unitary));
	if (!payload) {
		return std::unexpected(error(HadamardErrorCode::circuit_construction_failed,
		                             "state loader is not unitary"));
	}
	return std::move(*payload);
}

[[nodiscard]] auto data_targets(std::uint32_t qubits)
		-> std::vector<circuit::Qubit> {
	auto targets = std::vector<circuit::Qubit>{};
	targets.reserve(qubits);
	std::ranges::transform(std::views::iota(std::uint32_t{1}, qubits + 1U),
	                       std::back_inserter(targets), [](std::uint32_t value) {
													 return circuit::Qubit{value};
												 });
	return targets;
}

[[nodiscard]] auto outer_control(bool state)
		-> std::expected<circuit::Controls, HadamardError> {
	auto const value = circuit::Control{.qubit = circuit::Qubit{0U}, .on = state};
	auto controls = circuit::Controls::make(std::span{&value, std::size_t{1}});
	if (!controls) {
		return std::unexpected(error(HadamardErrorCode::circuit_construction_failed,
		                             "outer Hadamard control is invalid"));
	}
	return std::move(*controls);
}

[[nodiscard]] auto prepare_observation_resources(
		backend::quest::QuESTExecutor const& executor,
		backend::quest::detail::QuestNativeApi& native,
		std::uint32_t required_qubits,
		bool active_state)
		-> std::expected<PreparedObservationResources, HadamardError> {
	auto const shape = circuit::RegisterShape{required_qubits};
	auto real = circuit::freeze(
			circuit::gate(gates::Hadamard{circuit::Qubit{0U}}), shape);
	auto imaginary = [&]() {
		if (active_state) {
			return circuit::freeze(
					circuit::sequence(
							circuit::adjoint(circuit::gate(gates::Phase{circuit::Qubit{0U}})),
							circuit::gate(gates::Hadamard{circuit::Qubit{0U}})),
					shape);
		}
		return circuit::freeze(
				circuit::sequence(circuit::gate(gates::Phase{circuit::Qubit{0U}}),
		                      circuit::gate(gates::Hadamard{circuit::Qubit{0U}})),
				shape);
	}();
	if (!real || !imaginary) {
		return std::unexpected(error(HadamardErrorCode::circuit_construction_failed,
		                             "Hadamard readout circuit freezing failed"));
	}
	auto prepared_real = executor.prepare(*real);
	if (!prepared_real) {
		return std::unexpected(error(HadamardErrorCode::resource_preparation_failed,
		                             "real Hadamard readout preparation failed: " +
		                                 prepared_real.error().detail,
		                             prepared_real.error()));
	}
	auto prepared_imaginary = executor.prepare(*imaginary);
	if (!prepared_imaginary) {
		return std::unexpected(
				error(HadamardErrorCode::resource_preparation_failed,
		          "imaginary Hadamard readout preparation failed: " +
		              prepared_imaginary.error().detail,
		          prepared_imaginary.error()));
	}
	auto state = NativeStatevector::create(native, required_qubits);
	if (!state) {
		return std::unexpected(
				native_prepare_error(state.error(), "statevector preparation failed"));
	}
	auto real_probe = NativeStatevector::create(native, required_qubits);
	if (!real_probe) {
		return std::unexpected(native_prepare_error(
				real_probe.error(), "real readout statevector preparation failed"));
	}
	auto imaginary_probe = NativeStatevector::create(native, required_qubits);
	if (!imaginary_probe) {
		return std::unexpected(native_prepare_error(
				imaginary_probe.error(),
				"imaginary readout statevector preparation failed"));
	}
	return PreparedObservationResources{
			.real_readout = std::move(*prepared_real),
			.imaginary_readout = std::move(*prepared_imaginary),
			.state = std::move(*state),
			.real_probe = std::move(*real_probe),
			.imaginary_probe = std::move(*imaginary_probe),
	};
}

[[nodiscard]] auto prepare_unitary_prefix(
		backend::quest::QuESTExecutor const& executor,
		circuit::UnitaryCircuit const& unitary,
		OverlapStates const& states,
		OverlapOptions const& options)
		-> std::expected<backend::quest::PreparedCircuit, HadamardError> {
	auto const source_qubits = circuit::required_qubits(unitary);
	auto const admitted_state_qubits = validate_unitary_states(states);
	if (!admitted_state_qubits) {
		return std::unexpected(admitted_state_qubits.error());
	}
	if (source_qubits == 0U || source_qubits != *admitted_state_qubits) {
		return std::unexpected(error(
				HadamardErrorCode::invalid_state_dimension,
				"state dimension does not match circuit::required_qubits(unitary)"));
	}
	if (source_qubits == std::numeric_limits<std::uint32_t>::max()) {
		return std::unexpected(error(HadamardErrorCode::invalid_state_dimension,
		                             "Hadamard register width overflows"));
	}
	if (auto valid = validate_options(options); !valid) {
		return std::unexpected(valid.error());
	}
	auto psi_loader = loader_payload(states.psi);
	if (!psi_loader) {
		return std::unexpected(psi_loader.error());
	}
	auto phi_loader = loader_payload(states.phi);
	if (!phi_loader) {
		return std::unexpected(phi_loader.error());
	}
	auto active = outer_control(options.active_state);
	auto inactive = outer_control(!options.active_state);
	if (!active || !inactive) {
		return std::unexpected(active ? inactive.error() : active.error());
	}
	auto const targets = data_targets(source_qubits);
	auto frozen = circuit::freeze(
			circuit::sequence(
					circuit::gate(gates::Hadamard{circuit::Qubit{0U}}),
					circuit::control(
							circuit::gate(gates::DenseUnitary{targets, *phi_loader}),
							std::move(*inactive)),
					circuit::control(
							circuit::gate(gates::DenseUnitary{targets, *psi_loader}),
							*active),
					circuit::control(circuit::shift(unitary, circuit::QubitOffset{1}),
	                         std::move(*active))),
			circuit::RegisterShape{source_qubits + 1U});
	if (!frozen) {
		return std::unexpected(error(HadamardErrorCode::circuit_construction_failed,
		                             "typed Hadamard prefix freezing failed"));
	}
	auto prepared = executor.prepare(*frozen);
	if (!prepared) {
		return std::unexpected(error(
				HadamardErrorCode::resource_preparation_failed,
				"typed Hadamard prefix preparation failed: " + prepared.error().detail,
				prepared.error()));
	}
	return std::move(*prepared);
}

[[nodiscard]] auto freeze_leaf(auto expression, circuit::RegisterShape shape)
		-> std::expected<circuit::UnitaryCircuit, HadamardError> {
	auto frozen = circuit::freeze(std::move(expression), shape);
	if (!frozen) {
		return std::unexpected(error(HadamardErrorCode::circuit_construction_failed,
		                             "logical state-loader leaf freezing failed"));
	}
	return std::move(*frozen);
}

[[nodiscard]] auto make_layout_loader(LogicalSubspaceLayout const& layout,
                                      Eigen::VectorXcd const& logical,
                                      circuit::RegisterShape shape)
		-> std::expected<circuit::UnitaryCircuit, HadamardError> {
	auto const& isometry = layout.isometry();
	if (!isometry || logical.size() != isometry->value().cols()) {
		return std::unexpected(
				error(HadamardErrorCode::invalid_state_dimension,
		          "logical state dimension does not match transform layout"));
	}
	auto physical = (isometry->value() * logical).eval();
	auto payload = loader_payload(physical);
	if (!payload) {
		return std::unexpected(payload.error());
	}
	auto leaves = std::vector<circuit::UnitaryCircuit>{};
	leaves.reserve(layout.ancillas().size() + 1U);
	for (auto const control : layout.ancillas().values()) {
		if (!control.on) {
			continue;
		}
		auto leaf = freeze_leaf(circuit::gate(gates::PauliX{control.qubit}), shape);
		if (!leaf) {
			return std::unexpected(leaf.error());
		}
		leaves.emplace_back(std::move(*leaf));
	}
	auto targets =
			std::vector<circuit::Qubit>{layout.query().begin(), layout.query().end()};
	auto dense = freeze_leaf(
			circuit::gate(gates::DenseUnitary{std::move(targets), *payload}), shape);
	if (!dense) {
		return std::unexpected(dense.error());
	}
	leaves.emplace_back(std::move(*dense));
	auto combined = circuit::freeze(circuit::sequence(std::move(leaves)), shape);
	if (!combined) {
		return std::unexpected(
				error(HadamardErrorCode::circuit_construction_failed,
		          "logical state-loader sequence freezing failed"));
	}
	return std::move(*combined);
}

[[nodiscard]] auto prepare_standard_prefix(
		backend::quest::QuESTExecutor const& executor,
		QSVTTransform const& transform,
		OverlapStates const& states,
		OverlapOptions const& options)
		-> std::expected<backend::quest::PreparedCircuit, HadamardError> {
	auto psi = validate_state(states.psi, "psi");
	auto phi = validate_state(states.phi, "phi");
	if (!psi || !phi) {
		return std::unexpected(psi ? phi.error() : psi.error());
	}
	if (auto valid = validate_options(options); !valid) {
		return std::unexpected(valid.error());
	}
	auto const source_shape = transform.circuit().shape();
	if (source_shape.qubits == std::numeric_limits<std::uint32_t>::max() ||
	    !transform.input_layout() || !transform.output_layout()) {
		return std::unexpected(error(HadamardErrorCode::invalid_layout,
		                             "standard transform layout is invalid"));
	}
	auto psi_loader =
			make_layout_loader(*transform.input_layout(), states.psi, source_shape);
	auto phi_loader =
			make_layout_loader(*transform.output_layout(), states.phi, source_shape);
	if (!psi_loader || !phi_loader) {
		return std::unexpected(psi_loader ? phi_loader.error()
		                                  : psi_loader.error());
	}
	auto active = outer_control(options.active_state);
	auto inactive = outer_control(!options.active_state);
	if (!active || !inactive) {
		return std::unexpected(active ? inactive.error() : active.error());
	}
	auto frozen = circuit::freeze(
			circuit::sequence(
					circuit::gate(gates::Hadamard{circuit::Qubit{0U}}),
					circuit::control(circuit::shift(*phi_loader, circuit::QubitOffset{1}),
	                         *inactive),
					circuit::control(circuit::shift(*psi_loader, circuit::QubitOffset{1}),
	                         *active),
					circuit::control(
							circuit::shift(transform.circuit(), circuit::QubitOffset{1}),
							std::move(*active))),
			circuit::RegisterShape{source_shape.qubits + 1U});
	if (!frozen) {
		return std::unexpected(error(HadamardErrorCode::circuit_construction_failed,
		                             "standard Hadamard prefix freezing failed"));
	}
	auto prepared = executor.prepare(*frozen);
	if (!prepared) {
		return std::unexpected(
				error(HadamardErrorCode::resource_preparation_failed,
		          "standard Hadamard prefix preparation failed: " +
		              prepared.error().detail,
		          prepared.error()));
	}
	return std::move(*prepared);
}

[[nodiscard]] auto prepare_gqsvt_prefix(
		backend::quest::QuESTExecutor const& executor,
		GQSVTTransform const& transform,
		OverlapStates const& states,
		OverlapOptions const& options)
		-> std::expected<backend::quest::PreparedCircuit, HadamardError> {
	auto psi = validate_state(states.psi, "psi");
	auto phi = validate_state(states.phi, "phi");
	if (!psi || !phi) {
		return std::unexpected(psi ? phi.error() : psi.error());
	}
	if (auto valid = validate_options(options); !valid) {
		return std::unexpected(valid.error());
	}
	auto const& layout = transform.layout();
	auto const shape = transform.circuit().shape();
	if (!layout || !layout->input() ||
	    shape.qubits == std::numeric_limits<std::uint32_t>::max()) {
		return std::unexpected(error(HadamardErrorCode::invalid_layout,
		                             "generalized transform layout is invalid"));
	}
	auto const& output = layout->output() ? **layout->output() : *layout->input();
	auto psi_loader = make_layout_loader(*layout->input(), states.psi, shape);
	auto phi_loader = make_layout_loader(output, states.phi, shape);
	if (!psi_loader || !phi_loader) {
		return std::unexpected(psi_loader ? phi_loader.error()
		                                  : psi_loader.error());
	}
	auto active = outer_control(options.active_state);
	auto inactive = outer_control(!options.active_state);
	if (!active || !inactive) {
		return std::unexpected(active ? inactive.error() : active.error());
	}
	auto frozen = circuit::freeze(
			circuit::sequence(
					circuit::gate(gates::Hadamard{circuit::Qubit{0U}}),
					circuit::control(circuit::shift(*phi_loader, circuit::QubitOffset{1}),
	                         std::move(*inactive)),
					circuit::control(circuit::shift(*psi_loader, circuit::QubitOffset{1}),
	                         std::move(*active))),
			circuit::RegisterShape{shape.qubits + 1U});
	if (!frozen) {
		return std::unexpected(
				error(HadamardErrorCode::circuit_construction_failed,
		          "generalized Hadamard prefix freezing failed"));
	}
	auto prepared = executor.prepare(*frozen);
	if (!prepared) {
		return std::unexpected(
				error(HadamardErrorCode::resource_preparation_failed,
		          "generalized Hadamard prefix preparation failed: " +
		              prepared.error().detail,
		          prepared.error()));
	}
	return std::move(*prepared);
}

[[nodiscard]] auto prepare_output_projector(
		backend::quest::detail::QuestNativeApi& native,
		LogicalSubspaceLayout const& layout,
		std::uint32_t total_qubits)
		-> std::expected<PreparedOutputProjector, HadamardError> {
	if (!layout.projector()) {
		return std::unexpected(error(HadamardErrorCode::invalid_layout,
		                             "output layout has no projector"));
	}
	auto projector = NativeProjector::prepare(native, layout.projector());
	if (!projector) {
		return std::unexpected(error(HadamardErrorCode::resource_preparation_failed,
		                             "output projector preparation failed"));
	}
	auto prepared = PreparedOutputProjector{};
	prepared.projector.emplace(std::move(*projector));
	prepared.query.reserve(layout.query().size());
	std::ranges::transform(
			layout.query(), std::back_inserter(prepared.query),
			[](circuit::Qubit qubit) { return static_cast<int>(qubit.value + 1U); });
	prepared.ancillas.reserve(layout.ancillas().size());
	prepared.states.reserve(layout.ancillas().size());
	std::ranges::transform(layout.ancillas().values(),
	                       std::back_inserter(prepared.ancillas),
	                       [](circuit::Control control) {
													 return static_cast<int>(control.qubit.value + 1U);
												 });
	std::ranges::transform(
			layout.ancillas().values(), std::back_inserter(prepared.states),
			[](circuit::Control control) { return control.on ? 1 : 0; });
	auto active_scratch = NativeStatevector::create(native, total_qubits);
	if (!active_scratch) {
		return std::unexpected(native_prepare_error(
				active_scratch.error(), "active projector scratch preparation failed"));
	}
	auto inactive_scratch = NativeStatevector::create(native, total_qubits);
	if (!inactive_scratch) {
		return std::unexpected(
				native_prepare_error(inactive_scratch.error(),
		                         "inactive projector scratch preparation failed"));
	}
	prepared.active_scratch.emplace(std::move(*active_scratch));
	prepared.inactive_scratch.emplace(std::move(*inactive_scratch));
	return prepared;
}

[[nodiscard]] auto apply_branch_projector(
		backend::quest::detail::QuestNativeApi& native,
		PreparedOutputProjector& prepared,
		Qureg& target,
		bool active_state) -> std::expected<void, HadamardError> {
	if (!prepared.projector || !prepared.active_scratch ||
	    !prepared.inactive_scratch) {
		return std::unexpected(error(HadamardErrorCode::resource_preparation_failed,
		                             "branch projector is incomplete"));
	}
	auto projected = backend::quest::detail::apply_branch_postselection_projector(
			native, *prepared.projector, target, prepared.active_scratch->get(),
			prepared.inactive_scratch->get(), 0, active_state, prepared.ancillas,
			prepared.states, prepared.query,
			TransformExecutionErrorCode::output_postselection_failed, "output");
	if (!projected) {
		return std::unexpected(error(HadamardErrorCode::execution_failed,
		                             "active logical projection failed",
		                             projected.error()));
	}
	return {};
}

}  // namespace

struct PreparedOverlap::Impl final {
	backend::quest::detail::QuestNativeApi native_api;
	std::optional<backend::quest::PreparedCircuit> coherent_program;
	std::optional<PreparedOutputProjector> output_projector;
	std::unique_ptr<backend::quest::detail::PreparedTransformStages>
			staged_transform;
	std::optional<PreparedObservationResources> observation;
	OverlapOptions options;
	std::uint32_t required_qubits{};
	std::size_t observation_count{};
	std::optional<backend::quest::ExecutionStats> last_coherent_execution;
	std::optional<backend::quest::ExecutionStats> last_real_readout_execution;
	std::optional<backend::quest::ExecutionStats>
			last_imaginary_readout_execution;
};

auto testing::PreparedOverlapTestAccess::inject_malformed_staged_target_slice(
		PreparedOverlap& prepared) noexcept -> bool {
	if (!prepared.impl_ || !prepared.impl_->staged_transform ||
	    !prepared.impl_->staged_transform->program) {
		return false;
	}
	return backend::quest::detail::testing::inject_preflight_fault(
			*prepared.impl_->staged_transform->program,
			backend::quest::detail::testing::PreparedPreflightFault::
					malformed_target_slice);
}

PreparedOverlap::~PreparedOverlap() = default;
PreparedOverlap::PreparedOverlap(std::unique_ptr<Impl> impl) noexcept
		: impl_{std::move(impl)} {}
PreparedOverlap::PreparedOverlap(PreparedOverlap&&) noexcept = default;
auto PreparedOverlap::operator=(PreparedOverlap&&) noexcept
		-> PreparedOverlap& = default;

auto PreparedOverlap::valid() const noexcept -> bool {
	return impl_ != nullptr && impl_->coherent_program.has_value() &&
	       impl_->observation.has_value() &&
	       impl_->observation->real_readout.valid() &&
	       impl_->observation->imaginary_readout.valid() &&
	       impl_->observation->state.valid() &&
	       impl_->observation->real_probe.valid() &&
	       impl_->observation->imaginary_probe.valid();
}

auto PreparedOverlap::stats() const noexcept -> PreparedOverlapStats {
	if (!valid()) {
		return {};
	}
	return {
			.prepared_programs = impl_->staged_transform ? 4U : 3U,
			.observation_count = impl_->observation_count,
			.required_qubits = impl_->required_qubits,
			.coherent_program = impl_->coherent_program->stats(),
			.real_readout_program = impl_->observation->real_readout.stats(),
			.imaginary_readout_program =
					impl_->observation->imaginary_readout.stats(),
			.staged_transform =
					impl_->staged_transform
							? std::optional{impl_->staged_transform->statistics}
							: std::nullopt,
			.last_coherent_execution = impl_->last_coherent_execution,
			.last_real_readout_execution = impl_->last_real_readout_execution,
			.last_imaginary_readout_execution =
					impl_->last_imaginary_readout_execution,
	};
}

auto PreparedOverlap::observe() -> std::expected<OverlapResult, HadamardError> {
	if (!valid()) {
		return std::unexpected(
				error(HadamardErrorCode::resource_preparation_failed,
		          "prepared overlap is moved from or incomplete"));
	}
	auto& observation = *impl_->observation;
	auto& state = observation.state.get();
	if (auto initialized = impl_->native_api.initialize_zero(state);
	    !initialized) {
		auto cause = native_execution_error(initialized.error(),
		                                    "Hadamard state initialization failed");
		return std::unexpected(error(HadamardErrorCode::execution_failed,
		                             cause.detail, std::move(cause)));
	}
	auto executed = impl_->coherent_program->execute(state);
	if (!executed) {
		return std::unexpected(error(
				HadamardErrorCode::execution_failed,
				"coherent Hadamard prefix execution failed: " + executed.error().detail,
				executed.error()));
	}
	impl_->last_coherent_execution = *executed;
	if (impl_->staged_transform) {
		auto staged = backend::quest::detail::execute_transform_stages(
				*impl_->staged_transform, state);
		if (!staged) {
			return std::unexpected(error(
					HadamardErrorCode::execution_failed,
					"generalized staged transform execution failed", staged.error()));
		}
	}
	if (impl_->output_projector) {
		if (auto projected =
		        apply_branch_projector(impl_->native_api, *impl_->output_projector,
		                               state, impl_->options.active_state);
		    !projected) {
			return std::unexpected(projected.error());
		}
	}
	auto total_success = impl_->native_api.total_probability(state);
	if (!total_success) {
		auto cause = native_execution_error(
				total_success.error(), "Hadamard total probability read failed");
		return std::unexpected(error(HadamardErrorCode::probability_read_failed,
		                             cause.detail, std::move(cause)));
	}
	auto active_probability = impl_->native_api.qubit_outcome_probability(
			state, 0, impl_->options.active_state ? 1 : 0);
	if (!active_probability) {
		auto cause = native_execution_error(
				active_probability.error(), "Hadamard active probability read failed");
		return std::unexpected(error(HadamardErrorCode::probability_read_failed,
		                             cause.detail, std::move(cause)));
	}
	if (auto cloned = impl_->native_api.clone_statevector(
					observation.real_probe.get(), state);
	    !cloned) {
		auto cause = native_execution_error(cloned.error(),
		                                    "real Hadamard readout clone failed");
		return std::unexpected(error(HadamardErrorCode::execution_failed,
		                             cause.detail, std::move(cause)));
	}
	if (auto cloned = impl_->native_api.clone_statevector(
					observation.imaginary_probe.get(), state);
	    !cloned) {
		auto cause = native_execution_error(
				cloned.error(), "imaginary Hadamard readout clone failed");
		return std::unexpected(error(HadamardErrorCode::execution_failed,
		                             cause.detail, std::move(cause)));
	}
	auto real_executed =
			observation.real_readout.execute(observation.real_probe.get());
	if (!real_executed) {
		return std::unexpected(error(HadamardErrorCode::execution_failed,
		                             "real Hadamard readout execution failed: " +
		                                 real_executed.error().detail,
		                             real_executed.error()));
	}
	impl_->last_real_readout_execution = *real_executed;
	auto imaginary_executed =
			observation.imaginary_readout.execute(observation.imaginary_probe.get());
	if (!imaginary_executed) {
		return std::unexpected(
				error(HadamardErrorCode::execution_failed,
		          "imaginary Hadamard readout execution failed: " +
		              imaginary_executed.error().detail,
		          imaginary_executed.error()));
	}
	impl_->last_imaginary_readout_execution = *imaginary_executed;
	auto real_zero = impl_->native_api.qubit_outcome_probability(
			observation.real_probe.get(), 0, 0);
	if (!real_zero) {
		auto cause = native_execution_error(
				real_zero.error(), "real Hadamard probability read failed");
		return std::unexpected(error(HadamardErrorCode::probability_read_failed,
		                             cause.detail, std::move(cause)));
	}
	auto imaginary_zero = impl_->native_api.qubit_outcome_probability(
			observation.imaginary_probe.get(), 0, 0);
	if (!imaginary_zero) {
		auto cause = native_execution_error(
				imaginary_zero.error(), "imaginary Hadamard probability read failed");
		return std::unexpected(error(HadamardErrorCode::probability_read_failed,
		                             cause.detail, std::move(cause)));
	}
	if (!std::isfinite(*total_success) || !std::isfinite(*active_probability) ||
	    !std::isfinite(*real_zero) || !std::isfinite(*imaginary_zero) ||
	    *total_success <= 0.0 || *active_probability < 0.0) {
		return std::unexpected(error(HadamardErrorCode::probability_read_failed,
		                             "Hadamard probability is invalid"));
	}
	auto const scale = impl_->options.scale;
	auto const overlap = scale * std::complex<double>{
																	 2.0 * *real_zero - *total_success,
																	 2.0 * *imaginary_zero - *total_success,
															 };
	auto const transformed_norm =
			std::abs(scale) * std::sqrt(2.0 * *active_probability);
	impl_->observation_count += 1U;
	return OverlapResult{
			.overlap = overlap,
			.overlap_modulus = std::abs(overlap),
			.transformed_state_norm = transformed_norm,
			.total_success_probability = *total_success,
			.active_probability_absolute = *active_probability,
			.real = {.zero_probability_absolute = *real_zero,
	             .zero_probability_conditional = *real_zero / *total_success},
			.imaginary =
					{
							.zero_probability_absolute = *imaginary_zero,
							.zero_probability_conditional = *imaginary_zero / *total_success,
					},
			.normalized_overlap = impl_->options.solution_norm.transform(
					[&](double norm) { return overlap / norm; }),
	};
}

auto prepare_overlap(backend::quest::QuESTExecutor const& executor,
                     circuit::UnitaryCircuit const& unitary,
                     OverlapStates const& states,
                     OverlapOptions const& options)
		-> std::expected<PreparedOverlap, HadamardError> {
	auto prepared = prepare_unitary_prefix(executor, unitary, states, options);
	if (!prepared) {
		return std::unexpected(prepared.error());
	}
	auto impl = std::make_unique<PreparedOverlap::Impl>();
	impl->required_qubits = circuit::required_qubits(unitary) + 1U;
	impl->options = options;
	impl->coherent_program.emplace(std::move(*prepared));
	auto observation = prepare_observation_resources(
			executor, impl->native_api, impl->required_qubits, options.active_state);
	if (!observation) {
		return std::unexpected(observation.error());
	}
	impl->observation.emplace(std::move(*observation));
	return PreparedOverlap{std::move(impl)};
}

auto run_overlap(backend::quest::QuESTExecutor const& executor,
                 circuit::UnitaryCircuit const& unitary,
                 OverlapStates const& states,
                 OverlapOptions const& options)
		-> std::expected<OverlapResult, HadamardError> {
	auto prepared = prepare_overlap(executor, unitary, states, options);
	if (!prepared) {
		return std::unexpected(prepared.error());
	}
	return prepared->observe();
}

auto prepare_overlap(backend::quest::QuESTExecutor const& executor,
                     QSVTTransform const& transform,
                     OverlapStates const& states,
                     OverlapOptions const& options)
		-> std::expected<PreparedOverlap, HadamardError> {
	auto prepared = prepare_standard_prefix(executor, transform, states, options);
	if (!prepared) {
		return std::unexpected(prepared.error());
	}
	auto impl = std::make_unique<PreparedOverlap::Impl>();
	impl->required_qubits = transform.circuit().shape().qubits + 1U;
	impl->options = options;
	impl->coherent_program.emplace(std::move(*prepared));
	auto projector = prepare_output_projector(
			impl->native_api, *transform.output_layout(), impl->required_qubits);
	if (!projector) {
		return std::unexpected(projector.error());
	}
	impl->output_projector.emplace(std::move(*projector));
	auto observation = prepare_observation_resources(
			executor, impl->native_api, impl->required_qubits, options.active_state);
	if (!observation) {
		return std::unexpected(observation.error());
	}
	impl->observation.emplace(std::move(*observation));
	return PreparedOverlap{std::move(impl)};
}

auto run_overlap(backend::quest::QuESTExecutor const& executor,
                 QSVTTransform const& transform,
                 OverlapStates const& states,
                 OverlapOptions const& options)
		-> std::expected<OverlapResult, HadamardError> {
	auto prepared = prepare_overlap(executor, transform, states, options);
	if (!prepared) {
		return std::unexpected(prepared.error());
	}
	return prepared->observe();
}

auto prepare_overlap(backend::quest::QuESTExecutor const& executor,
                     GQSVTTransform const& transform,
                     OverlapStates const& states,
                     OverlapOptions const& options)
		-> std::expected<PreparedOverlap, HadamardError> {
	auto coherent = prepare_gqsvt_prefix(executor, transform, states, options);
	if (!coherent) {
		return std::unexpected(coherent.error());
	}
	auto staged = backend::quest::detail::prepare_transform_stages(
			executor, transform,
			backend::quest::detail::TransformBranch{
					.outer = circuit::Qubit{0U},
					.on = options.active_state,
					.offset = circuit::QubitOffset{1},
			});
	if (!staged) {
		return std::unexpected(error(
				HadamardErrorCode::resource_preparation_failed,
				"generalized staged transform preparation failed", staged.error()));
	}
	auto impl = std::make_unique<PreparedOverlap::Impl>();
	impl->required_qubits = transform.circuit().shape().qubits + 1U;
	impl->options = options;
	impl->coherent_program.emplace(std::move(*coherent));
	impl->staged_transform = std::move(*staged);
	if (!transform.postselection().output()) {
		auto projector = prepare_output_projector(
				impl->native_api, *transform.layout()->input(), impl->required_qubits);
		if (!projector) {
			return std::unexpected(projector.error());
		}
		impl->output_projector.emplace(std::move(*projector));
	}
	auto observation = prepare_observation_resources(
			executor, impl->native_api, impl->required_qubits, options.active_state);
	if (!observation) {
		return std::unexpected(observation.error());
	}
	impl->observation.emplace(std::move(*observation));
	return PreparedOverlap{std::move(impl)};
}

auto run_overlap(backend::quest::QuESTExecutor const& executor,
                 GQSVTTransform const& transform,
                 OverlapStates const& states,
                 OverlapOptions const& options)
		-> std::expected<OverlapResult, HadamardError> {
	auto prepared = prepare_overlap(executor, transform, states, options);
	if (!prepared) {
		return std::unexpected(prepared.error());
	}
	return prepared->observe();
}

auto to_string(HadamardErrorCode code) noexcept -> std::string_view {
	switch (code) {
		case HadamardErrorCode::invalid_state_dimension:
			return "invalid state dimension";
		case HadamardErrorCode::state_not_normalized:
			return "state not normalized";
		case HadamardErrorCode::invalid_scale:
			return "invalid scale";
		case HadamardErrorCode::invalid_layout:
			return "invalid layout";
		case HadamardErrorCode::circuit_construction_failed:
			return "circuit construction failed";
		case HadamardErrorCode::resource_preparation_failed:
			return "resource preparation failed";
		case HadamardErrorCode::execution_failed:
			return "execution failed";
		case HadamardErrorCode::probability_read_failed:
			return "probability read failed";
	}
	return "unknown Hadamard error";
}

}  // namespace qsvt_tools::hadamard
