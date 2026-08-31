#pragma once

#include "gqsvt_controls.hpp"
#include "io_manager.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <Eigen/Dense>

namespace qsvt::driver {

enum class InitialStatePreset : std::uint8_t { Zero, Plus, Random };
enum class PostselectionMode : std::uint8_t { Auto, None, Odd, Even };
enum class WorkflowMode : std::uint8_t { Solve, Embedded };
enum class QSVTMethod : std::uint8_t { Generalized, Classic };

/** Plain build/run configuration for one optional QSP Caliper session. */
struct QspProfileConfig final {
	std::string configuration;
	std::filesystem::path output;
	auto operator==(QspProfileConfig const&) const -> bool = default;
};

struct CliConfig {
	std::optional<std::filesystem::path> matrix_path;
	std::optional<std::filesystem::path> embedded_operator_file;
	std::optional<std::filesystem::path> qsp_input_path;
	bool verbose = false;
	bool quiet = false;
	WorkflowMode workflow = WorkflowMode::Solve;
	QSVTMethod method = QSVTMethod::Generalized;
	std::optional<std::filesystem::path> rhs_state_file;
	std::optional<std::filesystem::path> state_file;
	std::optional<std::filesystem::path> data_state_file;
	std::optional<InitialStatePreset> preset_state;
	std::optional<std::filesystem::path> state_output;
	std::optional<std::filesystem::path> solution_output;
	PostselectionMode postselection = PostselectionMode::Auto;
	qsvt_tools::GQSVTStrategy generalized_strategy =
			qsvt_tools::GQSVTStrategy::Auto;
	double transform_scale = 1.0;
	bool has_transform_scale = false;
	double inverse_max_error = 0.01;
	bool has_inverse_max_error = false;
	// Programmatic callers remain sequenced unless they explicitly request auto.
	// The qsvt_bin command-line default supplies std::nullopt for auto selection.
	std::optional<std::size_t> qsp_workers{std::size_t{1}};
	std::optional<QspProfileConfig> qsp_profile;
};

[[nodiscard]] auto parse_init_state(std::string_view name)
		-> std::optional<InitialStatePreset>;
[[nodiscard]] auto init_state_label(InitialStatePreset preset)
		-> std::string_view;
[[nodiscard]] auto parse_postselection(std::string_view name)
		-> std::optional<PostselectionMode>;
[[nodiscard]] auto postselection_label(PostselectionMode mode)
		-> std::string_view;
[[nodiscard]] auto parse_method(std::string_view name)
		-> std::optional<QSVTMethod>;
[[nodiscard]] auto method_label(QSVTMethod method) -> std::string_view;
[[nodiscard]] auto parse_generalized_strategy(std::string_view name)
		-> std::optional<qsvt_tools::GQSVTStrategy>;
[[nodiscard]] auto generalized_strategy_label(
		qsvt_tools::GQSVTStrategy strategy) -> std::string_view;

[[nodiscard]] auto run_simulation(CliConfig const& config) -> int;

namespace detail {
using MatrixVariant = utils::reader::MatrixFormat;

[[nodiscard]] auto convert_to_dense(MatrixVariant const& variant)
		-> Eigen::MatrixXcd;
[[nodiscard]] auto compute_required_qubits(
		Eigen::MatrixXcd const& matrix,
		QSVTMethod method = QSVTMethod::Generalized)
		-> std::expected<int, std::string>;
}  // namespace detail

}  // namespace qsvt::driver
