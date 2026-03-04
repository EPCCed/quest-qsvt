#pragma once

#include "io_manager.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string_view>

#include <Eigen/Dense>

namespace qsvt::driver {

enum class InitialStatePreset : std::uint8_t { Zero, Plus, Random };
enum class PostselectionMode : std::uint8_t { Auto, None, Odd, Even };

struct CliConfig {
	std::filesystem::path matrix_path;
	std::filesystem::path qsp_input_path;
	bool verbose = false;
	bool quiet = false;
	std::optional<std::filesystem::path> state_file;
	std::optional<std::filesystem::path> data_state_file;
	std::optional<InitialStatePreset> preset_state;
	std::optional<std::filesystem::path> state_output;
	PostselectionMode postselection = PostselectionMode::Auto;
	bool allow_precomputed_fallback = false;
};

[[nodiscard]] auto parse_init_state(std::string_view name)
		-> std::optional<InitialStatePreset>;
[[nodiscard]] auto init_state_label(InitialStatePreset preset) -> std::string_view;
[[nodiscard]] auto parse_postselection(std::string_view name)
		-> std::optional<PostselectionMode>;
[[nodiscard]] auto postselection_label(PostselectionMode mode) -> std::string_view;

[[nodiscard]] auto run_simulation(CliConfig const& config) -> int;

namespace detail {
	using MatrixVariant = utils::reader::MatrixFormat;

	[[nodiscard]] auto convert_to_dense(MatrixVariant const& variant) -> Eigen::MatrixXcd;
	[[nodiscard]] auto compute_required_qubits(Eigen::MatrixXcd const& matrix)
			-> std::expected<int, std::string>;
}  // namespace detail

}  // namespace qsvt::driver
