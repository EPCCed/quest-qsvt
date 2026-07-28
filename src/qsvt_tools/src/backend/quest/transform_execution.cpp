#include <backend/quest_transforms.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/stats.hpp>

#include "detail/logical_projector.hpp"
#include "detail/native_api.hpp"
#include "detail/preparation_transaction.hpp"
#include "detail/transform_native.hpp"
#include "detail/transform_preparation.hpp"
#include "detail/transform_transaction.hpp"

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
#include <type_traits>
#include <utility>
#include <vector>

namespace qsvt_tools::backend::quest {
namespace {

using NativeProjector =
		detail::PreparedLogicalProjector<detail::QuestNativeApi>;

auto execution_error(TransformExecutionErrorCode code, std::string detail)
		-> TransformExecutionError {
	return {.code = code, .detail = std::move(detail)};
}

auto checked_power_of_two(std::size_t exponent) -> std::optional<std::size_t> {
	if (exponent >= std::numeric_limits<std::size_t>::digits) {
		return std::nullopt;
	}
	return std::size_t{1} << exponent;
}

auto projector_dimension(circuit::Projector const& projector)
		-> std::optional<std::size_t> {
	return std::visit(
			[](auto const& value) -> std::optional<std::size_t> {
				using Projector = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Projector, circuit::CoordinateProjector>) {
					return value.dimension;
				} else if constexpr (std::same_as<Projector,
		                                      circuit::IsometryProjector>) {
					return value.isometry ? std::optional{static_cast<std::size_t>(
																			value.isometry->value().rows())}
			                          : std::nullopt;
				} else {
					return value.projector ? std::optional{static_cast<std::size_t>(
																			 value.projector->value().rows())}
			                           : std::nullopt;
				}
			},
			projector);
}

auto add_saturating(std::size_t left, std::size_t right) noexcept
		-> std::size_t {
	return right > std::numeric_limits<std::size_t>::max() - left
	           ? std::numeric_limits<std::size_t>::max()
	           : left + right;
}

auto validate_layout(LogicalSubspaceLayout const& layout,
                     std::uint32_t required_qubits)
		-> std::expected<void, TransformExecutionError> {
	auto const query = layout.query();
	auto const& handle = layout.isometry();
	auto const& projector = layout.projector();
	if (!handle || !projector || query.empty() ||
	    query.size() > std::numeric_limits<int>::max()) {
		return std::unexpected(execution_error(
				TransformExecutionErrorCode::invalid_layout,
				"logical layout has an empty isometry/query or excessive query arity"));
	}
	auto const dimension = checked_power_of_two(query.size());
	if (!dimension) {
		return std::unexpected(
				execution_error(TransformExecutionErrorCode::invalid_layout,
		                    "logical layout query dimension is not representable"));
	}
	auto const& isometry = handle->value();
	auto const projector_size = projector_dimension(*projector);
	if (isometry.rows() != static_cast<Eigen::Index>(*dimension) ||
	    isometry.cols() <= 0 || isometry.cols() > isometry.rows() ||
	    !isometry.allFinite() || !projector_size ||
	    *projector_size != *dimension) {
		return std::unexpected(
				execution_error(TransformExecutionErrorCode::invalid_layout,
		                    "logical layout isometry is not finite or is "
		                    "dimensionally inconsistent"));
	}
	auto const gram = (isometry.adjoint() * isometry).eval();
	if (!gram.isApprox(Eigen::MatrixXcd::Identity(gram.rows(), gram.cols()),
	                   1e-10)) {
		return std::unexpected(
				execution_error(TransformExecutionErrorCode::invalid_layout,
		                    "logical layout isometry is not normalized"));
	}
	auto occupied = std::vector<std::uint32_t>{};
	occupied.reserve(query.size() + layout.ancillas().size());
	for (auto const qubit : query) {
		if (qubit.value >= required_qubits ||
		    std::ranges::find(occupied, qubit.value) != occupied.end()) {
			return std::unexpected(execution_error(
					TransformExecutionErrorCode::invalid_layout,
					"logical layout query qubits are duplicated or out of range"));
		}
		occupied.push_back(qubit.value);
	}
	for (auto const control : layout.ancillas().values()) {
		if (control.qubit.value >= required_qubits ||
		    std::ranges::find(occupied, control.qubit.value) != occupied.end()) {
			return std::unexpected(execution_error(
					TransformExecutionErrorCode::invalid_layout,
					"logical layout ancillas overlap or lie outside the register"));
		}
		occupied.push_back(control.qubit.value);
	}
	return {};
}

auto validate_transform_contract(GQSVTTransform const& transform)
		-> std::expected<std::uint32_t, TransformExecutionError> {
	auto const required = transform.circuit().shape().qubits;
	auto const& layout = transform.layout();
	auto const& contract = transform.postselection();
	if (!layout || !contract.input() || required == 0U ||
	    layout->input() != contract.input() ||
	    layout->output() != contract.output()) {
		return std::unexpected(execution_error(
				TransformExecutionErrorCode::invalid_layout,
				"transform and postselection layouts do not share one contract"));
	}
	if (auto valid = validate_layout(*contract.input(), required); !valid) {
		return std::unexpected(valid.error());
	}
	if (contract.output()) {
		if (!*contract.output()) {
			return std::unexpected(execution_error(
					TransformExecutionErrorCode::invalid_layout,
					"postselection output contains an empty layout handle"));
		}
		if (auto valid = validate_layout(**contract.output(), required); !valid) {
			return std::unexpected(valid.error());
		}
	}
	if (contract.continuation()) {
		auto const& continuation = *contract.continuation();
		if (!continuation.layout() ||
		    continuation.circuit().shape().qubits != required) {
			return std::unexpected(execution_error(
					TransformExecutionErrorCode::invalid_layout,
					"postselection continuation has incompatible immutable metadata"));
		}
		if (auto valid = validate_layout(*continuation.layout(), required);
		    !valid) {
			return std::unexpected(valid.error());
		}
	}
	if (transform.route() == GQSVTStrategy::Multiplication) {
		auto const even = transform.parity() == GQSVTParity::Even;
		auto const odd = transform.parity() == GQSVTParity::Odd;
		if ((!even && !odd) || !contract.output() ||
		    (even &&
		     (contract.requested() != GQSVTPostselection::Even ||
		      *contract.output() != contract.input() || contract.continuation())) ||
		    (odd && (contract.requested() != GQSVTPostselection::Odd ||
		             !contract.continuation() ||
		             contract.continuation()->layout() != contract.input()))) {
			return std::unexpected(
					execution_error(TransformExecutionErrorCode::invalid_layout,
			                    "multiplication parity does not match its staged "
			                    "postselection contract"));
		}
	}
	return required;
}

auto validate_qureg(detail::QuestNativeApi const& native,
                    Qureg const& qureg,
                    std::optional<std::uint32_t> exact_qubits = std::nullopt)
		-> std::expected<void, TransformExecutionError> {
	if (!native.environment_active()) {
		return std::unexpected(
				execution_error(TransformExecutionErrorCode::invalid_register,
		                    "QuEST environment is inactive"));
	}
	auto const valid_flag = [](int value) noexcept {
		return value == 0 || value == 1;
	};
	if (!valid_flag(qureg.isDensityMatrix) || !valid_flag(qureg.isDistributed) ||
	    !valid_flag(qureg.isMultithreaded) ||
	    !valid_flag(qureg.isGpuAccelerated) || qureg.numQubits <= 0 ||
	    qureg.isDensityMatrix != 0 || qureg.cpuAmps == nullptr ||
	    (qureg.gpuAmps != nullptr) != (qureg.isGpuAccelerated == 1) ||
	    (qureg.cpuCommBuffer != nullptr) != (qureg.isDistributed == 1) ||
	    (qureg.gpuCommBuffer != nullptr) !=
	        (qureg.isGpuAccelerated == 1 && qureg.isDistributed == 1)) {
		return std::unexpected(execution_error(
				TransformExecutionErrorCode::invalid_register,
				qureg.isDensityMatrix == 1
						? "transform postselection supports statevectors only"
						: "Qureg scalar metadata is invalid"));
	}
	auto const qubits = static_cast<std::size_t>(qureg.numQubits);
	if (qubits >= static_cast<std::size_t>(std::numeric_limits<qindex>::digits) ||
	    qubits > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
		return std::unexpected(
				execution_error(TransformExecutionErrorCode::invalid_register,
		                    "Qureg amplitude exponent is not representable"));
	}
	auto const expected_amplitudes = qindex{1} << qubits;
	auto const node_exponent = qureg.logNumNodes;
	if (qureg.numAmps != expected_amplitudes ||
	    qureg.logNumAmps != static_cast<qindex>(qubits) ||
	    qureg.numAmpsPerNode <= 0 || qureg.numAmpsPerNode > qureg.numAmps ||
	    qureg.numNodes <= 0 || qureg.rank < 0 || qureg.rank >= qureg.numNodes ||
	    node_exponent < 0 || static_cast<std::size_t>(node_exponent) > qubits ||
	    static_cast<std::size_t>(node_exponent) >=
	        static_cast<std::size_t>(std::numeric_limits<int>::digits - 1) ||
	    qureg.numNodes != (int{1} << node_exponent) ||
	    qureg.numAmpsPerNode !=
	        (expected_amplitudes >> static_cast<std::size_t>(node_exponent)) ||
	    qureg.logNumAmpsPerNode !=
	        static_cast<qindex>(qubits -
	                            static_cast<std::size_t>(node_exponent)) ||
	    qureg.logNumColsPerNode != 0 ||
	    (qureg.isDistributed == 0 &&
	     (qureg.rank != 0 || qureg.numNodes != 1 || node_exponent != 0)) ||
	    (qureg.isDistributed == 1 && qureg.numNodes <= 1) ||
	    (exact_qubits && qubits != *exact_qubits)) {
		return std::unexpected(execution_error(
				TransformExecutionErrorCode::invalid_register,
				"Qureg dimensions do not match the exact statevector contract"));
	}
	return {};
}

auto map_prepare_error(PrepareError const& cause, std::string stage)
		-> TransformExecutionError {
	return execution_error(
			TransformExecutionErrorCode::resource_preparation_failed,
			std::move(stage) + " preparation failed: " + cause.detail);
}

auto map_circuit_error(ExecutionError const& cause,
                       TransformExecutionErrorCode code,
                       std::string stage) -> TransformExecutionError {
	return execution_error(
			code, std::move(stage) + " execution failed: " + cause.detail);
}

auto checked_logical_gate_count(circuit::UnitaryCircuit const& circuit)
		-> std::expected<std::size_t, TransformExecutionError> {
	auto const stats = circuit::storage_stats(circuit);
	if (!stats.complete || stats.overflow) {
		return std::unexpected(execution_error(
				TransformExecutionErrorCode::resource_preparation_failed,
				"staged circuit logical instruction count is incomplete or "
				"overflowed"));
	}
	return stats.logical_gate_count;
}

}  // namespace

