#include <hadamard.hpp>

#include <circuit.hpp>
#include <gates.hpp>

#include "backend/quest/detail/logical_projector.hpp"
#include "backend/quest/detail/native_api.hpp"
#include "backend/quest/detail/prepared_transform_stages.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <numbers>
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

class QuregOwner final {
 public:
	explicit QuregOwner(std::uint32_t qubits)
			: value_{createQureg(static_cast<int>(qubits))} {}
	explicit QuregOwner(Qureg const& source)
			: QuregOwner{static_cast<std::uint32_t>(source.numQubits)} {
		setQuregToClone(value_, source);
	}
	~QuregOwner() { destroyQureg(value_); }

	QuregOwner(QuregOwner const&) = delete;
	auto operator=(QuregOwner const&) -> QuregOwner& = delete;
	QuregOwner(QuregOwner&&) = delete;
	auto operator=(QuregOwner&&) -> QuregOwner& = delete;

	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }
	[[nodiscard]] auto get() const noexcept -> Qureg const& { return value_; }

 private:
	Qureg value_;
};

using NativeProjector = backend::quest::detail::PreparedLogicalProjector<
		backend::quest::detail::QuestNativeApi>;

struct PreparedOutputProjector final {
	std::optional<NativeProjector> projector;
	std::vector<int> query;
	std::vector<int> ancillas;
	std::vector<int> states;
	std::unique_ptr<QuregOwner> active_scratch;
	std::unique_ptr<QuregOwner> inactive_scratch;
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
	prepared.active_scratch = std::make_unique<QuregOwner>(total_qubits);
	prepared.inactive_scratch = std::make_unique<QuregOwner>(total_qubits);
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
	auto projected =
			backend::quest::detail::apply_branch_preserving_logical_projector(
					native, *prepared.projector, target, prepared.active_scratch->get(),
					prepared.inactive_scratch->get(), 0, active_state, prepared.ancillas,
					prepared.states, prepared.query);
	if (!projected) {
		return std::unexpected(error(HadamardErrorCode::execution_failed,
		                             "active logical projection failed"));
	}
	return {};
}

[[nodiscard]] auto read_zero_probability(Qureg const& source,
                                         bool imaginary,
                                         bool active_state) -> double {
	auto probe = QuregOwner{source};
	if (imaginary) {
		applyPhaseShift(
				probe.get(), 0,
				active_state ? -std::numbers::pi / 2.0 : std::numbers::pi / 2.0);
	}
	applyHadamard(probe.get(), 0);
	return calcProbOfQubitOutcome(probe.get(), 0, 0);
}

}  // namespace

struct PreparedOverlap::Impl final {
	backend::quest::detail::QuestNativeApi native_api;
	std::optional<backend::quest::PreparedCircuit> coherent_program;
	std::optional<PreparedOutputProjector> output_projector;
	std::unique_ptr<backend::quest::detail::PreparedTransformStages>
			staged_transform;
	OverlapOptions options;
	std::uint32_t required_qubits{};
	std::size_t observation_count{};
	std::optional<backend::quest::ExecutionStats> last_coherent_execution;
};

PreparedOverlap::~PreparedOverlap() = default;
PreparedOverlap::PreparedOverlap(std::unique_ptr<Impl> impl) noexcept
		: impl_{std::move(impl)} {}
PreparedOverlap::PreparedOverlap(PreparedOverlap&&) noexcept = default;
auto PreparedOverlap::operator=(PreparedOverlap&&) noexcept
		-> PreparedOverlap& = default;

auto PreparedOverlap::valid() const noexcept -> bool {
	return impl_ != nullptr && impl_->coherent_program.has_value();
}

auto PreparedOverlap::stats() const noexcept -> PreparedOverlapStats {
	if (!valid()) {
		return {};
	}
	return {
			.prepared_programs = impl_->staged_transform ? 2U : 1U,
			.observation_count = impl_->observation_count,
			.required_qubits = impl_->required_qubits,
			.coherent_program = impl_->coherent_program->stats(),
			.staged_transform =
					impl_->staged_transform
							? std::optional{impl_->staged_transform->statistics}
							: std::nullopt,
			.last_coherent_execution = impl_->last_coherent_execution,
	};
}

auto PreparedOverlap::observe() -> std::expected<OverlapResult, HadamardError> {
	if (!valid()) {
		return std::unexpected(
				error(HadamardErrorCode::resource_preparation_failed,
		          "prepared overlap is moved from or incomplete"));
	}
	auto state = QuregOwner{impl_->required_qubits};
	initZeroState(state.get());
	auto executed = impl_->coherent_program->execute(state.get());
	if (!executed) {
		return std::unexpected(error(
				HadamardErrorCode::execution_failed,
				"coherent Hadamard prefix execution failed: " + executed.error().detail,
				executed.error()));
	}
	impl_->last_coherent_execution = *executed;
	if (impl_->staged_transform) {
		auto staged = backend::quest::detail::execute_transform_stages(
				*impl_->staged_transform, state.get());
		if (!staged) {
			return std::unexpected(
					error(HadamardErrorCode::execution_failed,
			          "generalized staged transform execution failed: " +
			              staged.error().detail,
			          staged.error()));
		}
	}
	if (impl_->output_projector) {
		if (auto projected =
		        apply_branch_projector(impl_->native_api, *impl_->output_projector,
		                               state.get(), impl_->options.active_state);
		    !projected) {
			return std::unexpected(projected.error());
		}
	}
	auto const total_success = calcTotalProb(state.get());
	auto const active_probability = calcProbOfQubitOutcome(
			state.get(), 0, impl_->options.active_state ? 1 : 0);
	auto const real_zero =
			read_zero_probability(state.get(), false, impl_->options.active_state);
	auto const imaginary_zero =
			read_zero_probability(state.get(), true, impl_->options.active_state);
	if (!std::isfinite(total_success) || !std::isfinite(active_probability) ||
	    !std::isfinite(real_zero) || !std::isfinite(imaginary_zero) ||
	    total_success <= 0.0 || active_probability < 0.0) {
		return std::unexpected(error(HadamardErrorCode::probability_read_failed,
		                             "Hadamard probability is invalid"));
	}
	auto const scale = impl_->options.scale;
	auto const overlap = scale * std::complex<double>{
																	 2.0 * real_zero - total_success,
																	 2.0 * imaginary_zero - total_success,
															 };
	auto const transformed_norm =
			std::abs(scale) * std::sqrt(2.0 * active_probability);
	impl_->observation_count += 1U;
	return OverlapResult{
			.overlap = overlap,
			.overlap_modulus = std::abs(overlap),
			.transformed_state_norm = transformed_norm,
			.total_success_probability = total_success,
			.active_probability_absolute = active_probability,
			.real = {.zero_probability_absolute = real_zero,
	             .zero_probability_conditional = real_zero / total_success},
			.imaginary =
					{
							.zero_probability_absolute = imaginary_zero,
							.zero_probability_conditional = imaginary_zero / total_success,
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
		return std::unexpected(
				error(HadamardErrorCode::resource_preparation_failed,
		          "generalized staged transform preparation failed: " +
		              staged.error().detail,
		          staged.error()));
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
