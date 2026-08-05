#pragma once

#include <gqsvt.hpp>

#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace qsvt_tools::detail {

class GQSVTFactoryAccess final {
 public:
	[[nodiscard]] static auto logical_layout(circuit::Controls ancillas,
	                                         std::vector<circuit::Qubit> query,
	                                         circuit::IsometryHandle isometry,
	                                         circuit::ProjectorHandle projector)
			-> std::shared_ptr<LogicalSubspaceLayout const> {
		return std::shared_ptr<LogicalSubspaceLayout const>(
				new LogicalSubspaceLayout{std::move(ancillas), std::move(query),
		                              std::move(isometry), std::move(projector)});
	}

	[[nodiscard]] static auto layout(
			std::vector<circuit::Qubit> query,
			std::shared_ptr<LogicalSubspaceLayout const> input,
			std::optional<std::shared_ptr<LogicalSubspaceLayout const>> output =
					std::nullopt) -> std::shared_ptr<GQSVTLayout const> {
		return std::shared_ptr<GQSVTLayout const>(
				new GQSVTLayout{std::move(query), std::move(input), std::move(output)});
	}

	[[nodiscard]] static auto transform(
			circuit::UnitaryCircuit circuit,
			std::shared_ptr<GQSVTLayout const> layout,
			GQSVTStrategy route,
			GQSVTParity parity,
			double normalization,
			std::size_t degree,
			SourceQueryCounts source_queries,
			GQSVTPostselection requested,
			analysis::BlockEncodingGuarantee guarantee,
			std::optional<PostselectionContinuation> continuation = std::nullopt)
			-> GQSVTTransform {
		auto input = layout->input();
		auto output = layout->output();
		return GQSVTTransform{
				std::move(circuit),
				std::move(layout),
				route,
				parity,
				normalization,
				degree,
				source_queries,
				PostselectionContract{requested, std::move(input), std::move(output),
		                          std::move(continuation)},
				std::make_shared<analysis::BlockEncodingGuarantee const>(
						std::move(guarantee))};
	}

	[[nodiscard]] static auto continuation(
			std::shared_ptr<LogicalSubspaceLayout const> layout,
			circuit::UnitaryCircuit circuit) -> PostselectionContinuation {
		return PostselectionContinuation{std::move(layout), std::move(circuit)};
	}
};

}  // namespace qsvt_tools::detail
