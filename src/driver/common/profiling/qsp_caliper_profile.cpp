#include "qsp_caliper_profile.hpp"

#include "native_floating_environment.hpp"
#include "profile_sha256.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <exception>
#include <fstream>
#include <mutex>
#include <ranges>
#include <shared_mutex>
#include <system_error>
#include <utility>
#include <vector>

#include <caliper/cali.h>
#include <caliper/caliper-config.h>
#include <caliper/Caliper.h>
#include <caliper/ConfigManager.h>
#include <hpx/modules/threadmanager.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

namespace qsvt::cli_driver::profiling {
namespace {

namespace graph = qsp_tools::detail::graph_execution;

inline constexpr auto scheduler_counter_source =
		std::string_view{"hpx.node_local_thread_manager.cumulative_totals"};
inline constexpr auto scheduler_counter_window =
		std::string_view{"complete_joined_qsp_graph_or_retry_body"};

[[nodiscard]] auto restore_floating_environment(
		utils::floating_point::NativeFloatingEnvironment const& environment,
		FloatingEnvironmentRestoreContext context) noexcept -> bool {
	if (environment.install()) {
		return true;
	}
	if (floating_environment_restore_failure_action(context) ==
	    FloatingEnvironmentRestoreFailureAction::fail_stop) {
		std::terminate();
	}
	return false;
}

[[nodiscard]] auto manager_lifecycle_error(cali::ConfigManager const& manager,
                                           std::string_view operation)
		-> std::optional<std::string> {
	if (!manager.error()) {
		return std::nullopt;
	}
	auto const detail = manager.error_msg();
	auto message = std::string{"Caliper "};
	message.append(operation);
	message.append(" error");
	if (!detail.empty()) {
		message.append(": ");
		message.append(detail);
	}
	return message;
}

[[nodiscard]] auto rank_configuration_outputs(std::string configuration,
                                              std::size_t rank,
                                              std::size_t size)
		-> std::expected<std::string, std::string> {
	if (size <= 1) {
		return configuration;
	}
	auto const is_space = [](char value) {
		return std::isspace(static_cast<unsigned char>(value)) != 0;
	};
	auto index = std::size_t{};
	while (index < configuration.size()) {
		if (configuration[index] == '\'' || configuration[index] == '"') {
			auto const quote = configuration[index++];
			while (index < configuration.size() && configuration[index] != quote) {
				index +=
						configuration[index] == '\\' && index + 1 < configuration.size()
								? 2U
								: 1U;
			}
			index += index < configuration.size() ? 1U : 0U;
			continue;
		}
		constexpr auto option = std::string_view{"output"};
		auto const left_boundary = index == 0 || configuration[index - 1] == '(' ||
		                           configuration[index - 1] == ',' ||
		                           is_space(configuration[index - 1]);
		if (!left_boundary || std::string_view{configuration}.substr(
															index, option.size()) != option) {
			++index;
			continue;
		}

		auto delimiter = index + option.size();
		while (delimiter < configuration.size() &&
		       is_space(configuration[delimiter])) {
			++delimiter;
		}
		if (delimiter == configuration.size() || configuration[delimiter] != '=') {
			++index;
			continue;
		}
		auto value_begin = delimiter + 1U;
		while (value_begin < configuration.size() &&
		       is_space(configuration[value_begin])) {
			++value_begin;
		}
		if (value_begin == configuration.size()) {
			return std::unexpected("Caliper output option has no value");
		}

		auto const quote =
				configuration[value_begin] == '\'' || configuration[value_begin] == '"'
		        ? configuration[value_begin]
		        : char{};
		auto content_begin = value_begin + (quote == char{} ? 0U : 1U);
		auto content_end = content_begin;
		if (quote != char{}) {
			while (content_end < configuration.size() &&
			       configuration[content_end] != quote) {
				content_end += configuration[content_end] == '\\' &&
				                       content_end + 1U < configuration.size()
													 ? 2U
													 : 1U;
			}
			if (content_end == configuration.size()) {
				return std::unexpected("Caliper output option has an unmatched quote");
			}
		} else {
			while (content_end < configuration.size() &&
			       configuration[content_end] != ',' &&
			       configuration[content_end] != ')') {
				++content_end;
			}
			while (content_end > content_begin &&
			       is_space(configuration[content_end - 1U])) {
				--content_end;
			}
		}

		auto ranked =
				ranked_output_path(std::filesystem::path{configuration.substr(
															 content_begin, content_end - content_begin)},
				                   rank, size);
		if (!ranked) {
			return std::unexpected(std::move(ranked.error()));
		}
		auto replacement = ranked->string();
		configuration.replace(content_begin, content_end - content_begin,
		                      replacement);
		index = content_begin + replacement.size() + (quote == char{} ? 0U : 1U);
	}
	return configuration;
}

[[nodiscard]] constexpr auto event_name(graph::GraphEventKind kind) noexcept
		-> std::string_view {
	using enum graph::GraphEventKind;
	switch (kind) {
		case graph_start:
			return "graph.start";
		case graph_finish:
			return "graph.finish";
		case task_submit:
			return "task.submit";
		case task_start:
			return "task.start";
		case task_finish:
			return "task.finish";
		case task_skip:
			return "task.skip";
		case edge:
			return "dependency.edge";
	}
	return "unknown";
}

[[nodiscard]] constexpr auto stage_name(graph::StageId stage) noexcept
		-> std::string_view {
	using enum graph::StageId;
	switch (stage) {
		case validation:
			return "validation";
		case approximation:
			return "remez";
		case materialization:
			return "materialization";
		case preparation:
			return "preparation";
		case normalization:
			return "normalization";
		case norm:
			return "norm";
		case completion:
			return "weiss";
		case inverse_nlft:
			return "inverse-nlft";
		case reconstruction:
			return "forward-nlft-and-certification";
		case lowering:
			return "lowering";
		case report_seal:
			return "report-construction";
	}
	return "unknown";
}

[[nodiscard]] constexpr auto semantic_name(
		graph::SemanticNode semantic) noexcept -> std::string_view {
	using enum graph::SemanticNode;
	switch (semantic) {
		case request_validation:
			return "request-validation";
		case remez_approximation:
			return "remez-approximation";
		case target_materialize:
			return "target-materialize";
		case target_prepare:
			return "target-prepare";
		case support_normalize:
			return "support-normalize";
		case norm_batch:
			return "norm-batch";
		case norm_batch_join:
			return "norm-batch-join";
		case weiss_pointwise:
			return "weiss-pointwise";
		case weiss_pointwise_join:
			return "weiss-pointwise-join";
		case weiss_interpolate:
			return "weiss-interpolate";
		case weiss_residual:
			return "weiss-residual";
		case weiss_certify:
			return "weiss-certify";
		case nlft_forward:
			return "nlft-forward";
		case nlft_forward_join:
			return "nlft-forward-join";
		case nlft_inverse_upper:
			return "nlft-inverse-upper";
		case nlft_inverse_midpoint:
			return "nlft-inverse-midpoint";
		case nlft_inverse_lower:
			return "nlft-inverse-lower";
		case nlft_inverse_output:
			return "nlft-inverse-output";
		case reconstruction_fast:
			return "reconstruction-fast";
		case reconstruction_certified:
			return "direct-certification";
		case reconstruction_join:
			return "reconstruction-join";
		case phase_lowering:
			return "phase-lowering";
		case control_lowering:
			return "control-lowering";
		case report_seal:
			return "report-construction";
	}
	return "unknown";
}

[[nodiscard]] constexpr auto outcome_name(
		graph::GraphEventOutcome outcome) noexcept -> std::string_view {
	using enum graph::GraphEventOutcome;
	switch (outcome) {
		case none:
			return "none";
		case success:
			return "success";
		case body_failure:
			return "body-failure";
		case infrastructure_failure:
			return "infrastructure-failure";
		case dependency_failure:
			return "dependency-failure";
	}
	return "unknown";
}

[[nodiscard]] constexpr auto executor_name(graph::ExecutorKind kind) noexcept
		-> std::string_view {
	using enum graph::ExecutorKind;
	switch (kind) {
		case sequenced:
			return "sequenced";
		case scheduled:
			return "scheduled";
	}
	return "unknown";
}

[[nodiscard]] constexpr auto scheduler_name(graph::SchedulerKind kind) noexcept
		-> std::string_view {
	using enum graph::SchedulerKind;
	switch (kind) {
		case inline_deferred:
			return "inline-deferred";
		case thread_pool:
			return "thread-pool";
	}
	return "unknown";
}

[[nodiscard]] auto difference(std::optional<std::int64_t> before,
                              std::optional<std::int64_t> after) noexcept
		-> std::optional<std::int64_t> {
	if (!before || !after || *after < *before) {
		return std::nullopt;
	}
	return *after - *before;
}

[[nodiscard]] auto service_enabled(cali::config_map_t const& configuration,
                                   std::string_view service) -> bool {
	auto const enabled = configuration.find("CALI_SERVICES_ENABLE");
	if (enabled == configuration.end()) {
		return false;
	}
	auto names = std::string_view{enabled->second} | std::views::split(',');
	return std::ranges::any_of(names, [service](auto const& name) {
		return std::ranges::equal(name, service);
	});
}

[[nodiscard]] auto configured_output(cali::ConfigManager const& manager,
                                     std::filesystem::path fallback)
		-> std::expected<std::filesystem::path, std::string> {
	struct OutputService final {
		std::string_view service;
		std::string_view filename;
	};
	static constexpr auto services = std::array{
			OutputService{"recorder", "CALI_RECORDER_FILENAME"},
			OutputService{"report", "CALI_REPORT_FILENAME"},
			OutputService{"mpireport", "CALI_MPIREPORT_FILENAME"},
	};

	auto outputs = std::vector<std::filesystem::path>{};
	for (auto const& controller : manager.get_all_channels()) {
		auto const configuration = controller->copy_config();
		for (auto const& output_service : services) {
			if (!service_enabled(configuration, output_service.service)) {
				continue;
			}
			auto const configured =
					configuration.find(std::string{output_service.filename});
			if (configured == configuration.end() || configured->second.empty()) {
				continue;
			}
			auto output = std::filesystem::path{configured->second};
			if (output_service.service == "recorder") {
				if (auto const directory =
				        configuration.find("CALI_RECORDER_DIRECTORY");
				    directory != configuration.end() && !directory->second.empty()) {
					output = std::filesystem::path{directory->second} / output;
				}
			}
			auto const equivalent =
					std::ranges::find_if(outputs, [&output](auto const& present) {
						return present.lexically_normal() == output.lexically_normal();
					});
			if (equivalent == outputs.end()) {
				outputs.push_back(std::move(output));
			}
		}
	}

	if (outputs.empty()) {
		return fallback;
	}
	if (outputs.size() != 1) {
		return std::unexpected(
				"Caliper configuration selects multiple profile output artifacts");
	}
	return std::move(outputs.front());
}

[[nodiscard]] constexpr auto hpx_version() noexcept -> std::string_view {
#if defined(QUEST_QSVT_PROFILE_HPX_VERSION)
	return QUEST_QSVT_PROFILE_HPX_VERSION;
#else
	return "unknown";
#endif
}

}  // namespace

struct CaliperObserver::State final {
	struct ActiveChannel final {
		[[maybe_unused]] cali::Channel owner;  // Retains the channel body lifetime.
		cali_id_t id;
		cali::ChannelBody* body;
	};

