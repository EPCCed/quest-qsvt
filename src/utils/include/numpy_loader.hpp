//
// Created by Erich Essmann on 14/10/2025.
//
#pragma once
#include "config/eigen.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string_view>
#include <tuple>

#include <fmt/format.h>
#include <h5pp/h5pp.h>
#include <Eigen/Sparse>

namespace utils::numpy {

enum class NumpyReadError : uint8_t {
	FileNotFound,
	OpenFailed,
	MissingMatrixGroup,
	DetectFormatFailed,
	MissingShape,
	DtypeUnsupported,
	H5ReadFailed,
	CSRRowPtrInvalid,
	CSRLengthMismatch,
	CSRIndexOutOfBounds,
	ShapeMismatch
};

struct Error {
	NumpyReadError code;
	std::string context;
};

template <typename T>
using ReadResult = std::expected<T, Error>;

namespace details {

enum class ScalarKind : uint8_t { real64, complex128 };

auto scalar_from_attr(std::string_view s) -> ScalarKind;

auto link_exists(h5pp::File& file, std::string_view path) -> bool;

template <typename T>
auto read_attr(h5pp::File& file, std::string_view obj, std::string_view key)
		-> ReadResult<T> {
	try {
		if (!file.attributeExists(obj, key)) {
			return std::unexpected(
					Error{.code = NumpyReadError::H5ReadFailed,
			          .context = fmt::format("attribute {}/{} missing", obj, key)});
		}
		return file.readAttribute<T>(obj, key);
	} catch (std::exception const& e) {
		return std::unexpected(Error{
				.code = NumpyReadError::H5ReadFailed,
				.context = fmt::format("attribute {}/{}: {}", obj, key, e.what())});
	}
}

template <typename T>
auto read_attr_or(h5pp::File& file,
                  std::string_view obj,
                  std::string_view key,
                  T fallback) -> ReadResult<T> {
	try {
		if (!file.attributeExists(obj, key)) {
			return fallback;
		}
		return file.readAttribute<T>(obj, key);
	} catch (std::exception const& e) {
		// On failure, still fall back but include context
		spdlog::debug("attribute {}/{} read failed: {}", obj, key, e.what());
		return fallback;
	}
}

template <typename T>
auto read_ds(h5pp::File& file, std::string_view path) -> ReadResult<T> {
	try {
		if (!link_exists(file, path)) {
			return std::unexpected(
					Error{.code = NumpyReadError::H5ReadFailed,
			          .context = fmt::format("dataset {} missing", path)});
		}
		return file.readDataset<T>(std::string(path));
	} catch (std::exception const& e) {
		return std::unexpected(
				Error{.code = NumpyReadError::H5ReadFailed,
		          .context = fmt::format("dataset {}: {}", path, e.what())});
	}
}

auto read_shape(h5pp::File& file, std::string_view obj)
		-> ReadResult<std::pair<std::int64_t, std::int64_t>>;

auto looks_sparse(h5pp::File& file) -> bool;

auto looks_dense(h5pp::File& file) -> bool;
}  // namespace details

auto read_h5_matrix(std::filesystem::path& fpath)
		-> ReadResult<Eigen::SparseMatrix<double>>;

auto read_npz_matrix(std::filesystem::path const& fpath) -> ReadResult<Eigen::SparseMatrix<double>>;
}  // namespace utils::numpy


/**
 * @brief fmt formatter for NumpyReadError.
 */
template <>
struct fmt::formatter<utils::numpy::NumpyReadError> : formatter<string_view> {
	auto format(utils::numpy::NumpyReadError numpy_read_error,
	            format_context& ctx) const -> format_context::iterator;
};