struct PreparedTransform::Impl final {
	detail::QuestNativeApi native_api;
	std::vector<NativeProjector> projectors;
	std::vector<detail::PreparedTransformLayout> layouts;
	std::optional<PreparedCircuit> program;
	detail::PreparedInstructionRange main_stage{};
	detail::PreparedInstructionRange continuation_stage{};
	std::optional<std::size_t> input_layout;
	std::optional<std::size_t> bridge_layout;
	std::optional<std::size_t> output_layout;
	std::uint32_t required_qubits{};
	PreparedTransformStats statistics{};
};

namespace {

template <class Implementation>
auto finalize_stats(Implementation& impl) noexcept -> void {
	impl.statistics.prepared_programs = impl.program ? 1U : 0U;
	impl.statistics.logical_unitary_stages =
			impl.continuation_stage.count == 0U ? 1U : 2U;
	impl.statistics.main_instruction_count = impl.main_stage.count;
	impl.statistics.continuation_instruction_count =
			impl.continuation_stage.count;
	impl.statistics.unique_projectors = impl.projectors.size();
	impl.statistics.native_projector_compilations = impl.projectors.size();
	auto projector_bytes = std::size_t{};
	for (auto const& projector : impl.projectors) {
		projector_bytes =
				add_saturating(projector_bytes, projector.host_element_bytes());
	}
	impl.statistics.native_projector_host_element_bytes = projector_bytes;
	if (impl.program) {
		impl.statistics.shared_program = impl.program->stats();
		impl.statistics.structured_scratch_matrices =
				impl.statistics.shared_program.structured_scratch_matrices;
		impl.statistics.resident_scratch_element_bytes =
				impl.statistics.shared_program.resident_scratch_element_bytes;
	}
}

template <class Implementation>
auto preflight_layout_application(Implementation const& impl,
                                  detail::PreparedTransformLayout const& layout,
                                  Qureg const& qureg)
		-> std::expected<void, TransformExecutionError> {
	if (qureg.isDistributed != 0) {
		auto const dimension = checked_power_of_two(layout.query.size());
		if (!dimension ||
		    *dimension > static_cast<std::size_t>(qureg.numAmpsPerNode)) {
			return std::unexpected(execution_error(
					TransformExecutionErrorCode::invalid_register,
					"logical projector exceeds node-local distributed amplitudes"));
		}
	}
	if (layout.native_projector >= impl.projectors.size()) {
		return std::unexpected(
				execution_error(TransformExecutionErrorCode::invalid_layout,
		                    "prepared logical projector index is invalid"));
	}
	return {};
}

template <class Implementation>
auto apply_layout(Implementation& impl,
                  std::size_t index,
                  Qureg& qureg,
                  TransformExecutionErrorCode error_code,
                  std::string stage)
		-> std::expected<void, TransformExecutionError> {
	auto& layout = impl.layouts[index];
	return detail::apply_postselection_projector(
			impl.native_api, impl.projectors[layout.native_projector], qureg,
			layout.ancillas, layout.states, layout.query, error_code,
			std::move(stage));
}

}  // namespace

