//
// Created by Erich Essmann on 15/10/2025.
//
// h5_loader.cpp
#include "h5_loader.hpp"
#include <algorithm>
#include <compare>
#include <ranges>

namespace utils::loader::hdf5 {

// ─────────────────────────────────────────────────────────────────────────────
// Small helpers (header‑only; no exceptions leak)
// ─────────────────────────────────────────────────────────────────────────────

bool link_exists(h5pp::File& file, std::string_view path) {
	try {
		return file.linkExists(std::string(path));
	} catch (...) {
		return false;
	}
}

ReadResult<std::pair<Eigen::Index, Eigen::Index>> read_shape(
		h5pp::File& file,
		std::string_view obj) {
	using I64 = std::int64_t;
	// Accept vector<int64> or array<int64,2>; same interface as your previous
	// code. :contentReference[oaicite:3]{index=3}
	if (auto v = read_attr<std::vector<I64>>(file, obj, "shape");
	    v && v->size() == 2) {
		return std::pair<Eigen::Index, Eigen::Index>{
				static_cast<Eigen::Index>((*v)[0]), static_cast<Eigen::Index>((*v)[1])};
	}
	if (auto a = read_attr<std::array<I64, 2>>(file, obj, "shape"); a) {
		return std::pair<Eigen::Index, Eigen::Index>{
				static_cast<Eigen::Index>((*a)[0]), static_cast<Eigen::Index>((*a)[1])};
	}
	return std::unexpected(Error{H5SparseError::MissingShape});
}

// Parse attribute like "float64" / "complex128" (+ tolerant aliases:
// "f8","c16", etc.)
ScalarKind parse_scalar_kind(std::string_view s) {
	auto has = [&](std::string_view needle) {
		return s.find(needle) != std::string_view::npos;
	};
	if (has("complex128") || has("c16"))
		return ScalarKind::complex128;
	if (has("complex64") || has("c8"))
		return ScalarKind::complex64;
	if (has("float32") || has("real32") || has("f4"))
		return ScalarKind::real32;
	// default for "float64"/"real64"/"f8"/"64"
	return ScalarKind::real64;
}

// Try int32, fall back to int64, return as Eigen::Index
ReadResult<std::vector<Eigen::Index>> read_index_vector_auto(
		h5pp::File& file,
		std::string_view path) {
	if (auto v64 = read_ds_vec<std::int64_t>(file, path); v64) {
		std::vector<Eigen::Index> out;
		out.reserve(v64->size());
		for (auto x : *v64)
			out.push_back(static_cast<Eigen::Index>(x));
		return out;
	}
	if (auto v32 = read_ds_vec<std::int32_t>(file, path); v32) {
		std::vector<Eigen::Index> out;
		out.reserve(v32->size());
		for (auto x : *v32)
			out.push_back(static_cast<Eigen::Index>(x));
		return out;
	}
	return std::unexpected(Error{H5SparseError::H5ReadFailed});
}

bool looks_sparse(h5pp::File& f) {
	// Mirrors your previous detection of /matrix/{data,indices,indptr}.
	// :contentReference[oaicite:4]{index=4}
	return link_exists(f, "/matrix/data") && link_exists(f, "/matrix/indices") &&
	       link_exists(f, "/matrix/indptr");
}
bool looks_dense(h5pp::File& f) {
	return link_exists(f, "/matrix/dense");
}
// ─────────────────────────────────────────────────────────────────────────────
// Public entry point: read a matrix (dense or sparse) and return MatrixFormat
// ─────────────────────────────────────────────────────────────────────────────
auto read_h5_matrix(std::filesystem::path const& fpath,
                    std::optional<SciPyFormat> force_format)
		-> ReadResult<MatrixFormat> {
	using namespace std::string_literals;

	if (!std::filesystem::exists(fpath)) {
		return std::unexpected(Error{IoError::FileNotFound});
	}

	h5pp::File file;
	try {
		file = h5pp::File(fpath.string(), h5pp::FileAccess::READONLY);
	} catch (std::exception const& e) {
		spdlog::error("HDF5 open failed: {} ({})", fpath.string(), e.what());
		return std::unexpected(Error{IoError::OpenFailed});
	} catch (...) {
		spdlog::error("HDF5 open failed: {} (unknown)", fpath.string());
		return std::unexpected(Error{IoError::OpenFailed});
	}

	if (!link_exists(file, "/matrix")) {
		return std::unexpected(Error{H5SparseError::MissingMatrixGroup});
	}

	// Dense vs sparse detection
	auto const fmtAttr =
			read_attr_or<std::string>(file, "/matrix", "format", std::string{});
	bool const sparseLikely =
			(fmtAttr == "csr" || fmtAttr == "csc") || looks_sparse(file);
	bool const denseLikely = (fmtAttr == "dense") || looks_dense(file);

	if ((!sparseLikely && !denseLikely) || (sparseLikely && denseLikely)) {
		spdlog::error(
				"HDF5 format detection failed: format='{}' sparseLikely={} "
		    "denseLikely={}",
				fmtAttr, sparseLikely, denseLikely);
		return std::unexpected(Error{H5SparseError::DetectFormatFailed});
	}

	// shape
	auto shapeRes = read_shape(file, "/matrix");
	if (!shapeRes)
		return std::unexpected(shapeRes.error());
	auto const [m, n] = *shapeRes;

	// dtype (default float64, like your previous loader).
	auto const dtypeAttr = read_attr_or<std::string>(file, "/matrix", "dtype",
	                                                 std::string{"float64"});
	ScalarKind const kind = parse_scalar_kind(dtypeAttr);

	// Dispatch by kind and density
	if (denseLikely) {
		switch (kind) {
			case ScalarKind::real32:
				return read_dense_impl<float>(file, m, n);
			case ScalarKind::real64:
				return read_dense_impl<double>(file, m, n);
			case ScalarKind::complex64:
				return read_dense_impl<std::complex<float>>(file, m, n);
			case ScalarKind::complex128:
				return read_dense_impl<std::complex<double>>(file, m, n);
		}
		return std::unexpected(Error{H5SparseError::DtypeUnsupported});
	} else {
		switch (kind) {
			case ScalarKind::real32:
				return read_sparse_impl<float>(file, m, n, force_format);
			case ScalarKind::real64:
				return read_sparse_impl<double>(file, m, n, force_format);
			case ScalarKind::complex64:
				return read_sparse_impl<std::complex<float>>(file, m, n, force_format);
			case ScalarKind::complex128:
				return read_sparse_impl<std::complex<double>>(file, m, n, force_format);
		}
		return std::unexpected(Error{H5SparseError::DtypeUnsupported});
	}
}

}  // namespace utils::loader::hdf5
