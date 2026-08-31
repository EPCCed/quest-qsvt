#pragma once

#include "cli_driver_types.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace qsvt_tools {
struct TransformBuildError;
namespace hadamard {
struct HadamardError;
}
}  // namespace qsvt_tools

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
	double inverse_max_error = 0.01;
	bool has_inverse_max_error = false;
	std::optional<std::filesystem::path> output_json_path;
	bool verbose = false;
	bool quiet = false;
	// Programmatic callers remain sequenced unless they explicitly request auto.
	// The hadamard_bin command-line default supplies std::nullopt for auto.
	std::optional<std::size_t> qsp_workers{std::size_t{1}};
};

[[nodiscard]] auto mode_label(Mode mode) -> std::string_view;

[[nodiscard]] auto parse_postselection(std::string_view name)
		-> std::optional<PostselectionMode>;
[[nodiscard]] auto postselection_label(PostselectionMode mode)
		-> std::string_view;

namespace detail {
[[nodiscard]] auto format_transform_build_error(
		qsvt_tools::TransformBuildError const&) -> std::string;
[[nodiscard]] auto format_hadamard_error(
		qsvt_tools::hadamard::HadamardError const&) -> std::string;
}  // namespace detail

[[nodiscard]] auto run(CliConfig const& config) -> int;

}  // namespace qsvt::hadamard_driver
