//
// Created by Erich Essmann on 15/10/2025.
//

// npz_loader.hpp
#pragma once

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <Eigen/Dense>
#include <Eigen/Sparse>

#include <fmt/format.h>
#include <spdlog/spdlog.h>

#include <range/v3/algorithm/copy.hpp>
#include <range/v3/algorithm/minmax_element.hpp>
#include <range/v3/view/for_each.hpp>
#include <range/v3/view/iota.hpp>
#include <range/v3/view/transform.hpp>

#include "cnpy.h"  // cnpy::npz_load, NpyArray::as_vec<T>(), NpyArray::shape/word_size/fortran_order  :contentReference[oaicite:4]{index=4}
#include "loader_common.hpp"

namespace utils::loader::numpy {

// Detect if this archive has SciPy sparse arrays.
auto looks_sparse_npz(std::string const& zip) -> bool;

// Detect if this archive likely stores a dense matrix.
auto looks_dense_npz(std::string const& zip, std::optional<std::string_view> chosen = std::nullopt) -> bool;

// Optional dtype hint inside the archive ("dtype" string); parse to ScalarKind.
auto try_read_dtype_hint(std::string const& zip) -> std::optional<ScalarKind>;

// Real/complex vector reader that widens/narrows across float/complex families.
template <class Scalar>
auto read_numeric_1d(cnpy::NpyArray const& arr, std::string_view name)
		-> ReadResult<std::vector<Scalar>> {
	try {
		// Real flavors
		if constexpr (std::is_same_v<Scalar, float> ||
		              std::is_same_v<Scalar, double>) {
			if (arr.word_size == sizeof(float)) {
				auto v = arr.as_vec<float>();
				return std::vector<Scalar>(v.begin(), v.end());
			}
			if (arr.word_size == sizeof(double)) {
				auto v = arr.as_vec<double>();
				return std::vector<Scalar>(v.begin(), v.end());
			}
			return std::unexpected(Error{NpzSparseError::DataWordSizeUnsupported});
		}
		// Complex flavors
		if constexpr (std::is_same_v<Scalar, std::complex<float>> ||
		              std::is_same_v<Scalar, std::complex<double>>) {
			if (arr.word_size == sizeof(std::complex<float>)) {
				auto v = arr.as_vec<std::complex<float>>();
				return std::vector<Scalar>(v.begin(), v.end());
			}
			if (arr.word_size == sizeof(std::complex<double>)) {
				auto v = arr.as_vec<std::complex<double>>();
				return std::vector<Scalar>(v.begin(), v.end());
			}
			return std::unexpected(Error{NpzSparseError::DataWordSizeUnsupported});
		}
		return std::unexpected(Error{NpzSparseError::Unexpected});
	} catch (std::exception const& e) {
		spdlog::error("npz numeric read '{}': {}", name, e.what());
		return std::unexpected(Error{NpzSparseError::Unexpected});
	} catch (...) {
		spdlog::error("npz numeric read '{}': unknown error", name);
		return std::unexpected(Error{NpzSparseError::Unexpected});
	}
}

template <class Index>
auto read_integral_1d(cnpy::NpyArray const& arr, std::string_view name)
		-> ReadResult<std::vector<Index>> {
	try {
		if (arr.word_size == 4) {
			auto v = arr.as_vec<int32_t>();
			return std::vector<Index>(v.begin(), v.end());
		}
		if (arr.word_size == 8) {
			auto v = arr.as_vec<int64_t>();
			return std::vector<Index>(v.begin(), v.end());
		}
		return std::unexpected(Error{NpzSparseError::IndexWordSizeUnsupported});
	} catch (std::exception const& e) {
		spdlog::error("npz index read '{}': {}", name, e.what());
		return std::unexpected(Error{NpzSparseError::Unexpected});
	} catch (...) {
		spdlog::error("npz index read '{}': unknown error", name);
		return std::unexpected(Error{NpzSparseError::Unexpected});
	}
}

// Dense path: produce MatrixFormat from one NpyArray
template <class Scalar>
auto dense_from_array(cnpy::NpyArray const& A, std::string_view key)
		-> ReadResult<MatrixFormat> {
	if (A.shape.size() == 0)
		return std::unexpected(Error{NpzSparseError::DataRankInvalid});
	Eigen::Index m = 0, n = 0;
	if (A.shape.size() == 2) {
		m = static_cast<Eigen::Index>(A.shape[0]);
		n = static_cast<Eigen::Index>(A.shape[1]);
	} else if (A.shape.size() == 1) {
		m = static_cast<Eigen::Index>(A.shape[0]);
		n = 1;
	} else {
		spdlog::error("npz dense '{}': rank {} unsupported", key, A.shape.size());
		return std::unexpected(Error{NpzSparseError::DataRankInvalid});
	}

	auto vals = read_numeric_1d<Scalar>(A, key);
	if (!vals)
		return std::unexpected(vals.error());
	if (static_cast<Eigen::Index>(vals->size()) != m * n) {
		spdlog::error("npz dense '{}': size {} != {}*{}", key, vals->size(), m, n);
		return std::unexpected(Error{NpzSparseError::SizeMismatch});
	}

	using RowM =
			Eigen::Matrix<Scalar, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;
	Eigen::Map<RowM const> rowM(vals->data(), m, n);
	Eigen::Matrix<Scalar, Eigen::Dynamic, Eigen::Dynamic> M = rowM;

	if constexpr (std::is_same_v<Scalar, float>)
		return MatrixFormat{std::move(reinterpret_cast<Eigen::MatrixXf&>(M))};
	if constexpr (std::is_same_v<Scalar, double>)
		return MatrixFormat{std::move(reinterpret_cast<Eigen::MatrixXd&>(M))};
	if constexpr (std::is_same_v<Scalar, std::complex<float>>)
		return MatrixFormat{std::move(reinterpret_cast<Eigen::MatrixXcf&>(M))};
	if constexpr (std::is_same_v<Scalar, std::complex<double>>)
		return MatrixFormat{std::move(reinterpret_cast<Eigen::MatrixXcd&>(M))};

	return std::unexpected(Error{NpzSparseError::CannotInferFormat});
}

// Sparse path: SciPy CSR/CSC arrays -> MatrixFormat (sparse)
template <class Scalar, int Storage = Eigen::ColMajor>
auto sparse_from_arrays(cnpy::NpyArray const& dataArr,
                        cnpy::NpyArray const& indicesArr,
                        cnpy::NpyArray const& indptrArr,
                        cnpy::NpyArray const& shapeArr,
                        std::optional<SciPyFormat> force_fmt)
		-> ReadResult<MatrixFormat> {
	using Index = Eigen::Index;

	// shape
	if (shapeArr.shape.size() != 1 || shapeArr.num_vals != 2)
		return std::unexpected(Error{NpzSparseError::ShapeSizeInvalid});
	Index rows = 0, cols = 0;
	if (shapeArr.word_size == 8) {
		auto v = shapeArr.as_vec<int64_t>();
		rows = static_cast<Index>(v[0]);
		cols = static_cast<Index>(v[1]);
	} else if (shapeArr.word_size == 4) {
		auto v = shapeArr.as_vec<int32_t>();
		rows = static_cast<Index>(v[0]);
		cols = static_cast<Index>(v[1]);
	} else
		return std::unexpected(Error{NpzSparseError::ShapeWordSizeUnsupported});

	// indices / indptr
	auto indicesRes = read_integral_1d<Index>(indicesArr, "indices");
	if (!indicesRes)
		return std::unexpected(indicesRes.error());
	auto indptrRes = read_integral_1d<Index>(indptrArr, "indptr");
	if (!indptrRes)
		return std::unexpected(indptrRes.error());
	auto indices = std::move(*indicesRes);
	auto indptr = std::move(*indptrRes);

	if (indptr.empty())
		return std::unexpected(Error{NpzSparseError::IndPtrEmpty});
	for (std::size_t i = 1; i < indptr.size(); ++i)
		if (indptr[i] < indptr[i - 1])
			return std::unexpected(Error{NpzSparseError::IndPtrNotMonotonic});

	// data
	auto valuesRes = read_numeric_1d<Scalar>(dataArr, "data");
	if (!valuesRes)
		return std::unexpected(valuesRes.error());
	auto const& values = *valuesRes;

	Index const nnz = static_cast<Index>(values.size());
	if (static_cast<Index>(indices.size()) != nnz)
		return std::unexpected(Error{NpzSparseError::SizeMismatch});
	if (indptr.back() != nnz)
		return std::unexpected(Error{NpzSparseError::IndPtrBackMismatch});

	// format detection
	SciPyFormat fmt = SciPyFormat::CSR;
	if (force_fmt)
		fmt = *force_fmt;
	else if (static_cast<Index>(indptr.size()) == rows + 1)
		fmt = SciPyFormat::CSR;
	else if (static_cast<Index>(indptr.size()) == cols + 1)
		fmt = SciPyFormat::CSC;
	else
		return std::unexpected(Error{NpzSparseError::CannotInferFormat});

	// bounds
	if (nnz > 0) {
		auto [minIt, maxIt] = ranges::minmax_element(indices);
		Index const maxAllowed =
				(fmt == SciPyFormat::CSR) ? (cols - 1) : (rows - 1);
		if (*minIt < 0 || *maxIt > maxAllowed)
			return std::unexpected(
					Error{NpzSparseError::IndPtrNotMonotonic});  // reuse closest error
	}

	// triplets
	using Triplet = Eigen::Triplet<Scalar>;
	std::vector<Triplet> triplets;
	triplets.reserve(static_cast<std::size_t>(nnz));
	bool const isCSR = (fmt == SciPyFormat::CSR);
	Index const outer = isCSR ? rows : cols;

	auto outer_range =
			ranges::views::iota(Index{0}, outer) |
			ranges::views::for_each([&](Index o) {
				Index const start = indptr[static_cast<std::size_t>(o)];
				Index const stop = indptr[static_cast<std::size_t>(o + 1)];
				return ranges::views::iota(start, stop) |
		           ranges::views::transform([&, o](Index k) {
								 Index const r =
										 isCSR ? o : indices[static_cast<std::size_t>(k)];
								 Index const c =
										 isCSR ? indices[static_cast<std::size_t>(k)] : o;
								 return Triplet{static_cast<int>(r), static_cast<int>(c), values[static_cast<std::size_t>(k)]};
							 });
			});
	ranges::copy(outer_range, std::back_inserter(triplets));

	Eigen::SparseMatrix<Scalar, Storage> M(rows, cols);
	M.setFromTriplets(triplets.begin(), triplets.end());
	M.makeCompressed();

	if constexpr (std::is_same_v<Scalar, float>)
		return MatrixFormat{
				std::move(reinterpret_cast<Eigen::SparseMatrix<float>&>(M))};
	if constexpr (std::is_same_v<Scalar, double>)
		return MatrixFormat{
				std::move(reinterpret_cast<Eigen::SparseMatrix<double>&>(M))};
	if constexpr (std::is_same_v<Scalar, std::complex<float>>)
		return MatrixFormat{std::move(
				reinterpret_cast<Eigen::SparseMatrix<std::complex<float>>&>(M))};
	if constexpr (std::is_same_v<Scalar, std::complex<double>>)
		return MatrixFormat{std::move(
				reinterpret_cast<Eigen::SparseMatrix<std::complex<double>>&>(M))};

	return std::unexpected(Error{IoError::ReadFailure});
}

// Public entry point (implemented in .cpp to match your h5 style)
ReadResult<MatrixFormat> read_npz_matrix(
		std::filesystem::path const& zip,
		std::optional<SciPyFormat> force_format = std::nullopt,
		std::optional<ScalarKind> force_kind = std::nullopt);

}  // namespace utils::loader::numpy
