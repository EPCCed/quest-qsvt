#pragma once

#include "logical_projector.hpp"
#include "native_api.hpp"
#include "preparation_transaction.hpp"
#include "transform_preparation.hpp"

#include <backend/quest_transforms.hpp>

#include <circuit/values.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <vector>

namespace qsvt_tools::backend::quest::detail {

struct TransformBranch final {
	circuit::Qubit outer;
	bool on{};
	circuit::QubitOffset offset{};
};

class PreparedTransformStages final {
 public:
	PreparedTransformStages();
	~PreparedTransformStages();
	PreparedTransformStages(PreparedTransformStages&&) = delete;
	auto operator=(PreparedTransformStages&&)
			-> PreparedTransformStages& = delete;
	PreparedTransformStages(PreparedTransformStages const&) = delete;
	auto operator=(PreparedTransformStages const&)
			-> PreparedTransformStages& = delete;

	QuestNativeApi native_api;
	std::vector<PreparedLogicalProjector<QuestNativeApi>> projectors;
	std::vector<PreparedTransformLayout> layouts;
	std::optional<PreparedCircuit> program;
	PreparedInstructionRange main_stage{};
	PreparedInstructionRange continuation_stage{};
	std::optional<std::size_t> input_layout;
	std::optional<std::size_t> bridge_layout;
	std::optional<std::size_t> output_layout;
	std::optional<TransformBranch> branch;
	struct BranchScratch;
	std::unique_ptr<BranchScratch> branch_scratch;
	std::uint32_t required_qubits{};
	PreparedTransformStats statistics{};
};

[[nodiscard]] auto prepare_transform_stages(
		QuESTExecutor const&,
		GQSVTTransform const&,
		std::optional<TransformBranch> = std::nullopt)
		-> std::expected<std::unique_ptr<PreparedTransformStages>,
                     TransformExecutionError>;

[[nodiscard]] auto execute_transform_stages(PreparedTransformStages&, Qureg&)
		-> std::expected<PostselectionResult, TransformExecutionError>;

namespace testing {

enum class TransformStage : std::uint8_t {
	input_projector,
	main_unitary,
	bridge_projector,
	continuation_unitary,
	output_projector,
};

[[nodiscard]] auto execute_transform_stage(PreparedTransformStages&,
                                           TransformStage,
                                           Qureg&)
		-> std::expected<void, TransformExecutionError>;

}  // namespace testing

}  // namespace qsvt_tools::backend::quest::detail