	explicit State(std::vector<cali::Channel> active_channels)
			: channels{},
				attributes{
						cali_create_attribute("qsp.event.schema",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.event",
						                      CALI_TYPE_STRING,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.graph.id",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.node.stage",
						                      CALI_TYPE_STRING,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.node.index",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.node.semantic",
						                      CALI_TYPE_STRING,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.event.outcome",
						                      CALI_TYPE_STRING,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.event.correlation",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.edge.source.stage",
						                      CALI_TYPE_STRING,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.edge.source.index",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.edge.has_source",
						                      CALI_TYPE_BOOL,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.edge.id",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.root.domain",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.root.instance",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.root.attempt",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.root.route",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.attempt.catalog",
						                      CALI_TYPE_BOOL,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.attempt.catalog_index",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.attempt.retry_tier",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.workers.requested",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.workers.effective",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.executor.kind",
						                      CALI_TYPE_STRING,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.scheduler.kind",
						                      CALI_TYPE_STRING,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.task.logical_work",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.task.has_logical_work",
						                      CALI_TYPE_BOOL,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute("qsp.task.transient_workspace_weight_bytes",
						                      CALI_TYPE_UINT,
						                      CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS),
						cali_create_attribute(
								"qsp.task.has_transient_workspace_weight_bytes",
								CALI_TYPE_BOOL,
								CALI_ATTR_ASVALUE | CALI_ATTR_SKIP_EVENTS)} {
		channels.reserve(active_channels.size());
		std::ranges::for_each(active_channels, [&](auto& channel) {
			auto const id = channel.id();
			auto* const body = channel.body();
			channels.push_back(
					ActiveChannel{.owner = std::move(channel), .id = id, .body = body});
		});
	}

	auto set_string(std::string_view name, std::string_view value) const -> void {
		auto caliper = cali::Caliper::instance();
		auto const attribute = caliper.create_attribute(
				std::string{name}, CALI_TYPE_STRING,
				CALI_ATTR_GLOBAL | CALI_ATTR_SKIP_EVENTS | CALI_ATTR_UNALIGNED);
		auto const variant =
				cali::Variant{CALI_TYPE_STRING, value.data(), value.size()};
		std::ranges::for_each(channels, [&](auto const& channel) {
			caliper.set(channel.body, attribute, variant);
		});
	}

	auto set_uint(std::string_view name, std::uint64_t value) const -> void {
		auto caliper = cali::Caliper::instance();
		auto const attribute = caliper.create_attribute(
				std::string{name}, CALI_TYPE_UINT,
				CALI_ATTR_GLOBAL | CALI_ATTR_SKIP_EVENTS | CALI_ATTR_UNALIGNED);
		auto const variant = cali::Variant{value};
		std::ranges::for_each(channels, [&](auto const& channel) {
			caliper.set(channel.body, attribute, variant);
		});
	}

	auto set_bool(std::string_view name, bool value) const -> void {
		auto caliper = cali::Caliper::instance();
		auto const attribute = caliper.create_attribute(
				std::string{name}, CALI_TYPE_BOOL,
				CALI_ATTR_GLOBAL | CALI_ATTR_SKIP_EVENTS | CALI_ATTR_UNALIGNED);
		auto const variant = cali::Variant{value};
		std::ranges::for_each(channels, [&](auto const& channel) {
			caliper.set(channel.body, attribute, variant);
		});
	}

	auto set_optional_counter(std::string_view name,
	                          std::optional<std::int64_t> value) const -> void {
		auto const available = value && *value >= 0;
		set_uint(name, available ? static_cast<std::uint64_t>(*value) : 0U);
		set_bool(std::string{name} + ".available", available);
	}

	auto set_scheduler_window(SchedulerWindow const& scheduler) const -> void {
		struct Counter final {
			std::string_view name;
			std::optional<std::int64_t> SchedulerTotals::* value;
		};
		struct Sample final {
			std::string_view name;
			SchedulerTotals const* totals;
		};
		static constexpr auto counters = std::array{
				Counter{"executed_threads", &SchedulerTotals::executed_threads},
				Counter{"executed_thread_phases",
				        &SchedulerTotals::executed_thread_phases},
				Counter{"stealing.from_pending", &SchedulerTotals::stolen_from_pending},
				Counter{"stealing.from_staged", &SchedulerTotals::stolen_from_staged},
				Counter{"stealing.to_pending", &SchedulerTotals::stolen_to_pending},
				Counter{"stealing.to_staged", &SchedulerTotals::stolen_to_staged},
		};
		auto const samples = std::array{
				Sample{"before", &scheduler.before},
				Sample{"after", &scheduler.after},
				Sample{"delta", &scheduler.delta},
		};

		set_string("qsp.hpx.counter.source", scheduler_counter_source);
		set_string("qsp.hpx.counter.window", scheduler_counter_window);
		std::ranges::for_each(samples, [&](auto const& sample) {
			std::ranges::for_each(counters, [&](auto const& counter) {
				auto attribute = std::string{"qsp.hpx."};
				attribute.append(counter.name);
				attribute.push_back('.');
				attribute.append(sample.name);
				set_optional_counter(attribute, sample.totals->*(counter.value));
			});
		});
	}

	std::vector<ActiveChannel> channels;
	std::array<cali_id_t, 27> attributes;
	mutable std::shared_mutex lifecycle;
	std::atomic_bool active{true};
};

auto SchedulerTotals::available() const noexcept -> bool {
	return executed_threads && executed_thread_phases && stolen_from_pending &&
	       stolen_from_staged && stolen_to_pending && stolen_to_staged;
}

auto capture_scheduler_totals(bool scheduled) noexcept -> SchedulerTotals {
	if (!scheduled || hpx::get_runtime_ptr() == nullptr) {
		return {};
	}
	try {
#if defined(HPX_HAVE_THREAD_CUMULATIVE_COUNTS) && \
		defined(HPX_HAVE_THREAD_STEALING_COUNTS)
		auto& manager = hpx::threads::get_thread_manager();
		return SchedulerTotals{
				.executed_threads = manager.get_executed_threads(false),
				.executed_thread_phases = manager.get_executed_thread_phases(false),
				.stolen_from_pending = manager.get_num_stolen_from_pending(false),
				.stolen_from_staged = manager.get_num_stolen_from_staged(false),
				.stolen_to_pending = manager.get_num_stolen_to_pending(false),
				.stolen_to_staged = manager.get_num_stolen_to_staged(false),
		};
#else
		return {};
#endif
	} catch (...) {
		return {};
	}
}

auto close_scheduler_window(SchedulerTotals before, bool scheduled) noexcept
		-> SchedulerWindow {
	auto after = capture_scheduler_totals(scheduled);
	return SchedulerWindow{
			.before = before,
			.after = after,
			.delta =
					SchedulerTotals{
							.executed_threads =
									difference(before.executed_threads, after.executed_threads),
							.executed_thread_phases = difference(
									before.executed_thread_phases, after.executed_thread_phases),
							.stolen_from_pending = difference(before.stolen_from_pending,
							                                  after.stolen_from_pending),
							.stolen_from_staged = difference(before.stolen_from_staged,
							                                 after.stolen_from_staged),
							.stolen_to_pending =
									difference(before.stolen_to_pending, after.stolen_to_pending),
							.stolen_to_staged =
									difference(before.stolen_to_staged, after.stolen_to_staged),
					},
	};
}

auto ranked_output_path(std::filesystem::path output,
                        std::size_t rank,
                        std::size_t size)
		-> std::expected<std::filesystem::path, std::string> {
	try {
		if (output.empty()) {
			return std::unexpected("profile output path must not be empty");
		}
		if (size == 0 || rank >= size) {
			return std::unexpected("invalid MPI rank metadata for profile output");
		}
		if (size == 1) {
			return output;
		}
		auto const extension = output.extension();
		auto stem = output;
		stem.replace_extension();
		return std::filesystem::path{stem.string() + ".rank-" +
		                             std::to_string(rank) + "-of-" +
		                             std::to_string(size) + extension.string()};
	} catch (std::exception const& error) {
		return std::unexpected(std::string{"could not derive profile output: "} +
		                       error.what());
	} catch (...) {
		return std::unexpected("could not derive profile output");
	}
}

CaliperObserver::CaliperObserver(std::shared_ptr<State> state) noexcept
		: state_{std::move(state)} {}

auto CaliperObserver::operator()(graph::GraphEvent event) const noexcept
		-> void {
	if (!state_ || !state_->active.load(std::memory_order_relaxed)) {
		return;
	}
	if (event.kind == graph::GraphEventKind::task_skip) {
		return;
	}
	auto environment =
			utils::floating_point::NativeFloatingEnvironment::capture();
	if (!environment) {
		return;
	}
	try {
		auto const lifecycle = std::shared_lock{state_->lifecycle};
		if (!state_->active.load(std::memory_order_relaxed)) {
			static_cast<void>(restore_floating_environment(
					*environment, FloatingEnvironmentRestoreContext::observer));
			return;
		}
		auto const event_text = event_name(event.kind);
		auto const stage_text = stage_name(event.subject.stage);
		auto const semantic_text = semantic_name(event.semantic);
		auto const outcome_text = outcome_name(event.outcome);
		auto const peer_text = stage_name(event.peer.stage);
		auto const executor_text = executor_name(event.executor_kind);
		auto const scheduler_text = scheduler_name(event.scheduler_kind);
		auto const values = std::array{
				cali_make_variant_from_uint(schema_version),
				cali_make_variant(CALI_TYPE_STRING, event_text.data(),
				                  event_text.size()),
				cali_make_variant_from_uint(event.graph_id.value),
				cali_make_variant(CALI_TYPE_STRING, stage_text.data(),
				                  stage_text.size()),
				cali_make_variant_from_uint(event.subject.index),
				cali_make_variant(CALI_TYPE_STRING, semantic_text.data(),
				                  semantic_text.size()),
				cali_make_variant(CALI_TYPE_STRING, outcome_text.data(),
				                  outcome_text.size()),
				cali_make_variant_from_uint(event.correlation_id),
				cali_make_variant(CALI_TYPE_STRING, peer_text.data(), peer_text.size()),
				cali_make_variant_from_uint(event.peer.index),
				cali_make_variant_from_bool(event.has_peer),
				cali_make_variant_from_uint(event.edge_id),
				cali_make_variant_from_uint(event.root.domain),
				cali_make_variant_from_uint(event.root.instance),
				cali_make_variant_from_uint(event.root.attempt),
				cali_make_variant_from_uint(event.root.route),
				cali_make_variant_from_bool(event.root.catalog_attempt),
				cali_make_variant_from_uint(event.root.catalog_index),
				cali_make_variant_from_uint(event.root.retry_tier),
				cali_make_variant_from_uint(event.requested_workers),
				cali_make_variant_from_uint(event.effective_workers),
				cali_make_variant(CALI_TYPE_STRING, executor_text.data(),
				                  executor_text.size()),
				cali_make_variant(CALI_TYPE_STRING, scheduler_text.data(),
				                  scheduler_text.size()),
				cali_make_variant_from_uint(event.logical_work),
				cali_make_variant_from_bool(event.has_logical_work),
				cali_make_variant_from_uint(event.resource_bytes),
				cali_make_variant_from_bool(event.has_resource_bytes),
		};
		std::ranges::for_each(state_->channels, [&](auto const& channel) {
			cali_channel_push_snapshot(channel.id, CALI_SCOPE_THREAD,
			                           static_cast<int>(values.size()),
			                           state_->attributes.data(), values.data());
		});
	} catch (...) {
		// Profiling is observational and cannot alter the numerical result.
	}
	static_cast<void>(restore_floating_environment(
			*environment, FloatingEnvironmentRestoreContext::observer));
}

struct ProfileSession::Impl final {
	ProfileRequest request;
	std::filesystem::path output;
	std::string output_text;
	cali::ConfigManager manager;
	std::shared_ptr<CaliperObserver::State> observer_state;
	bool active{};

