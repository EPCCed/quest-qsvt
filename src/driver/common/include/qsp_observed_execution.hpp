#pragma once

#include "qsp_execution.hpp"

#include <detail/qsp_pipeline_graph.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <utility>

namespace qsvt::cli_driver {

namespace qsp_graph = qsp_tools::detail::graph_execution;
namespace qsp_solvers = qsp_tools::solvers;

/** Stable catalog coordinates for one ordered inverse-family attempt. */
struct QspCatalogAttempt final {
	std::size_t catalog_index{};
	std::size_t retry_tier{};
	auto operator==(QspCatalogAttempt const&) const -> bool = default;
};

/**
 * One caller-owned sequence of statically observed QSP graph submissions.
 *
 * The observer remains a concrete template argument all the way into the graph
 * context. Runtime selection between an unobserved and profiled session happens
 * outside this type and never changes numerical or executor dispatch.
 */
template <qsp_graph::GraphObserver Observer>
	requires std::copy_constructible<Observer>
class ObservedQspExecution final {
 public:
	static constexpr auto qsvt_driver_domain = std::uint64_t{0x51535654445256ULL};

	ObservedQspExecution(QspExecutionOwner& execution,
	                     Observer observer,
	                     std::uint64_t domain = qsvt_driver_domain) noexcept
			: execution_{execution},
				observer_{std::move(observer)},
				domain_{domain} {}

	ObservedQspExecution(ObservedQspExecution const&) = delete;
	auto operator=(ObservedQspExecution const&) -> ObservedQspExecution& = delete;
	ObservedQspExecution(ObservedQspExecution&&) noexcept = default;
	auto operator=(ObservedQspExecution&&) noexcept
			-> ObservedQspExecution& = default;

	template <qsp_solvers::QSPPipelineRequest Request>
	[[nodiscard]] auto run(
			Request request,
			std::optional<QspCatalogAttempt> catalog = std::nullopt)
			-> std::expected<qsp_solvers::PipelineResult<typename Request::real_type,
			                                             Request::route>,
			                 std::string> {
		auto const attempt = next_attempt_++;
		auto const root = qsp_graph::RootDescriptor{
				.domain = domain_,
				.attempt = attempt,
				.catalog_attempt = catalog.has_value(),
				.catalog_index = catalog ? catalog->catalog_index : std::size_t{},
				.retry_tier = catalog ? catalog->retry_tier : std::size_t{},
		};
		auto const& evidence = execution_.evidence();
		auto const requested = evidence.requested.value_or(evidence.effective);
		return execution_.visit(
				[&, owned = std::move(request)](auto const& executor) mutable {
					return qsp_solvers::detail::submit_qsp_observed(
										 executor, std::move(owned), root, requested,
										 evidence.effective, observer_)
					    .get();
				});
	}

	[[nodiscard]] auto submitted_attempts() const noexcept -> std::uint64_t {
		return next_attempt_;
	}

 private:
	QspExecutionOwner& execution_;
	Observer observer_;
	std::uint64_t domain_{};
	std::uint64_t next_attempt_{};
};

}  // namespace qsvt::cli_driver