PreparedTransform::~PreparedTransform() = default;
PreparedTransform::PreparedTransform(
		std::unique_ptr<Impl> implementation) noexcept
		: impl_{std::move(implementation)} {}
PreparedTransform::PreparedTransform(PreparedTransform&&) noexcept = default;
auto PreparedTransform::operator=(PreparedTransform&&) noexcept
		-> PreparedTransform& = default;

auto PreparedTransform::valid() const noexcept -> bool {
	return impl_ != nullptr;
}

auto PreparedTransform::stats() const noexcept -> PreparedTransformStats {
	return impl_ ? impl_->statistics : PreparedTransformStats{};
}

auto PreparedTransform::required_qubits() const noexcept
		-> std::optional<std::uint32_t> {
	return impl_ ? std::optional{impl_->required_qubits} : std::nullopt;
}

auto prepare(QuESTExecutor const& executor, GQSVTTransform const& transform)
		-> std::expected<PreparedTransform, TransformExecutionError> {
	auto contract = validate_transform_contract(transform);
	if (!contract) {
		return std::unexpected(contract.error());
	}
	auto impl = std::make_unique<PreparedTransform::Impl>();
	impl->required_qubits = *contract;
	impl->projectors.reserve(3U);
	impl->layouts.reserve(3U);
	auto main_count = checked_logical_gate_count(transform.circuit());
	if (!main_count) {
		return std::unexpected(main_count.error());
	}
	auto staged = transform.circuit();
	auto continuation_count = std::size_t{};
	if (transform.postselection().continuation()) {
		auto const& continuation =
				transform.postselection().continuation()->circuit();
		auto counted = checked_logical_gate_count(continuation);
		if (!counted) {
			return std::unexpected(counted.error());
		}
		continuation_count = *counted;
		if (continuation_count >
		    std::numeric_limits<std::size_t>::max() - *main_count) {
			return std::unexpected(execution_error(
					TransformExecutionErrorCode::resource_preparation_failed,
					"staged circuit instruction boundary overflows size_t"));
		}
		auto combined =
				circuit::freeze(circuit::sequence(transform.circuit(), continuation),
		                    transform.circuit().shape());
		if (!combined) {
			return std::unexpected(execution_error(
					TransformExecutionErrorCode::resource_preparation_failed,
					"shared staged program freezing failed"));
		}
		staged = std::move(*combined);
	}
	auto prepared = executor.prepare(staged);
	if (!prepared) {
		return std::unexpected(
				map_prepare_error(prepared.error(), "shared staged program"));
	}
	auto const total_count = *main_count + continuation_count;
	if (prepared->stats().instruction_count != total_count) {
		return std::unexpected(execution_error(
				TransformExecutionErrorCode::resource_preparation_failed,
				"shared staged program instruction boundaries are inconsistent"));
	}
	impl->program.emplace(std::move(*prepared));
	impl->main_stage = {.offset = 0U, .count = *main_count};
	impl->continuation_stage = {
			.offset = *main_count,
			.count = continuation_count,
	};
	auto layouts = detail::prepare_transform_layouts(impl->native_api,
	                                                 transform.postselection());
	if (!layouts) {
		return std::unexpected(layouts.error());
	}
	impl->projectors = std::move(layouts->projectors);
	impl->layouts = std::move(layouts->layouts);
	impl->input_layout = layouts->input_layout;
	impl->bridge_layout = layouts->bridge_layout;
	impl->output_layout = layouts->output_layout;
	impl->statistics.projector_cache_hits = layouts->projector_cache_hits;
	finalize_stats(*impl);
	return PreparedTransform{std::move(impl)};
}

