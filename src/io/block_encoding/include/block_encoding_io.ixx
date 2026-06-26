module;
#include <expected>
#include <filesystem>
#include <string_view>

#include <Eigen/Dense>
#include <fmt/format.h>

export module io.block_encoding;

export namespace utils::io::block_encoding {

struct StoredBlockEncoding {
	Eigen::MatrixXcd U;
	Eigen::MatrixXcd PiL;
	Eigen::MatrixXcd PiR;
	double alpha = 0.0;
	std::int64_t original_rows = 0;
	std::int64_t original_cols = 0;
	std::int64_t padded_rows = 0;
	std::int64_t padded_cols = 0;
};

enum class BlockEncodingIoError : std::uint8_t {
	FileNotFound,
	OpenFailed,
	GroupMissing,
	DatasetMissing,
	MetadataMissing,
	InvalidMetadata,
	ShapeMismatch,
	ReadFailed,
	WriteFailed,
};

[[nodiscard]] auto read_block_encoding(std::filesystem::path const& fpath)
		-> std::expected<StoredBlockEncoding, BlockEncodingIoError>;

[[nodiscard]] auto write_block_encoding(std::filesystem::path const& fpath,
                                        StoredBlockEncoding const& encoding)
		-> std::expected<void, BlockEncodingIoError>;

[[nodiscard]] constexpr auto to_string(BlockEncodingIoError err)
		-> std::string_view {
	using enum BlockEncodingIoError;
	switch (err) {
		case FileNotFound:
			return "file not found";
		case OpenFailed:
			return "open failed";
		case GroupMissing:
			return "group '/block_encoding' missing";
		case DatasetMissing:
			return "required block-encoding dataset missing";
		case MetadataMissing:
			return "block-encoding metadata missing";
		case InvalidMetadata:
			return "block-encoding metadata invalid";
		case ShapeMismatch:
			return "block-encoding shapes inconsistent";
		case ReadFailed:
			return "read failed";
		case WriteFailed:
			return "write failed";
	}
	return "block encoding io error";
}

}  // namespace utils::io::block_encoding

export {
template <>
struct fmt::formatter<utils::io::block_encoding::BlockEncodingIoError>
		: fmt::formatter<std::string_view> {
	auto format(utils::io::block_encoding::BlockEncodingIoError v,
	            fmt::format_context& ctx) const {
		return fmt::formatter<std::string_view>::format(
				utils::io::block_encoding::to_string(v), ctx);
	}
};}
