#include <backend/quest_transforms.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/stats.hpp>

#include "detail/logical_projector.hpp"
#include "detail/native_api.hpp"
#include "detail/preparation_transaction.hpp"
#include "detail/prepared_transform_stages.hpp"
#include "detail/statevector.hpp"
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
		-> QuestTransformError {
	return {
			.context = {.code = code, .detail = std::move(detail)},
			.cause = {},
	};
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

struct CheckedBytes final {
	std::size_t value{};
	bool overflow{};
};

[[nodiscard]] constexpr auto add_bytes(CheckedBytes accumulated,
                                       std::size_t amount) noexcept
		-> CheckedBytes {
	auto const maximum = std::numeric_limits<std::size_t>::max();
	auto const overflow = amount > maximum - accumulated.value;
	return {
			.value = overflow ? maximum : accumulated.value + amount,
			.overflow = accumulated.overflow || overflow,
	};
}

[[nodiscard]] constexpr auto add_capacity(CheckedBytes accumulated,
                                          std::size_t count,
                                          std::size_t element_bytes) noexcept
		-> CheckedBytes {
	auto const maximum = std::numeric_limits<std::size_t>::max();
	auto const overflow = count != 0U && element_bytes > maximum / count;
	return add_bytes({.value = accumulated.value,
	                  .overflow = accumulated.overflow || overflow},
	                 overflow ? maximum : count * element_bytes);
}

auto validate_layout(LogicalSubspaceLayout const& layout,
                     std::uint32_t required_qubits)
		-> std::expected<void, QuestTransformError> {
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
		-> std::expected<std::uint32_t, QuestTransformError> {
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
		-> std::expected<void, QuestTransformError> {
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
		-> QuestTransformError {
	return {
			.context =
					{
							.code = TransformExecutionErrorCode::resource_preparation_failed,
							.detail = std::move(stage) + " preparation failed",
					},
			.cause = cause,
	};
}

auto map_circuit_error(ExecutionError const& cause,
                       TransformExecutionErrorCode code,
                       std::string stage) -> QuestTransformError {
	return {
			.context =
					{
							.code = code,
							.detail = std::move(stage) + " execution failed",
					},
			.cause = cause,
	};
}

auto checked_logical_gate_count(circuit::UnitaryCircuit const& circuit)
		-> std::expected<std::size_t, QuestTransformError> {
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

struct detail::PreparedTransformStages::BranchScratch final {
	using Owner = UniqueStatevector<QuestNativeApi>;

	[[nodiscard]] static auto create(QuestNativeApi& api, std::uint32_t qubits)
			-> std::expected<std::unique_ptr<BranchScratch>, NativeError> {
		auto active = Owner::create(api, qubits);
		if (!active) {
			return std::unexpected(active.error());
		}
		auto inactive = Owner::create(api, qubits);
		if (!inactive) {
			return std::unexpected(inactive.error());
		}
		return std::unique_ptr<BranchScratch>{
				new BranchScratch{std::move(*active), std::move(*inactive)}};
	}

	BranchScratch(BranchScratch const&) = delete;
	auto operator=(BranchScratch const&) -> BranchScratch& = delete;
	Owner active;
	Owner inactive;

 private:
	BranchScratch(Owner active_owner, Owner inactive_owner) noexcept
			: active{std::move(active_owner)}, inactive{std::move(inactive_owner)} {}
};

detail::PreparedTransformStages::PreparedTransformStages() = default;
detail::PreparedTransformStages::~PreparedTransformStages() = default;

struct PreparedTransform::Impl final {
	std::unique_ptr<detail::PreparedTransformStages> stages;
};

namespace {

auto finalize_stats(detail::PreparedTransformStages& impl) noexcept -> void {
	impl.statistics.prepared_programs = impl.program ? 1U : 0U;
	impl.statistics.logical_unitary_stages =
			impl.continuation_stage.count == 0U ? 1U : 2U;
	impl.statistics.main_instruction_count = impl.main_stage.count;
	impl.statistics.continuation_instruction_count =
			impl.continuation_stage.count;
	impl.statistics.unique_projectors = impl.projectors.size();
	impl.statistics.native_projector_compilations = impl.projectors.size();
	auto projector_bytes = CheckedBytes{};
	for (auto const& projector : impl.projectors) {
		projector_bytes =
				add_bytes(projector_bytes, projector.host_element_bytes());
	}
	impl.statistics.native_projector_host_element_bytes = projector_bytes.value;
	auto owners = add_bytes({}, sizeof(detail::PreparedTransformStages));
	owners = add_capacity(owners, impl.projectors.capacity(),
	                      sizeof(decltype(impl.projectors)::value_type));
	owners = add_capacity(owners, impl.layouts.capacity(),
	                      sizeof(decltype(impl.layouts)::value_type));
	owners = std::ranges::fold_left(
			impl.layouts, owners,
			[](CheckedBytes accumulated,
	       detail::PreparedTransformLayout const& layout) noexcept {
				for (auto const capacity :
		         {layout.query.capacity(), layout.ancillas.capacity(),
		          layout.states.capacity()}) {
					accumulated = add_capacity(accumulated, capacity, sizeof(int));
				}
				return accumulated;
			});
	if (impl.branch_scratch) {
		owners = add_bytes(owners,
		                   sizeof(detail::PreparedTransformStages::BranchScratch));
	}
	impl.statistics.transform_owner_host_bytes = owners.value;
	if (impl.program) {
		impl.statistics.shared_program = impl.program->stats();
		impl.statistics.structured_scratch_matrices =
				impl.statistics.shared_program.structured_scratch_matrices;
		impl.statistics.resident_scratch_element_bytes =
				impl.statistics.shared_program.resident_scratch_element_bytes;
	}
	auto native = add_bytes(
			{.value = impl.statistics.shared_program.native_host_element_bytes,
	     .overflow = impl.statistics.shared_program.overflow},
			projector_bytes.value);
	impl.statistics.total_native_host_element_bytes = native.value;
	auto total = add_bytes(
			{.value =
	         impl.statistics.shared_program.total_modeled_prepared_host_bytes,
	     .overflow = impl.statistics.shared_program.overflow},
			owners.value);
	total = add_bytes(total, projector_bytes.value);
	impl.statistics.total_modeled_prepared_host_bytes = total.value;
	impl.statistics.overflow = projector_bytes.overflow || owners.overflow ||
	                           native.overflow || total.overflow ||
	                           impl.statistics.shared_program.overflow;
	impl.statistics.host_model_arithmetic_complete =
			impl.statistics.shared_program.host_model_arithmetic_complete &&
			!impl.statistics.overflow;
}

auto preflight_layout_application(detail::PreparedTransformStages const& impl,
                                  detail::PreparedTransformLayout const& layout,
                                  Qureg const& qureg)
		-> std::expected<void, QuestTransformError> {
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

auto apply_layout(detail::PreparedTransformStages& impl,
                  std::size_t index,
                  Qureg& qureg,
                  TransformExecutionErrorCode error_code,
                  std::string stage)
		-> std::expected<void, QuestTransformError> {
	auto& layout = impl.layouts[index];
	if (impl.branch) {
		if (!impl.branch_scratch) {
			return std::unexpected(execution_error(
					TransformExecutionErrorCode::resource_preparation_failed,
					"controlled transform projector scratch is incomplete"));
		}
		return detail::apply_branch_postselection_projector(
				impl.native_api, impl.projectors[layout.native_projector], qureg,
				impl.branch_scratch->active.get(), impl.branch_scratch->inactive.get(),
				static_cast<int>(impl.branch->outer.value), impl.branch->on,
				layout.ancillas, layout.states, layout.query, error_code,
				std::move(stage));
	}
	return detail::apply_postselection_projector(
			impl.native_api, impl.projectors[layout.native_projector], qureg,
			layout.ancillas, layout.states, layout.query, error_code,
			std::move(stage));
}

auto accumulate_execution(ExecutionStats& total,
                          ExecutionStats const& stage) noexcept -> void {
	total.instructions_applied =
			add_saturating(total.instructions_applied, stage.instructions_applied);
	total.preparation_storage_blocks = add_saturating(
			total.preparation_storage_blocks, stage.preparation_storage_blocks);
	total.application_storage_blocks = add_saturating(
			total.application_storage_blocks, stage.application_storage_blocks);
	total.native_matrix_compilations = add_saturating(
			total.native_matrix_compilations, stage.native_matrix_compilations);
	total.scratch_refills =
			add_saturating(total.scratch_refills, stage.scratch_refills);
	total.scratch_syncs =
			add_saturating(total.scratch_syncs, stage.scratch_syncs);
	total.coordinate_native_calls = add_saturating(total.coordinate_native_calls,
	                                               stage.coordinate_native_calls);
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
	return impl_ != nullptr && impl_->stages != nullptr;
}

auto PreparedTransform::stats() const noexcept -> PreparedTransformStats {
	if (!valid()) {
		return {};
	}
	auto result = impl_->stages->statistics;
	auto owners = add_bytes(
			{.value = result.transform_owner_host_bytes, .overflow = result.overflow},
			sizeof(Impl));
	auto total = add_bytes({.value = result.total_modeled_prepared_host_bytes,
	                        .overflow = result.overflow},
	                       sizeof(Impl));
	result.transform_owner_host_bytes = owners.value;
	result.total_modeled_prepared_host_bytes = total.value;
	result.overflow = result.overflow || owners.overflow || total.overflow;
	result.host_model_arithmetic_complete =
			result.host_model_arithmetic_complete && !result.overflow;
	return result;
}

auto PreparedTransform::required_qubits() const noexcept
		-> std::optional<std::uint32_t> {
	return valid() ? std::optional{impl_->stages->required_qubits} : std::nullopt;
}

auto detail::prepare_transform_stages(QuESTExecutor const& executor,
                                      GQSVTTransform const& transform,
                                      std::optional<TransformBranch> branch)
		-> std::expected<std::unique_ptr<PreparedTransformStages>,
                     QuestTransformError> {
	auto contract = validate_transform_contract(transform);
	if (!contract) {
		return std::unexpected(contract.error());
	}
	auto impl = std::make_unique<PreparedTransformStages>();
	impl->required_qubits = *contract;
	impl->branch = branch;
	if (branch) {
		if (branch->offset.value < 0 ||
		    branch->outer.value >= std::numeric_limits<std::uint32_t>::max() ||
		    *contract > std::numeric_limits<std::uint32_t>::max() -
		                    static_cast<std::uint32_t>(branch->offset.value)) {
			return std::unexpected(execution_error(
					TransformExecutionErrorCode::invalid_layout,
					"controlled transform relocation is not representable"));
		}
		impl->required_qubits =
				*contract + static_cast<std::uint32_t>(branch->offset.value);
		if (branch->outer.value >= impl->required_qubits) {
			return std::unexpected(
					execution_error(TransformExecutionErrorCode::invalid_layout,
			                    "controlled transform outer qubit is out of range"));
		}
	}
	impl->projectors.reserve(3U);
	impl->layouts.reserve(3U);
	auto main_count = checked_logical_gate_count(transform.circuit());
	if (!main_count) {
		return std::unexpected(main_count.error());
	}
	auto stage_circuits = std::vector<circuit::UnitaryCircuit>{};
	stage_circuits.reserve(transform.postselection().continuation() ? 2U : 1U);
	auto relocate_and_control = [&](circuit::UnitaryCircuit const& source)
			-> std::expected<circuit::UnitaryCircuit, QuestTransformError> {
		if (!branch) {
			return source;
		}
		auto const control =
				circuit::Control{.qubit = branch->outer, .on = branch->on};
		auto controls = circuit::Controls::make(
				std::span<circuit::Control const>{&control, std::size_t{1}});
		if (!controls) {
			return std::unexpected(execution_error(
					TransformExecutionErrorCode::resource_preparation_failed,
					"controlled transform branch construction failed"));
		}
		auto frozen =
				circuit::freeze(circuit::control(circuit::shift(source, branch->offset),
		                                     std::move(*controls)),
		                    circuit::RegisterShape{impl->required_qubits});
		if (!frozen) {
			return std::unexpected(execution_error(
					TransformExecutionErrorCode::resource_preparation_failed,
					"controlled transform stage freezing failed"));
		}
		return std::move(*frozen);
	};
	auto main = relocate_and_control(transform.circuit());
	if (!main) {
		return std::unexpected(main.error());
	}
	stage_circuits.emplace_back(std::move(*main));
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
		auto continued = relocate_and_control(continuation);
		if (!continued) {
			return std::unexpected(continued.error());
		}
		stage_circuits.emplace_back(std::move(*continued));
	}
	auto staged = circuit::freeze(circuit::sequence(std::move(stage_circuits)),
	                              circuit::RegisterShape{impl->required_qubits});
	if (!staged) {
		return std::unexpected(execution_error(
				TransformExecutionErrorCode::resource_preparation_failed,
				"shared staged program freezing failed"));
	}
	auto prepared = executor.prepare(*staged);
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
	if (branch) {
		for (auto& layout : impl->layouts) {
			for (auto& query : layout.query) {
				query += branch->offset.value;
			}
			for (auto& ancilla : layout.ancillas) {
				ancilla += branch->offset.value;
			}
		}
		auto branch_scratch = PreparedTransformStages::BranchScratch::create(
				impl->native_api, impl->required_qubits);
		if (!branch_scratch) {
			return std::unexpected(execution_error(
					TransformExecutionErrorCode::resource_preparation_failed,
					"controlled transform statevector scratch preparation failed"));
		}
		impl->branch_scratch = std::move(*branch_scratch);
	}
	finalize_stats(*impl);
	return impl;
}

auto detail::execute_transform_stages(PreparedTransformStages& impl,
                                      Qureg& qureg)
		-> std::expected<PostselectionResult, QuestTransformError> {
	if (!impl.program) {
		return std::unexpected(execution_error(
				TransformExecutionErrorCode::resource_preparation_failed,
				"prepared transform is moved from or incomplete"));
	}
	if (auto valid = validate_qureg(impl.native_api, qureg, impl.required_qubits);
	    !valid) {
		return std::unexpected(valid.error());
	}
	if (auto valid = detail::PreparationTransactionAccess::preflight_prepared(
					*impl.program, qureg);
	    !valid) {
		return std::unexpected(map_circuit_error(
				valid.error(), TransformExecutionErrorCode::circuit_execution_failed,
				"shared staged program preflight"));
	}
	for (auto const& layout : impl.layouts) {
		if (auto valid = preflight_layout_application(impl, layout, qureg);
		    !valid) {
			return std::unexpected(valid.error());
		}
	}
	auto input_probability = std::expected<double, QuestTransformError>{};
	if (impl.input_layout) {
		if (auto projected = apply_layout(
						impl, *impl.input_layout, qureg,
						TransformExecutionErrorCode::input_postselection_failed, "input");
		    !projected) {
			return std::unexpected(projected.error());
		}
		input_probability = detail::read_postselection_probability(
				impl.native_api, qureg, "input postselection");
	} else {
		input_probability = detail::read_postselection_probability(
				impl.native_api, qureg, "initial");
	}
	if (!input_probability) {
		return std::unexpected(input_probability.error());
	}
	auto execution = ExecutionStats{};
	if (auto executed =
	        detail::PreparationTransactionAccess::execute_preflighted_range(
							*impl.program, qureg, impl.main_stage);
	    !executed) {
		return std::unexpected(map_circuit_error(
				executed.error(), TransformExecutionErrorCode::circuit_execution_failed,
				"main circuit"));
	} else {
		accumulate_execution(execution, *executed);
	}
	if (impl.bridge_layout) {
		if (auto projected = apply_layout(
						impl, *impl.bridge_layout, qureg,
						TransformExecutionErrorCode::bridge_postselection_failed, "bridge");
		    !projected) {
			return std::unexpected(projected.error());
		}
	}
	if (impl.continuation_stage.count != 0U) {
		if (auto executed =
		        detail::PreparationTransactionAccess::execute_preflighted_range(
								*impl.program, qureg, impl.continuation_stage);
		    !executed) {
			return std::unexpected(map_circuit_error(
					executed.error(),
					TransformExecutionErrorCode::continuation_execution_failed,
					"continuation circuit"));
		} else {
			accumulate_execution(execution, *executed);
		}
	}
	if (impl.output_layout) {
		if (auto projected = apply_layout(
						impl, *impl.output_layout, qureg,
						TransformExecutionErrorCode::output_postselection_failed, "output");
		    !projected) {
			return std::unexpected(projected.error());
		}
	}
	auto output_probability = detail::read_postselection_probability(
			impl.native_api, qureg, "output postselection");
	if (!output_probability) {
		return std::unexpected(output_probability.error());
	}
	impl.statistics.last_execution = execution;
	return PostselectionResult{.input_probability = *input_probability,
	                           .output_probability = *output_probability};
}

auto detail::testing::execute_transform_stage(PreparedTransformStages& impl,
                                              TransformStage stage,
                                              Qureg& qureg)
		-> std::expected<void, QuestTransformError> {
	if (!impl.program) {
		return std::unexpected(execution_error(
				TransformExecutionErrorCode::resource_preparation_failed,
				"prepared transform is moved from or incomplete"));
	}
	if (auto valid = validate_qureg(impl.native_api, qureg, impl.required_qubits);
	    !valid) {
		return std::unexpected(valid.error());
	}
	if (auto valid = detail::PreparationTransactionAccess::preflight_prepared(
					*impl.program, qureg);
	    !valid) {
		return std::unexpected(map_circuit_error(
				valid.error(), TransformExecutionErrorCode::circuit_execution_failed,
				"shared staged program preflight"));
	}
	auto apply_optional =
			[&](std::optional<std::size_t> layout, TransformExecutionErrorCode code,
	        std::string name) -> std::expected<void, QuestTransformError> {
		return layout ? apply_layout(impl, *layout, qureg, code, std::move(name))
		              : std::expected<void, QuestTransformError>{};
	};
	auto execute_range =
			[&](detail::PreparedInstructionRange range,
	        TransformExecutionErrorCode code,
	        std::string name) -> std::expected<void, QuestTransformError> {
		if (range.count == 0U) {
			return {};
		}
		auto executed =
				detail::PreparationTransactionAccess::execute_preflighted_range(
						*impl.program, qureg, range);
		if (!executed) {
			return std::unexpected(
					map_circuit_error(executed.error(), code, std::move(name)));
		}
		return {};
	};
	switch (stage) {
		case TransformStage::input_projector:
			return apply_optional(
					impl.input_layout,
					TransformExecutionErrorCode::input_postselection_failed, "input");
		case TransformStage::main_unitary:
			return execute_range(
					impl.main_stage,
					TransformExecutionErrorCode::circuit_execution_failed,
					"main circuit");
		case TransformStage::bridge_projector:
			return apply_optional(
					impl.bridge_layout,
					TransformExecutionErrorCode::bridge_postselection_failed, "bridge");
		case TransformStage::continuation_unitary:
			return execute_range(
					impl.continuation_stage,
					TransformExecutionErrorCode::continuation_execution_failed,
					"continuation circuit");
		case TransformStage::output_projector:
			return apply_optional(
					impl.output_layout,
					TransformExecutionErrorCode::output_postselection_failed, "output");
	}
	return std::unexpected(
			execution_error(TransformExecutionErrorCode::invalid_layout,
	                    "unknown prepared transform stage"));
}

auto prepare(QuESTExecutor const& executor, GQSVTTransform const& transform)
		-> std::expected<PreparedTransform, QuestTransformError> {
	auto stages = detail::prepare_transform_stages(executor, transform);
	if (!stages) {
		return std::unexpected(stages.error());
	}
	auto impl = std::make_unique<PreparedTransform::Impl>();
	impl->stages = std::move(*stages);
	return PreparedTransform{std::move(impl)};
}

auto PreparedTransform::execute(Qureg& qureg)
		-> std::expected<PostselectionResult, QuestTransformError> {
	if (!valid()) {
		return std::unexpected(execution_error(
				TransformExecutionErrorCode::resource_preparation_failed,
				"prepared transform is moved from or incomplete"));
	}
	return detail::execute_transform_stages(*impl_->stages, qureg);
}

auto execute(QuESTExecutor const& executor,
             GQSVTTransform const& transform,
             Qureg& qureg)
		-> std::expected<PostselectionResult, QuestTransformError> {
	auto prepared = prepare(executor, transform);
	if (!prepared) {
		return std::unexpected(prepared.error());
	}
	return prepared->execute(qureg);
}

auto condition(Qureg& qureg,
               PostselectionResult const& result,
               double tolerance) -> std::expected<void, QuestTransformError> {
	auto native = detail::QuestNativeApi{};
	if (auto valid = validate_qureg(native, qureg); !valid) {
		return std::unexpected(valid.error());
	}
	return detail::condition_postselected_state(native, qureg, result, tolerance);
}

}  // namespace qsvt_tools::backend::quest
