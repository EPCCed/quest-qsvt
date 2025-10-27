//
// Created by Erich Essmann on 15/10/2025.
//

module;

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <Eigen/Dense>
#include <Eigen/Sparse>

#include <fmt/format.h>
#include <fmt/std.h>
#include <spdlog/spdlog.h>

#include <range/v3/algorithm/copy.hpp>
#include <range/v3/algorithm/minmax_element.hpp>
#include <range/v3/view/for_each.hpp>
#include <range/v3/view/iota.hpp>
#include <range/v3/view/transform.hpp>

#include <h5pp/h5pp.h>
<<<<<<<< HEAD:src/io/matrix_reader/include/h5_reader.hpp
#include "reader_common.hpp"
========
>>>>>>>> 8f8851f (WIP IO Module):src/io/matrix_reader/include/h5_loader.ixx

export module io.matrix.h5;
import  io.matrix.common;

export namespace utils::reader::hdf5 {

// ─────────────────────────────────────────────────────────────────────────────
// Small helpers (header‑only; no exceptions leak)
// ─────────────────────────────────────────────────────────────────────────────

auto link_exists(h5pp::File const& file, std::string_view path) -> bool;

template <class T>
auto read_attr(h5pp::File const& file, std::string_view obj, std::string_view name)
		-> ReadResult<T> {
	try {
		return file.readAttribute<T>(obj, name);
	} catch (std::exception const& e) {
		spdlog::error("HDF5 readAttribute('{}','{}') failed: {}", obj, name,
		              e.what());
		return std::unexpected(Error{H5SparseError::H5ReadFailed});
	} catch (...) {
		spdlog::error("HDF5 readAttribute('{}','{}') failed: unknown error", obj,
		              name);
		return std::unexpected(Error{H5SparseError::H5ReadFailed});
	}
}
template <class T>
auto read_attr_or(h5pp::File const file,
                  std::string_view obj,
                  std::string_view name,
                  T const& fallback) -> T {
	if (auto v = read_attr<T>(file, obj, name); v) {
		return *v;
	}
	return fallback;
}

template <typename T>
auto read_vec(h5pp::File const& file, std::string_view path)
		-> ReadResult<Eigen::VectorX<T>> {
	try {
		return file.readDataset<Eigen::VectorX<T>>(path);
	} catch (std::exception const& e) {
		spdlog::error("HDF5 readDataset('{}') failed: {}", path, e.what());
		return std::unexpected(Error{H5SparseError::H5ReadFailed});
	} catch (...) {
		spdlog::error("HDF5 readDataset('{}') failed: unknown error", path);
		return std::unexpected(Error{H5SparseError::H5ReadFailed});
	}
}

template <typename T>
auto read_mat(h5pp::File const& file, std::string_view path) -> ReadResult<Eigen::MatrixX<T>> {
	try {
		return file.readDataset<Eigen::MatrixX<T>>(path);
	} catch (std::exception const& e) {
		spdlog::error("HDF5 readDataset('{}') failed: {}", path, e.what());
		return std::unexpected(Error{H5SparseError::H5ReadFailed});
	} catch (...) {
		spdlog::error("HDF5 readDataset('{}') failed: unknown error", path);
		return std::unexpected(Error{H5SparseError::H5ReadFailed});
	}
}


auto read_shape(h5pp::File const& file, std::string_view obj)
		-> ReadResult<std::pair<Eigen::Index, Eigen::Index>>;

// Parse attribute like "float64" / "complex128" (+ tolerant aliases:
// "f8","c16", etc.)
auto parse_scalar_kind(std::string_view s) -> ScalarKind;

// Try int32, fall back to int64, return as Eigen::Index
auto read_index_vector(h5pp::File const& file, std::string_view path) -> ReadResult<Eigen::VectorXi>;
auto looks_sparse(h5pp::File const& f) -> bool;
auto looks_dense(h5pp::File const& f) -> bool;

// ─────────────────────────────────────────────────────────────────────────────
// Dense path (templated on Scalar); result is placed into MatrixFormat variant
// ─────────────────────────────────────────────────────────────────────────────
template <readable Scalar>
auto read_dense_impl(h5pp::File const& file, Eigen::Index m, Eigen::Index n)
		-> ReadResult<MatrixFormat> {

	auto mat_res = read_mat<Scalar>(file, "/matrix/dense");
	if (!mat_res) {
		return std::unexpected(mat_res.error());
	}
	if (mat_res->rows() != m || mat_res->cols() != n) {
		spdlog::error("dense size mismatch: got {}x{}, expected {}x{}",
										mat_res->cols(), mat_res->rows(), m, n);
		return std::unexpected(Error{H5SparseError::ShapeMismatch});
	}

	Eigen::Matrix<Scalar, Eigen::Dynamic, Eigen::Dynamic> M =
			*mat_res;  // copy into default (ColMajor)

	if constexpr (std::is_same_v<Scalar, float>) {
		Eigen::MatrixXf result = std::move(M);
		return MatrixFormat{std::move(result)};
	}
	if constexpr (std::is_same_v<Scalar, double>) {
		Eigen::MatrixXd result = std::move(M);
		return MatrixFormat{std::move(result)};
	}
	if constexpr (std::is_same_v<Scalar, std::complex<float>>) {
		Eigen::MatrixXcf result = std::move(M);
		return MatrixFormat{std::move(result)};
	}
	if constexpr (std::is_same_v<Scalar, std::complex<double>>) {
		Eigen::MatrixXcd result = std::move(M);
		return MatrixFormat{std::move(result)};
	}

	return std::unexpected(Error{IoError::ReadFailure});
}

// ─────────────────────────────────────────────────────────────────────────────
// Sparse path (templated on Scalar, Storage=ColMajor by default); assembled via
// range‑v3 triplets and returned as MatrixFormat variant (sparse type)
// ─────────────────────────────────────────────────────────────────────────────
template <readable Scalar, int Storage = Eigen::ColMajor>
auto read_sparse_impl(h5pp::File& file,
                      Eigen::Index m,
                      Eigen::Index n,
                      std::optional<SciPyFormat> force_fmt)
		-> ReadResult<MatrixFormat> {
	// indices / indptr
	auto indicesRes = read_index_vector(file, "/matrix/indices");
	if (!indicesRes) {
		return std::unexpected(indicesRes.error());
	}
	auto indptrRes = read_index_vector(file, "/matrix/indptr");
	if (!indptrRes) {
		return std::unexpected(indptrRes.error());
	}
	Eigen::VectorXi indices = std::move(*indicesRes);
	Eigen::VectorXi indptr = std::move(*indptrRes);

	// Adjust 1-based indexing if requested
	auto const index_base =
			read_attr_or<std::int64_t>(file, "/matrix", "index_base", 0);
	if (index_base == 1) {
		indices.array() -= 1;
		indptr.array() -= 1;
	}

	// Read values
	Eigen::VectorX<Scalar> values;
	if constexpr (std::is_same_v<Scalar, std::complex<float>> ||
	              std::is_same_v<Scalar, std::complex<double>>) {
		auto valuesRes = read_vec<Scalar>(file, "/matrix/data");
		if (!valuesRes) {
			return std::unexpected(valuesRes.error());
		}
		values = std::move(*valuesRes);
	} else {
		auto valuesRes = read_vec<Scalar>(file, "/matrix/data");
		if (!valuesRes) {
			return std::unexpected(valuesRes.error());
		}
		values = std::move(*valuesRes);
	}

	auto const nnz = static_cast<Eigen::Index>(values.size());
	if (std::cmp_not_equal(indices.size(), nnz)) {
		return std::unexpected(Error{H5SparseError::CSRLengthMismatch});
	}

	auto const fmtAttr =
			read_attr_or<std::string>(file, "/matrix", "format", std::string{});
	SciPyFormat fmt = SciPyFormat::CSR;
	if (force_fmt) {
		fmt = *force_fmt;
	} else if (fmtAttr == "csr" || indptr.size() == m + 1) {
		fmt = SciPyFormat::CSR;
	} else if (fmtAttr == "csc" || indptr.size() == n + 1) {
		fmt = SciPyFormat::CSC;
	} else {
		return std::unexpected(Error{H5SparseError::DetectFormatFailed});
	}

	// Validate row/col pointer monotonicity and tail=nnz
	if (indptr.size() == 0) {
		return std::unexpected(Error{H5SparseError::CSRRowPtrInvalid});
	}
	for (Eigen::Index i = 1; i < indptr.size(); ++i) {
		if (indptr(i) < indptr(i - 1)) {
			return std::unexpected(Error{H5SparseError::CSRRowPtrInvalid});
		}
	}
	if (indptr(Eigen::indexing::last) != nnz) {
		return std::unexpected(Error{H5SparseError::CSRRowPtrInvalid});
	}

	// bounds for column/row indices
	if (nnz > 0) {
		auto [minIt, maxIt] = ranges::minmax_element(indices);
		Eigen::Index const maxAllowed =
				(fmt == SciPyFormat::CSR) ? (n - 1) : (m - 1);
		if (*minIt < 0 || *maxIt > maxAllowed) {
			return std::unexpected(Error{H5SparseError::CSRIndexOutOfBounds});
		}
	}

	using Triplet = Eigen::Triplet<Scalar>;
	std::vector<Triplet> triplets;
	triplets.reserve(static_cast<std::size_t>(nnz));

	bool const isCSR = (fmt == SciPyFormat::CSR);
	Eigen::Index const outer = isCSR ? m : n;

	for (Eigen::Index outerIdx = 0; outerIdx < outer; ++outerIdx) {
		Eigen::Index const start = indptr(outerIdx);
		Eigen::Index const stop = indptr(outerIdx + 1);
		for (Eigen::Index k = start; k < stop; ++k) {
			Eigen::Index const r =
					isCSR ? outerIdx : indices(k);
			Eigen::Index const c =
					isCSR ? indices(k) : outerIdx;
			triplets.emplace_back(static_cast<int>(r), static_cast<int>(c),
			                      values(k));
		}
	}

	Eigen::SparseMatrix<Scalar, Storage> M(m, n);
	M.setFromTriplets(triplets.begin(), triplets.end());
	M.makeCompressed();

	if constexpr (std::is_same_v<Scalar, float>) {
		Eigen::SparseMatrix<float> result = std::move(M);
		return MatrixFormat{std::move(result)};
	}
	if constexpr (std::is_same_v<Scalar, double>) {
		Eigen::SparseMatrix<double> result = std::move(M);
		return MatrixFormat{std::move(result)};
	}
	if constexpr (std::is_same_v<Scalar, std::complex<float>>) {
		Eigen::SparseMatrix<std::complex<float>> result = std::move(M);
		return MatrixFormat{std::move(result)};
	}
	if constexpr (std::is_same_v<Scalar, std::complex<double>>) {
		Eigen::SparseMatrix<std::complex<double>> result = std::move(M);
		return MatrixFormat{std::move(result)};
	}

	return std::unexpected(Error{IoError::ReadFailure});
}

// ─────────────────────────────────────────────────────────────────────────────
// Public entry point: read a matrix (dense or sparse) and return MatrixFormat
// ─────────────────────────────────────────────────────────────────────────────
auto read_h5_matrix(std::filesystem::path const& fpath,
                    std::optional<SciPyFormat> force_format = std::nullopt)
		-> ReadResult<MatrixFormat>;

}  // namespace utils::loader::hdf5
