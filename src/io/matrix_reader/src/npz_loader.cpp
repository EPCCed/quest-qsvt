// Created by Erich Essmann on 15/10/2025.
#include "npz_loader.hpp"
#include <utility>

namespace utils::loader::numpy {

// Detect if this archive has SciPy sparse arrays.
auto looks_sparse_npz(std::string const& zip) -> bool {
	try {
		// Cheap existence check by attempting to load required arrays.
		(void)cnpy::npz_load(zip, "data");
		(void)cnpy::npz_load(zip, "indices");
		(void)cnpy::npz_load(zip, "indptr");
		(void)cnpy::npz_load(zip, "shape");
		return true;
	} catch (...) {
		return false;
	}
}

// Detect if this archive likely stores a dense matrix.
auto looks_dense_npz(std::string const& zip, std::optional<std::string_view> chosen) -> bool {
	try {
		// Prefer a key named "dense".
		try {
			(void)cnpy::npz_load(zip, "dense");
			if (chosen) {
				*chosen = "dense";
				return true;
			}
		} catch (...) { /* fall through */
		}

		// Fallback: if there is exactly one non-sparse array, treat it as dense.
		auto dict = cnpy::npz_load(zip);
		// Keys in cnpy map are typically "name.npy". We'll ignore the sparse set.
		auto is_sparse_key = [](std::string const& k) {
			return k == "data.npy" || k == "indices.npy" || k == "indptr.npy" ||
			       k == "shape.npy" || k == "format.npy" || k == "dtype.npy";
		};
		std::vector<std::string> non_sparse;
		non_sparse.reserve(dict.size());
		for (auto const& kv : dict)
			if (!is_sparse_key(kv.first))
				non_sparse.push_back(kv.first);
		if (non_sparse.size() == 1) {
			if (chosen) {
				// strip ".npy" if present
				auto k = non_sparse.front();
				if (k.size() > 4 && k.ends_with(".npy"))
					k.erase(k.size() - 4);
				*chosen = k;
			}
			return true;
		}
		return false;
	} catch (...) {
		return false;
	}
}

// Optional dtype hint inside the archive ("dtype" string); parse to ScalarKind.
auto try_read_dtype_hint(std::string const& zip) -> std::optional<ScalarKind> {
	try {
		auto arr = cnpy::npz_load(zip, "dtype");
		// Treat as bytes -> build string
		auto bytes = arr.as_vec<char>();
		std::string s(bytes.begin(), bytes.end());
		auto has = [&](std::string_view needle) {
			return s.find(needle) != std::string::npos;
		};
		if (has("complex128") || has("c16"))
			return ScalarKind::complex128;
		if (has("complex64") || has("c8"))
			return ScalarKind::complex64;
		if (has("float32") || has("f4"))
			return ScalarKind::real32;
		if (has("float64") || has("f8"))
			return ScalarKind::real64;
	} catch (...) {
	}
	return std::nullopt;
}

auto read_shape(cnpy::NpyArray const& shapeArr)
		-> ReadResult<std::pair<Eigen::Index, Eigen::Index>> {
	try {
		if (shapeArr.shape.size() != 1) {
			return std::unexpected(Error{NpzSparseError::ShapeRankInvalid});
		}
		if (shapeArr.num_vals != 2) {
			return std::unexpected(Error{NpzSparseError::ShapeSizeInvalid});
		}
		if (shapeArr.word_size == 8) {
			auto v = shapeArr.as_vec<int64_t>();
			return std::pair{static_cast<Eigen::Index>(v[0]),
			                 static_cast<Eigen::Index>(v[1])};
		} else if (shapeArr.word_size == 4) {
			auto v = shapeArr.as_vec<int32_t>();
			return std::pair{static_cast<Eigen::Index>(v[0]),
			                 static_cast<Eigen::Index>(v[1])};
		} else {
			return std::unexpected(Error{NpzSparseError::ShapeWordSizeUnsupported});
		}
	} catch (std::exception const& e) {
		spdlog::error("read_shape: {}", e.what());
		return std::unexpected(Error{NpzSparseError::Unexpected});
	} catch (...) {
		spdlog::error("read_shape: unknown error");
		return std::unexpected(Error{NpzSparseError::Unexpected});
	}
}

auto read_npz_matrix(std::filesystem::path const& fpath,
                     std::optional<SciPyFormat> force_format,
                     std::optional<ScalarKind> force_kind)
		-> ReadResult<MatrixFormat> {
	std::string const zip = fpath.string();
	if (!std::filesystem::exists(fpath)) {
		return std::unexpected(Error{IoError::FileNotFound});
	}

	// Detect encoding style
	bool const isSparse = looks_sparse_npz(zip);
	std::string denseKey;
	bool const isDense = looks_dense_npz(zip, denseKey);

	if ((!isSparse && !isDense) || (isSparse && isDense)) {
		spdlog::error("NPZ format detection failed (sparse={}, dense={})", isSparse,
		              isDense);
		return std::unexpected(Error{NpzSparseError::Unexpected});
	}

	// ---- Dense path
	if (isDense) {
		cnpy::NpyArray arr;
		try {
			// denseKey is "dense" or the only non-sparse array (without .npy suffix).
			arr = cnpy::npz_load(zip, denseKey);
		} catch (std::exception const& e) {
			spdlog::error("npz_load('{}','{}') failed: {}", zip, denseKey, e.what());
			return std::unexpected(Error{IoError::OpenFailed});
		} catch (...) {
			spdlog::error("npz_load('{}','{}') failed: unknown error", zip, denseKey);
			return std::unexpected(Error{IoError::OpenFailed});
		}

		// Dtype: honor force_kind, else try "dtype" hint, else infer by word_size
		// (note: c64 vs f64 is ambiguous without a hint)
		auto const hinted = force_kind ? force_kind : try_read_dtype_hint(zip);
		auto const kind = hinted.value_or([&] {
			if (arr.word_size == sizeof(float))
				return ScalarKind::real32;
			if (arr.word_size == sizeof(double))
				return ScalarKind::real64;  // could also be complex64; use hint to
				                            // disambiguate
			if (arr.word_size == sizeof(std::complex<double>))
				return ScalarKind::complex128;
			if (arr.word_size == sizeof(std::complex<float>))
				return ScalarKind::complex64;  // rare case if cnpy retained c8 element
				                               // size
			return ScalarKind::real64;
		}());

		switch (kind) {
			case ScalarKind::real32:
				return dense_from_array<float>(arr, denseKey);
			case ScalarKind::real64:
				return dense_from_array<double>(arr, denseKey);
			case ScalarKind::complex64:
				return dense_from_array<std::complex<float>>(arr, denseKey);
			case ScalarKind::complex128:
				return dense_from_array<std::complex<double>>(arr, denseKey);
		}
		return std::unexpected(Error{NpzSparseError::DtypeMismatch});
	}

	// ---- Sparse path (SciPy save_npz layout)
	cnpy::NpyArray dataArr, indicesArr, indptrArr, shapeArr;
	try {
		dataArr = cnpy::npz_load(zip, "data");
		indicesArr = cnpy::npz_load(zip, "indices");
		indptrArr = cnpy::npz_load(zip, "indptr");
		shapeArr = cnpy::npz_load(zip, "shape");
	} catch (std::exception const& e) {
		spdlog::error("npz sparse load failed: {}", e.what());
		return std::unexpected(Error{IoError::ArchiveEntryMissing});
	} catch (...) {
		spdlog::error("npz sparse load failed: unknown error");
		return std::unexpected(Error{IoError::ArchiveEntryMissing});
	}

	// Dtype: honor force_kind, else try optional "dtype" entry, else infer using
	// word_size (caveat for c64 vs f64).
	auto const hinted = force_kind ? force_kind : try_read_dtype_hint(zip);
	// Heuristic: 16 -> c128, 8 -> f64 (ambiguous), 4 -> f32. Users can pass
	// force_kind to disambiguate complex64.
	auto const word_guess = [&] {
		if (dataArr.word_size == sizeof(std::complex<double>)) {
			return ScalarKind::complex128;
		}
		if (dataArr.word_size == sizeof(std::complex<float>)) {
			return ScalarKind::complex64;  // may equal sizeof(double) on some
			                               // impls—cnpy usually sets to 8 for c64
		}
		if (dataArr.word_size == sizeof(double)) {
			return ScalarKind::real64;
		}
		if (dataArr.word_size == sizeof(float)) {
			return ScalarKind::real32;
		}
		return ScalarKind::real64;
	}();
	auto const kind = hinted.value_or(word_guess);

	switch (kind) {
		case ScalarKind::real32: {
			return sparse_from_arrays<float>(dataArr, indicesArr, indptrArr, shapeArr,
			                                 force_format);
		}
		case ScalarKind::real64: {
			return sparse_from_arrays<double>(dataArr, indicesArr, indptrArr,
			                                  shapeArr, force_format);
		}
		case ScalarKind::complex64: {
			return sparse_from_arrays<std::complex<float>>(
					dataArr, indicesArr, indptrArr, shapeArr, force_format);
		}
		case ScalarKind::complex128: {
			return sparse_from_arrays<std::complex<double>>(
					dataArr, indicesArr, indptrArr, shapeArr, force_format);
		}
	}
	return std::unexpected(Error{NpzSparseError::DtypeMismatch});
}

}  // namespace utils::loader::numpy