	~Impl() noexcept {
		auto environment =
				utils::floating_point::NativeFloatingEnvironment::capture();
		if (!environment && active) {
			std::terminate();
		}
		try {
			if (observer_state) {
				auto const lifecycle = std::unique_lock{observer_state->lifecycle};
				observer_state->active.store(false, std::memory_order_relaxed);
				if (active) {
					manager.stop();
					active = false;
				}
			} else if (active) {
				manager.stop();
				active = false;
			}
		} catch (...) {
		}
		if (environment) {
			static_cast<void>(restore_floating_environment(
					*environment, FloatingEnvironmentRestoreContext::cleanup));
		}
	}
};

ProfileSession::ProfileSession(std::unique_ptr<Impl> impl) noexcept
		: impl_{std::move(impl)} {}

ProfileSession::ProfileSession(ProfileSession&&) noexcept = default;
auto ProfileSession::operator=(ProfileSession&&) noexcept
		-> ProfileSession& = default;
ProfileSession::~ProfileSession() noexcept = default;

auto ProfileSession::start(ProfileRequest request)
		-> std::expected<ProfileSession, std::string> {
	auto environment =
			utils::floating_point::NativeFloatingEnvironment::capture();
	if (!environment) {
		return std::unexpected(
				"could not capture floating environment before starting Caliper");
	}
	auto result = [&]() -> std::expected<ProfileSession, std::string> {
		try {
			if (request.configuration.empty()) {
				return std::unexpected("Caliper configuration must not be empty");
			}
			if (request.effective_workers == 0) {
				return std::unexpected("effective QSP worker count must be positive");
			}
			auto ranked_default = ranked_output_path(request.output, request.mpi_rank,
			                                         request.mpi_size);
			if (!ranked_default) {
				return std::unexpected(std::move(ranked_default.error()));
			}

			auto probe_manager = cali::ConfigManager{};
			auto const probe_default = request.output.string();
			probe_manager.set_default_parameter("output", probe_default.c_str());
			probe_manager.set_default_parameter("aggregate_across_ranks", "false");
			if (!probe_manager.add(request.configuration.c_str()) ||
			    probe_manager.error()) {
				return std::unexpected("Caliper configuration error: " +
				                       probe_manager.error_msg());
			}
			auto unranked_output = configured_output(probe_manager, request.output);
			if (!unranked_output) {
				return std::unexpected(std::move(unranked_output.error()));
			}
			if (*unranked_output == std::filesystem::path{"stdout"} ||
			    *unranked_output == std::filesystem::path{"stderr"}) {
				return std::unexpected(
						"Caliper configuration does not select a filesystem artifact");
			}
			auto expected_output = ranked_output_path(
					*unranked_output, request.mpi_rank, request.mpi_size);
			if (!expected_output) {
				return std::unexpected(std::move(expected_output.error()));
			}
			auto ranked_configuration = rank_configuration_outputs(
					request.configuration, request.mpi_rank, request.mpi_size);
			if (!ranked_configuration) {
				return std::unexpected(std::move(ranked_configuration.error()));
			}

			auto impl = std::make_unique<Impl>();
			impl->request = std::move(request);
			auto const ranked_default_text = ranked_default->string();
			impl->manager.set_default_parameter("output",
			                                    ranked_default_text.c_str());
			impl->manager.set_default_parameter("aggregate_across_ranks", "false");
			if (!impl->manager.add(ranked_configuration->c_str()) ||
			    impl->manager.error()) {
				return std::unexpected("Caliper configuration error: " +
				                       impl->manager.error_msg());
			}
			auto resolved_output =
					configured_output(impl->manager, std::move(*ranked_default));
			if (!resolved_output) {
				return std::unexpected(std::move(resolved_output.error()));
			}
			if (resolved_output->lexically_normal() !=
			    expected_output->lexically_normal()) {
				return std::unexpected(
						"Caliper resolved output does not preserve MPI rank separation");
			}
			impl->output = std::move(*resolved_output);
			impl->output_text = impl->output.string();

			auto error = std::error_code{};
			if (auto const parent = impl->output.parent_path(); !parent.empty()) {
				std::filesystem::create_directories(parent, error);
				if (error) {
					return std::unexpected("could not create profile output directory: " +
					                       error.message());
				}
			}
			// Trusted local outputs have explicit replace-on-run semantics.
			auto probe = std::ofstream{
					impl->output, std::ios::binary | std::ios::out | std::ios::trunc};
			if (!probe) {
				return std::unexpected("could not open profile output for replacement");
			}
			probe.close();
			if (!probe) {
				return std::unexpected("could not prepare profile output");
			}

			impl->manager.start();
			impl->active = true;
			if (auto lifecycle_error =
			        manager_lifecycle_error(impl->manager, "start")) {
				return std::unexpected(std::move(*lifecycle_error));
			}
			auto channels = std::vector<cali::Channel>{};
			auto const controllers = impl->manager.get_all_channels();
			channels.reserve(controllers.size());
			std::ranges::for_each(controllers, [&channels](auto const& controller) {
				auto channel = controller->channel();
				if (channel) {
					channels.push_back(std::move(channel));
				}
			});
			if (channels.empty()) {
				return std::unexpected(
						"Caliper configuration did not create an active channel");
			}
			impl->observer_state =
					std::make_shared<CaliperObserver::State>(std::move(channels));
			auto const& metadata = *impl->observer_state;
			metadata.set_uint("qsp.profile.schema", schema_version);
			metadata.set_string("qsp.profile.configuration",
			                    impl->request.configuration);
			metadata.set_string("qsp.profile.output", impl->output_text);
			metadata.set_string("qsp.profile.build", impl->request.build_id);
			metadata.set_string("qsp.profile.run", impl->request.run_id);
			metadata.set_string("qsp.profile.case", impl->request.case_id);
			metadata.set_string("qsp.profile.scope", impl->request.scope);
			metadata.set_string("qsp.profile.backend", impl->request.backend);
			metadata.set_string("qsp.profile.attempt", impl->request.attempt);
			auto const requested_workers =
					impl->request.requested_workers
			        ? std::to_string(*impl->request.requested_workers)
			        : std::string{"auto"};
			metadata.set_string("qsp.profile.requested_workers", requested_workers);
			metadata.set_uint("qsp.profile.effective_workers",
			                  impl->request.effective_workers);
			metadata.set_uint("qsp.profile.mpi_rank", impl->request.mpi_rank);
			metadata.set_uint("qsp.profile.mpi_size", impl->request.mpi_size);
			metadata.set_string("qsp.profile.scheduler_policy",
			                    impl->request.scheduler_policy);
			metadata.set_string("qsp.profile.scheduler_pool",
			                    impl->request.scheduler_pool);
			metadata.set_string("qsp.profile.hpx_version", hpx_version());
			metadata.set_string("qsp.profile.caliper_version", CALIPER_VERSION);
			return ProfileSession{std::move(impl)};
		} catch (std::exception const& error) {
			return std::unexpected(std::string{"could not start Caliper: "} +
			                       error.what());
		} catch (...) {
			return std::unexpected("could not start Caliper");
		}
	}();
	if (!restore_floating_environment(
					*environment, FloatingEnvironmentRestoreContext::session)) {
		return std::unexpected(
				"could not restore floating environment after starting Caliper");
	}
	return result;
}

auto ProfileSession::observer() const noexcept -> CaliperObserver {
	return CaliperObserver{impl_ ? impl_->observer_state : nullptr};
}

auto ProfileSession::output_path() const noexcept
		-> std::filesystem::path const& {
	static auto const empty = std::filesystem::path{};
	return impl_ ? impl_->output : empty;
}

auto ProfileSession::finish(SchedulerWindow scheduler)
		-> std::expected<ProfileArtifact, std::string> {
	if (!impl_ || !impl_->active) {
		return std::unexpected("Caliper profile session is not active");
	}
	auto environment =
			utils::floating_point::NativeFloatingEnvironment::capture();
	if (!environment) {
		return std::unexpected(
				"could not capture floating environment before stopping Caliper");
	}
	auto result = [&]() -> std::expected<ProfileArtifact, std::string> {
		try {
			{
				auto const lifecycle =
						std::unique_lock{impl_->observer_state->lifecycle};
				impl_->observer_state->active.store(false, std::memory_order_relaxed);
				impl_->observer_state->set_scheduler_window(scheduler);
				impl_->manager.flush();
				auto flush_error = manager_lifecycle_error(impl_->manager, "flush");
				impl_->manager.stop();
				impl_->active = false;
				if (flush_error) {
					return std::unexpected(std::move(*flush_error));
				}
			}

			auto error = std::error_code{};
			auto const bytes = std::filesystem::file_size(impl_->output, error);
			if (error || bytes == 0) {
				return std::unexpected(
						"Caliper did not produce a non-empty profile artifact");
			}
			auto sha256 = detail::sha256_file(impl_->output);
			if (!sha256) {
				return std::unexpected(std::move(sha256.error()));
			}
			return ProfileArtifact{
					.path = impl_->output,
					.bytes = bytes,
					.sha256 = std::move(*sha256),
					.request = impl_->request,
					.scheduler = std::move(scheduler),
					.scheduler_counter_source = std::string{scheduler_counter_source},
					.scheduler_counter_window = std::string{scheduler_counter_window},
					.hpx_version = std::string{hpx_version()},
					.caliper_version = CALIPER_VERSION,
			};
		} catch (std::exception const& error) {
			return std::unexpected(std::string{"could not flush Caliper profile: "} +
			                       error.what());
		} catch (...) {
			return std::unexpected("could not flush Caliper profile");
		}
	}();
	if (!restore_floating_environment(
					*environment, FloatingEnvironmentRestoreContext::session)) {
		return std::unexpected(
				"could not restore floating environment after stopping Caliper");
	}
	return result;
}

}  // namespace qsvt::cli_driver::profiling
