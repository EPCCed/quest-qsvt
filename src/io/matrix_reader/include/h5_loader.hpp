//
// Created by Erich Essmann on 15/10/2025.
//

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

#include <h5pp/h5pp.h>

#include "loader_common.hpp"

namespace utils::loader::hdf5 {

// ─────────────────────────────────────────────────────────────────────────────
// Small helpers (header‑only; no exceptions leak)
// ─────────────────────────────────────────────────────────────────────────────

bool link_exists(h5pp::File& file, std::string_view path);

template <class T>
ReadResult<T> read_attr(h5pp::File& file,
                        std::string_view obj,
                        std::string_view name) {
	try {
		return file.readAttribute<T>(std::string(obj), std::string(name));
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
T read_attr_or(h5pp::File& file,
               std::string_view obj,
               std::string_view name,
               T const& fallback) {
	if (auto v = read_attr<T>(file, obj, name); v)
		return *v;
	return fallback;
}

template <class T>
ReadResult<std::vector<T>> read_ds_vec(h5pp::File& file,
                                       std::string_view path) {
	try {
		return file.readDataset<std::vector<T>>(std::string(path));
	} catch (std::exception const& e) {
		spdlog::error("HDF5 readDataset('{}') failed: {}", path, e.what());
		return std::unexpected(Error{H5SparseError::H5ReadFailed});
	} catch (...) {
		spdlog::error("HDF5 readDataset('{}') failed: unknown error", path);
		return std::unexpected(Error{H5SparseError::H5ReadFailed});
	}
}

ReadResult<std::pair<Eigen::Index, Eigen::Index>> read_shape(
		h5pp::File& file,
		std::string_view obj);

// Parse attribute like "float64" / "complex128" (+ tolerant aliases:
// "f8","c16", etc.)
ScalarKind parse_scalar_kind(std::string_view s);

// Try int32, fall back to int64, return as Eigen::Index
ReadResult<std::vector<Eigen::Index>> read_index_vector_auto(
		h5pp::File& file,
		std::string_view path);
bool looks_sparse(h5pp::File& f);
bool looks_dense(h5pp::File& f);

// ─────────────────────────────────────────────────────────────────────────────
// Dense path (templated on Scalar); result is placed into MatrixFormat variant
// ─────────────────────────────────────────────────────────────────────────────
template <readable Scalar>
auto read_dense_impl(h5pp::File& file, Eigen::Index m, Eigen::Index n)
		-> ReadResult<MatrixFormat> {
	std::vector<Scalar> flat_values;

	if constexpr (std::is_same_v<Scalar, std::complex<float>> ||
	              std::is_same_v<Scalar, std::complex<double>>) {
		using Real = typename Scalar::value_type;
		struct ComplexPair {
			Real r;
			Real i;
		};
		auto flat = read_ds_vec<ComplexPair>(file, "/matrix/dense");
		if (!flat)
			return std::unexpected(flat.error());
		if (static_cast<Eigen::Index>(flat->size()) != m * n) {
			spdlog::error("dense size mismatch: got {}, expected {}*{}={}",
			              flat->size(), m, n, m * n);
			return std::unexpected(Error{H5SparseError::ShapeMismatch});
		}
		flat_values.reserve(flat->size());
		for (auto const& z : *flat)
			flat_values.emplace_back(Scalar{z.r, z.i});
	} else {
		auto flat = read_ds_vec<Scalar>(file, "/matrix/dense");
		if (!flat)
			return std::unexpected(flat.error());
		if (static_cast<Eigen::Index>(flat->size()) != m * n) {
			spdlog::error("dense size mismatch: got {}, expected {}*{}={}",
			              flat->size(), m, n, m * n);
			return std::unexpected(Error{H5SparseError::ShapeMismatch});
		}
		flat_values = std::move(*flat);
	}

	using RowMat =
			Eigen::Matrix<Scalar, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;
	Eigen::Map<RowMat const> rowM(flat_values.data(), m, n);
	Eigen::Matrix<Scalar, Eigen::Dynamic, Eigen::Dynamic> M =
			rowM;  // copy into default (ColMajor)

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
	auto indicesRes = read_index_vector_auto(file, "/matrix/indices");
	if (!indicesRes)
		return std::unexpected(indicesRes.error());
	auto indptrRes = read_index_vector_auto(file, "/matrix/indptr");
	if (!indptrRes)
		return std::unexpected(indptrRes.error());
	auto indices = std::move(*indicesRes);
	auto indptr = std::move(*indptrRes);

	// Adjust 1-based indexing if requested
	auto const index_base =
			read_attr_or<std::int64_t>(file, "/matrix", "index_base", 0);
	if (index_base == 1) {
		for (auto& x : indices)
			--x;
		for (auto& x : indptr)
			--x;
	}

	// Read values
	std::vector<Scalar> values;
	if constexpr (std::is_same_v<Scalar, std::complex<float>> ||
	              std::is_same_v<Scalar, std::complex<double>>) {
		using Real = typename Scalar::value_type;
		struct ComplexPair {
			Real r;
			Real i;
		};
		auto valuesRes = read_ds_vec<ComplexPair>(file, "/matrix/data");
		if (!valuesRes)
			return std::unexpected(valuesRes.error());
		values.reserve(valuesRes->size());
		for (auto const& z : *valuesRes)
			values.emplace_back(Scalar{z.r, z.i});
	} else {
		auto valuesRes = read_ds_vec<Scalar>(file, "/matrix/data");
		if (!valuesRes)
			return std::unexpected(valuesRes.error());
		values = std::move(*valuesRes);
	}

	Eigen::Index const nnz = static_cast<Eigen::Index>(values.size());
	if (static_cast<Eigen::Index>(indices.size()) != nnz) {
		return std::unexpected(Error{H5SparseError::CSRLengthMismatch});
	}

	// Format detection: attribute → size heuristic. Mirrors your previous logic.
	// :contentReference[oaicite:5]{index=5}
	auto const fmtAttr =
			read_attr_or<std::string>(file, "/matrix", "format", std::string{});
	SciPyFormat fmt = SciPyFormat::CSR;
	if (force_fmt) {
		fmt = *force_fmt;
	} else if (fmtAttr == "csr") {
		fmt = SciPyFormat::CSR;
	} else if (fmtAttr == "csc") {
		fmt = SciPyFormat::CSC;
	} else if (static_cast<Eigen::Index>(indptr.size()) == m + 1) {
		fmt = SciPyFormat::CSR;
	} else if (static_cast<Eigen::Index>(indptr.size()) == n + 1) {
		fmt = SciPyFormat::CSC;
	} else {
		return std::unexpected(Error{H5SparseError::DetectFormatFailed});
	}

	// Validate row/col pointer monotonicity and tail=nnz
	if (indptr.empty())
		return std::unexpected(Error{H5SparseError::CSRRowPtrInvalid});
	for (std::size_t i = 1; i < indptr.size(); ++i)
		if (indptr[i] < indptr[i - 1])
			return std::unexpected(Error{H5SparseError::CSRRowPtrInvalid});
	if (indptr.back() != nnz)
		return std::unexpected(Error{H5SparseError::CSRRowPtrInvalid});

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
		Eigen::Index const start = indptr[static_cast<std::size_t>(outerIdx)];
		Eigen::Index const stop = indptr[static_cast<std::size_t>(outerIdx + 1)];
		for (Eigen::Index k = start; k < stop; ++k) {
			Eigen::Index const r =
					isCSR ? outerIdx : indices[static_cast<std::size_t>(k)];
			Eigen::Index const c =
					isCSR ? indices[static_cast<std::size_t>(k)] : outerIdx;
			triplets.emplace_back(static_cast<int>(r), static_cast<int>(c),
			                      values[static_cast<std::size_t>(k)]);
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
