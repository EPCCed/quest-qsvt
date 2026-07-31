#include "block_encoding_io.hpp"

#include <bit>
#include <cmath>
#include <string>

#include <h5pp/h5pp.h>
#include <spdlog/spdlog.h>

namespace utils::io::block_encoding {
namespace {

constexpr std::string_view kGroup = "/block_encoding";
constexpr std::string_view kUDataset = "/block_encoding/U";
constexpr std::string_view kPiLDataset = "/block_encoding/PiL";
constexpr std::string_view kPiRDataset = "/block_encoding/PiR";
constexpr std::string_view kAlphaAttr = "alpha";
constexpr std::string_view kOriginalRowsAttr = "original_rows";
constexpr std::string_view kOriginalColsAttr = "original_cols";
constexpr std::string_view kPaddedRowsAttr = "padded_rows";
constexpr std::string_view kPaddedColsAttr = "padded_cols";

[[nodiscard]] auto read_attr_i64(h5pp::File const& file, std::string_view attr)
		-> std::expected<std::int64_t, BlockEncodingIoError> {
	try {
		return file.readAttribute<std::int64_t>(std::string{kGroup},
		                                        std::string{attr});
	} catch (std::exception const& e) {
		spdlog::error("readAttribute('{}','{}') failed: {}", kGroup, attr,
		              e.what());
		return std::unexpected(BlockEncodingIoError::MetadataMissing);
	} catch (...) {
		spdlog::error("readAttribute('{}','{}') failed: unknown error", kGroup,
		              attr);
		return std::unexpected(BlockEncodingIoError::MetadataMissing);
	}
}

[[nodiscard]] auto read_attr_double(h5pp::File const& file,
                                    std::string_view attr)
		-> std::expected<double, BlockEncodingIoError> {
	try {
		return file.readAttribute<double>(std::string{kGroup}, std::string{attr});
	} catch (std::exception const& e) {
		spdlog::error("readAttribute('{}','{}') failed: {}", kGroup, attr,
		              e.what());
		return std::unexpected(BlockEncodingIoError::MetadataMissing);
	} catch (...) {
		spdlog::error("readAttribute('{}','{}') failed: unknown error", kGroup,
		              attr);
		return std::unexpected(BlockEncodingIoError::MetadataMissing);
	}
}

[[nodiscard]] auto validate_shapes(StoredBlockEncoding const& encoding)
		-> std::expected<void, BlockEncodingIoError> {
	if (encoding.original_rows <= 0 || encoding.original_cols <= 0 ||
	    encoding.padded_rows <= 0 || encoding.padded_cols <= 0 ||
	    !std::isfinite(encoding.alpha) || encoding.alpha <= 0.0) {
		return std::unexpected(BlockEncodingIoError::InvalidMetadata);
	}
	if (encoding.padded_rows < encoding.original_rows ||
	    encoding.padded_cols < encoding.original_cols) {
		return std::unexpected(BlockEncodingIoError::InvalidMetadata);
	}
	if (encoding.U.rows() != encoding.U.cols()) {
		return std::unexpected(BlockEncodingIoError::ShapeMismatch);
	}
	auto const canonical_dim = encoding.padded_rows + encoding.padded_cols;
	if (encoding.U.rows() < canonical_dim ||
	    !std::has_single_bit(static_cast<std::uint64_t>(encoding.U.rows()))) {
		return std::unexpected(BlockEncodingIoError::ShapeMismatch);
	}
	if (encoding.PiL.rows() != encoding.U.rows() ||
	    encoding.PiR.rows() != encoding.U.rows() ||
	    encoding.PiL.cols() != encoding.padded_rows ||
	    encoding.PiR.cols() != encoding.padded_cols) {
		return std::unexpected(BlockEncodingIoError::ShapeMismatch);
	}
	return {};
}

}  // namespace

auto read_block_encoding(std::filesystem::path const& fpath)
		-> std::expected<StoredBlockEncoding, BlockEncodingIoError> {
	if (!std::filesystem::exists(fpath)) {
		spdlog::error("block-encoding file '{}' not found", fpath.string());
		return std::unexpected(BlockEncodingIoError::FileNotFound);
	}

	h5pp::File file;
	try {
		file = h5pp::File(fpath.string(), h5pp::FileAccess::READONLY);
	} catch (std::exception const& e) {
		spdlog::error("failed to open '{}' for reading: {}", fpath.string(),
		              e.what());
		return std::unexpected(BlockEncodingIoError::OpenFailed);
	} catch (...) {
		spdlog::error("failed to open '{}' for reading: unknown error",
		              fpath.string());
		return std::unexpected(BlockEncodingIoError::OpenFailed);
	}

	if (!file.linkExists(std::string{kGroup})) {
		spdlog::error("group '{}' missing in '{}'", kGroup, fpath.string());
		return std::unexpected(BlockEncodingIoError::GroupMissing);
	}
	if (!file.linkExists(std::string{kUDataset}) ||
	    !file.linkExists(std::string{kPiLDataset}) ||
	    !file.linkExists(std::string{kPiRDataset})) {
		spdlog::error("block-encoding datasets missing in '{}'", fpath.string());
		return std::unexpected(BlockEncodingIoError::DatasetMissing);
	}

	StoredBlockEncoding encoding{};
	auto alpha = read_attr_double(file, kAlphaAttr);
	auto original_rows = read_attr_i64(file, kOriginalRowsAttr);
	auto original_cols = read_attr_i64(file, kOriginalColsAttr);
	auto padded_rows = read_attr_i64(file, kPaddedRowsAttr);
	auto padded_cols = read_attr_i64(file, kPaddedColsAttr);
	if (!alpha || !original_rows || !original_cols || !padded_rows ||
	    !padded_cols) {
		return std::unexpected(BlockEncodingIoError::MetadataMissing);
	}

	try {
		encoding.U = file.readDataset<Eigen::MatrixXcd>(std::string{kUDataset});
		encoding.PiL = file.readDataset<Eigen::MatrixXcd>(std::string{kPiLDataset});
		encoding.PiR = file.readDataset<Eigen::MatrixXcd>(std::string{kPiRDataset});
	} catch (std::exception const& e) {
		spdlog::error("failed to read block-encoding datasets from '{}': {}",
		              fpath.string(), e.what());
		return std::unexpected(BlockEncodingIoError::ReadFailed);
	} catch (...) {
		spdlog::error(
				"failed to read block-encoding datasets from '{}': unknown error",
				fpath.string());
		return std::unexpected(BlockEncodingIoError::ReadFailed);
	}

	encoding.alpha = *alpha;
	encoding.original_rows = *original_rows;
	encoding.original_cols = *original_cols;
	encoding.padded_rows = *padded_rows;
	encoding.padded_cols = *padded_cols;

	auto valid = validate_shapes(encoding);
	if (!valid) {
		spdlog::error("stored block encoding '{}' is inconsistent: {}",
		              fpath.string(), to_string(valid.error()));
		return std::unexpected(valid.error());
	}

	return encoding;
}

auto write_block_encoding(std::filesystem::path const& fpath,
                          StoredBlockEncoding const& encoding)
		-> std::expected<void, BlockEncodingIoError> {
	auto valid = validate_shapes(encoding);
	if (!valid) {
		return std::unexpected(valid.error());
	}

	h5pp::File file;
	try {
		file = h5pp::File(fpath.string(), h5pp::FileAccess::REPLACE);
	} catch (std::exception const& e) {
		spdlog::error("failed to open '{}' for writing: {}", fpath.string(),
		              e.what());
		return std::unexpected(BlockEncodingIoError::OpenFailed);
	} catch (...) {
		spdlog::error("failed to open '{}' for writing: unknown error",
		              fpath.string());
		return std::unexpected(BlockEncodingIoError::OpenFailed);
	}

	try {
		file.writeDataset(encoding.U, std::string{kUDataset});
		file.writeDataset(encoding.PiL, std::string{kPiLDataset});
		file.writeDataset(encoding.PiR, std::string{kPiRDataset});
		file.writeAttribute(encoding.alpha, std::string{kGroup},
		                    std::string{kAlphaAttr});
		file.writeAttribute(encoding.original_rows, std::string{kGroup},
		                    std::string{kOriginalRowsAttr});
		file.writeAttribute(encoding.original_cols, std::string{kGroup},
		                    std::string{kOriginalColsAttr});
		file.writeAttribute(encoding.padded_rows, std::string{kGroup},
		                    std::string{kPaddedRowsAttr});
		file.writeAttribute(encoding.padded_cols, std::string{kGroup},
		                    std::string{kPaddedColsAttr});
	} catch (std::exception const& e) {
		spdlog::error("failed to write block encoding '{}': {}", fpath.string(),
		              e.what());
		return std::unexpected(BlockEncodingIoError::WriteFailed);
	} catch (...) {
		spdlog::error("failed to write block encoding '{}': unknown error",
		              fpath.string());
		return std::unexpected(BlockEncodingIoError::WriteFailed);
	}

	return {};
}

}  // namespace utils::io::block_encoding
