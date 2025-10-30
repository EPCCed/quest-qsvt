module;

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string_view>

#include <Eigen/Dense>

#include <fmt/format.h>

export module io.state_vector;

export namespace utils::io::state_vector {

enum class StateIoError : std::uint8_t {
	FileNotFound,
	OpenFailed,
	DatasetMissing,
	MissingLengthAttribute,
	MissingDtypeAttribute,
	LengthMismatch,
	DtypeUnsupported,
	ReadFailed,
	WriteFailed
};

[[nodiscard]] auto read_state_vector(std::filesystem::path const& fpath)
		-> std::expected<Eigen::VectorXcd, StateIoError>;

[[nodiscard]] auto write_state_vector(std::filesystem::path const& fpath,
                                      Eigen::VectorXcd const& amplitudes)
		-> std::expected<void, StateIoError>;

[[nodiscard]] constexpr auto to_string(StateIoError err) -> std::string_view {
	using enum StateIoError;
	switch (err) {
		case FileNotFound:
			return "file not found";
		case OpenFailed:
			return "open failed";
		case DatasetMissing:
			return "dataset '/state/vector' missing";
		case MissingLengthAttribute:
			return "length attribute missing";
		case MissingDtypeAttribute:
			return "dtype attribute missing";
		case LengthMismatch:
			return "length metadata mismatch";
		case DtypeUnsupported:
			return "dtype unsupported";
		case ReadFailed:
			return "read failed";
		case WriteFailed:
			return "write failed";
	}
	return "state io error";
}

}  // namespace utils::io::state_vector

export template <>
struct fmt::formatter<utils::io::state_vector::StateIoError>
		: fmt::formatter<std::string_view> {
	auto format(utils::io::state_vector::StateIoError v,
	            fmt::format_context& ctx) const {
		return fmt::formatter<std::string_view>::format(
				utils::io::state_vector::to_string(v), ctx);
	}
};