auto PreparedTransform::execute(Qureg& qureg)
		-> std::expected<PostselectionResult, TransformExecutionError> {
	if (!impl_ || !impl_->program) {
		return std::unexpected(execution_error(
				TransformExecutionErrorCode::resource_preparation_failed,
				"prepared transform is moved from or incomplete"));
	}
	if (auto valid =
	        validate_qureg(impl_->native_api, qureg, impl_->required_qubits);
	    !valid) {
		return std::unexpected(valid.error());
	}
	if (auto valid = detail::PreparationTransactionAccess::preflight_prepared(
					*impl_->program, qureg);
	    !valid) {
		return std::unexpected(map_circuit_error(
				valid.error(), TransformExecutionErrorCode::circuit_execution_failed,
				"shared staged program preflight"));
	}
	for (auto const& layout : impl_->layouts) {
		if (auto valid = preflight_layout_application(*impl_, layout, qureg);
		    !valid) {
			return std::unexpected(valid.error());
		}
	}
	auto input_probability = std::expected<double, TransformExecutionError>{};
	if (impl_->input_layout) {
		if (auto projected = apply_layout(
						*impl_, *impl_->input_layout, qureg,
						TransformExecutionErrorCode::input_postselection_failed, "input");
		    !projected) {
			return std::unexpected(projected.error());
		}
		input_probability = detail::read_postselection_probability(
				impl_->native_api, qureg, "input postselection");
	} else {
		input_probability = detail::read_postselection_probability(
				impl_->native_api, qureg, "initial");
	}
	if (!input_probability) {
		return std::unexpected(input_probability.error());
	}
	if (auto executed =
	        detail::PreparationTransactionAccess::execute_preflighted_range(
							*impl_->program, qureg, impl_->main_stage);
	    !executed) {
		return std::unexpected(map_circuit_error(
				executed.error(), TransformExecutionErrorCode::circuit_execution_failed,
				"main circuit"));
	}
	if (impl_->bridge_layout) {
		if (auto projected = apply_layout(
						*impl_, *impl_->bridge_layout, qureg,
						TransformExecutionErrorCode::bridge_postselection_failed, "bridge");
		    !projected) {
			return std::unexpected(projected.error());
		}
	}
	if (impl_->continuation_stage.count != 0U) {
		if (auto executed =
		        detail::PreparationTransactionAccess::execute_preflighted_range(
								*impl_->program, qureg, impl_->continuation_stage);
		    !executed) {
			return std::unexpected(map_circuit_error(
					executed.error(),
					TransformExecutionErrorCode::continuation_execution_failed,
					"continuation circuit"));
		}
	}
	if (impl_->output_layout) {
		if (auto projected = apply_layout(
						*impl_, *impl_->output_layout, qureg,
						TransformExecutionErrorCode::output_postselection_failed, "output");
		    !projected) {
			return std::unexpected(projected.error());
		}
	}
	auto output_probability = detail::read_postselection_probability(
			impl_->native_api, qureg, "output postselection");
	if (!output_probability) {
		return std::unexpected(output_probability.error());
	}
	return PostselectionResult{.input_probability = *input_probability,
	                           .output_probability = *output_probability};
}

auto execute(QuESTExecutor const& executor,
             GQSVTTransform const& transform,
             Qureg& qureg)
		-> std::expected<PostselectionResult, TransformExecutionError> {
	auto prepared = prepare(executor, transform);
	if (!prepared) {
		return std::unexpected(prepared.error());
	}
	return prepared->execute(qureg);
}

auto condition(Qureg& qureg,
               PostselectionResult const& result,
               double tolerance)
		-> std::expected<void, TransformExecutionError> {
	auto native = detail::QuestNativeApi{};
	if (auto valid = validate_qureg(native, qureg); !valid) {
		return std::unexpected(valid.error());
	}
	return detail::condition_postselected_state(native, qureg, result, tolerance);
}

}  // namespace qsvt_tools::backend::quest
