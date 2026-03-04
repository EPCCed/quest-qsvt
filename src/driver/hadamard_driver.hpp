#pragma once

#include "cli_driver_types.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

namespace qsvt::hadamard_driver {

enum class Mode : std::uint8_t { Standard, MatVec, QsvtInverse };
using PostselectionMode = qsvt::cli_driver::PostselectionMode;

struct CliConfig {
	Mode mode = Mode::Standard;
	std::filesystem::path psi_state_path;
	std::filesystem::path phi_state_path;
	std::optional<std::filesystem::path> matrix_path;
	std::optional<std::filesystem::path> qsp_input_path;
	PostselectionMode postselection = PostselectionMode::Auto;
	double scale_c = 1.0;
	bool has_scale_c = false;
	std::optional<double> solution_norm;
	bool compute_modulus_pass = true;
	bool allow_precomputed_fallback = false;
	std::optional<std::filesystem::path> output_json_path;
	bool verbose = false;
	bool quiet = false;
};

[[nodiscard]] auto parse_mode(std::string_view name) -> std::optional<Mode>;
[[nodiscard]] auto mode_label(Mode mode) -> std::string_view;

[[nodiscard]] auto parse_postselection(std::string_view name)
		-> std::optional<PostselectionMode>;
[[nodiscard]] auto postselection_label(PostselectionMode mode)
		-> std::string_view;

[[nodiscard]] auto run(CliConfig const& config) -> int;

}  // namespace qsvt::hadamard_driver
