module;

#include <algorithm>
#include <cstdint>
#include <expected>
#include <optional>
#include <ranges>
#include <string>
#include <vector>

#include <h5pp/h5pp.h>
#include <spdlog/spdlog.h>

module io.state_vector;

namespace utils::io::state_vector {
namespace {

constexpr std::string_view kDatasetPath = "/state/vector";
constexpr std::string_view kLengthAttr = "length";
constexpr std::string_view kDtypeAttr = "dtype";

enum class StoredDtype : std::uint8_t { Real64, Complex128 };

auto to_lower(std::string_view input) -> std::string {
	std::string lowered(input);
	std::ranges::transform(lowered, lowered.begin(), [](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	});
	return lowered;
}

auto parse_dtype(std::string_view dtype) -> std::optional<StoredDtype> {
	auto lowered = to_lower(dtype);
	if (lowered == "complex128" || lowered == "c16") {
		return StoredDtype::Complex128;
	}
	if (lowered == "real64" || lowered == "float64" || lowered == "f8") {
		return StoredDtype::Real64;
	}
	return std::nullopt;
}

auto read_length(h5pp::File const& file)
		-> std::expected<std::int64_t, StateIoError> {
	try {
		return file.readAttribute<std::int64_t>(kDatasetPath, kLengthAttr);
	} catch (std::exception const& e) {
		spdlog::error("readAttribute('{}','{}') failed: {}", kDatasetPath,
		              kLengthAttr, e.what());
		return std::unexpected(StateIoError::MissingLengthAttribute);
	} catch (...) {
		spdlog::error("readAttribute('{}','{}') failed: unknown error",
		              kDatasetPath, kLengthAttr);
		return std::unexpected(StateIoError::MissingLengthAttribute);
	}
}

auto read_dtype(h5pp::File const& file)
		-> std::expected<StoredDtype, StateIoError> {
	try {
		auto const raw = file.readAttribute<std::string>(kDatasetPath, kDtypeAttr);
		if (auto parsed = parse_dtype(raw).or_else([&]() -> std::optional<StoredDtype> {
			    spdlog::error("dtype attribute '{}' unsupported", raw);
			    return std::nullopt;
		    });
		    parsed) {
			return *parsed;
		}
		return std::unexpected(StateIoError::DtypeUnsupported);
	} catch (std::exception const& e) {
		spdlog::error("readAttribute('{}','{}') failed: {}", kDatasetPath,
		              kDtypeAttr, e.what());
		return std::unexpected(StateIoError::MissingDtypeAttribute);
	} catch (...) {
		spdlog::error("readAttribute('{}','{}') failed: unknown error",
		              kDatasetPath, kDtypeAttr);
		return std::unexpected(StateIoError::MissingDtypeAttribute);
	}
}

auto read_dimensions(h5pp::File const& file)
		-> std::expected<Eigen::Index, StateIoError> {
	try {
		auto dims = file.getDatasetDimensions(kDatasetPath);
		if (dims.size() != 1) {
			spdlog::error("state vector dataset must be 1-D, got {}", dims.size());
			return std::unexpected(StateIoError::LengthMismatch);
		}
		return static_cast<Eigen::Index>(dims.front());
	} catch (std::exception const& e) {
		spdlog::error("getDatasetDimensions('{}') failed: {}", kDatasetPath,
		              e.what());
		return std::unexpected(StateIoError::ReadFailed);
	} catch (...) {
		spdlog::error("getDatasetDimensions('{}') failed: unknown error",
		              kDatasetPath);
		return std::unexpected(StateIoError::ReadFailed);
	}
}

}  // namespace

auto read_state_vector(std::filesystem::path const& fpath)
		-> std::expected<Eigen::VectorXcd, StateIoError> {
	if (!std::filesystem::exists(fpath)) {
		spdlog::error("state vector file '{}' not found", fpath.string());
		return std::unexpected(StateIoError::FileNotFound);
	}

	h5pp::File file;
	try {
		file = h5pp::File(fpath.string(), h5pp::FileAccess::READONLY);
	} catch (std::exception const& e) {
		spdlog::error("failed to open '{}' for reading: {}", fpath.string(),
		              e.what());
		return std::unexpected(StateIoError::OpenFailed);
	} catch (...) {
		spdlog::error("failed to open '{}' for reading: unknown error",
		              fpath.string());
		return std::unexpected(StateIoError::OpenFailed);
	}

	if (!file.linkExists(std::string{kDatasetPath})) {
		spdlog::error("dataset '{}' missing in '{}'", kDatasetPath, fpath.string());
		return std::unexpected(StateIoError::DatasetMissing);
	}

	auto const dimensions = read_dimensions(file);
	if (!dimensions) {
		return std::unexpected(dimensions.error());
	}

	auto const length_attr = read_length(file);
	if (!length_attr) {
		return std::unexpected(length_attr.error());
	}

	auto const dtype = read_dtype(file);
	if (!dtype) {
		return std::unexpected(dtype.error());
	}

	auto const declared = static_cast<Eigen::Index>(*length_attr);
	if (declared < 0 || declared != *dimensions) {
		spdlog::error("length attribute mismatch: declared={} actual={}", declared,
		              *dimensions);
		return std::unexpected(StateIoError::LengthMismatch);
	}

	try {
		switch (*dtype) {
			case StoredDtype::Complex128: {
				auto data =
						file.readDataset<Eigen::VectorXcd>(std::string{kDatasetPath});
				if (data.size() != *dimensions) {
					spdlog::error("dataset size mismatch: expected {} got {}",
					              *dimensions, data.size());
					return std::unexpected(StateIoError::LengthMismatch);
				}
				return data;
			}
			case StoredDtype::Real64: {
				auto const data =
						file.readDataset<Eigen::VectorXd>(std::string{kDatasetPath});
				if (data.size() != *dimensions) {
					spdlog::error("dataset size mismatch: expected {} got {}",
					              *dimensions, data.size());
					return std::unexpected(StateIoError::LengthMismatch);
				}
				Eigen::VectorXcd converted(data.size());
				converted.real() = data;
				converted.imag().setZero();
				return converted;
			}
		}
	} catch (std::exception const& e) {
		spdlog::error("readDataset('{}') failed: {}", kDatasetPath, e.what());
		return std::unexpected(StateIoError::ReadFailed);
	} catch (...) {
		spdlog::error("readDataset('{}') failed: unknown error", kDatasetPath);
		return std::unexpected(StateIoError::ReadFailed);
	}

	return std::unexpected(StateIoError::DtypeUnsupported);
}

auto write_state_vector(std::filesystem::path const& fpath,
                        Eigen::VectorXcd const& amplitudes)
		-> std::expected<void, StateIoError> {
	h5pp::File file;
	try {
		file = h5pp::File(fpath.string(), h5pp::FileAccess::REPLACE);
	} catch (std::exception const& e) {
		spdlog::error("failed to open '{}' for writing: {}", fpath.string(),
		              e.what());
		return std::unexpected(StateIoError::OpenFailed);
	} catch (...) {
		spdlog::error("failed to open '{}' for writing: unknown error",
		              fpath.string());
		return std::unexpected(StateIoError::OpenFailed);
	}

	auto const length_attr = static_cast<long long>(amplitudes.size());

	try {
		file.writeDataset(amplitudes, std::string{kDatasetPath});
		file.writeAttribute(length_attr, std::string{kDatasetPath},
		                    std::string{kLengthAttr});
		file.writeAttribute(std::string{"complex128"}, std::string{kDatasetPath},
		                    std::string{kDtypeAttr});
	} catch (std::exception const& e) {
		spdlog::error("failed to write state vector '{}': {}", fpath.string(),
		              e.what());
		return std::unexpected(StateIoError::WriteFailed);
	} catch (...) {
		spdlog::error("failed to write state vector '{}': unknown error",
		              fpath.string());
		return std::unexpected(StateIoError::WriteFailed);
	}

	return {};
}

}  // namespace utils::io::state_vector
