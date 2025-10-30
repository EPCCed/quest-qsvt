module;

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string_view>

#include <Eigen/Dense>
export module qsvt.driver;
import io;

export namespace qsvt::driver {

enum class InitialStatePreset : std::uint8_t { Zero, Plus, Random };

struct CliConfig {
	std::filesystem::path matrix_path;
	std::filesystem::path qsp_input_path;
	bool verbose = false;
	bool quiet = false;
	std::optional<std::filesystem::path> state_file;
	std::optional<InitialStatePreset> preset_state;
	std::optional<std::filesystem::path> state_output;
};

[[nodiscard]] auto parse_init_state(std::string_view name)
		-> std::optional<InitialStatePreset>;
[[nodiscard]] auto init_state_label(InitialStatePreset preset) -> std::string_view;

[[nodiscard]] auto run_simulation(CliConfig const& config) -> int;

namespace detail {
	using MatrixVariant = utils::reader::MatrixFormat;

	[[nodiscard]] auto convert_to_dense(MatrixVariant const& variant) -> Eigen::MatrixXcd;
	[[nodiscard]] auto compute_required_qubits(Eigen::MatrixXcd const& matrix)
			-> std::expected<int, std::string>;
}  // namespace detail

}  // namespace qsvt::driver

