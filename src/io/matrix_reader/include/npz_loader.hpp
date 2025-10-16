//
// Created by Erich Essmann on 15/10/2025.
//
// load_scipy_npz_to_eigen.hpp
#pragma once

#include <complex>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <fmt/format.h>
#include <spdlog/spdlog.h>

#include <Eigen/Sparse>

#include <range/v3/algorithm/adjacent_find.hpp>
#include <range/v3/algorithm/copy.hpp>
#include <range/v3/range/conversion.hpp>
#include <range/v3/view/for_each.hpp>
#include <range/v3/view/iota.hpp>
#include <range/v3/view/transform.hpp>

#include "cnpy.h"  // cnpy::npz_load, NpyArray::as_vec<T>(), etc.  (zlib required)

// ----------------------- interface & error model -----------------------
namespace sparse_io {

enum class ScipyFormat { CSR, CSC };

enum class LoadError {
	NpzLoadFailure,            // archive or entry missing/unreadable
	ShapeRankInvalid,          // 'shape' not 1-D
	ShapeSizeInvalid,          // 'shape' length != 2
	ShapeWordSizeUnsupported,  // 'shape' ints not 4/8 bytes
	IndicesRankInvalid,        // 'indices' not 1-D
	IndPtrRankInvalid,         // 'indptr' not 1-D
	DataRankInvalid,           // 'data' not 1-D
	IndexWordSizeUnsupported,  // 'indices'/'indptr' ints not 4/8
	DataWordSizeUnsupported,   // 'data' not 4/8/16 (complex128)
	IndPtrEmpty,               // 'indptr' empty
	IndPtrNotMonotonic,        // 'indptr' must be nondecreasing
	SizeMismatch,              // indices.size() != data.size()
	CannotInferFormat,         // indptr.size() not rows+1 nor cols+1
	IndPtrBackMismatch,        // indptr.back() != nnz
	Unexpected                 // any other failure
};

// Human-readable rendering for logging.
inline constexpr std::string_view to_string(LoadError e) {
	switch (e) {
		case LoadError::NpzLoadFailure:
			return "npz load failure";
		case LoadError::ShapeRankInvalid:
			return "shape is not 1-D";
		case LoadError::ShapeSizeInvalid:
			return "shape length not 2";
		case LoadError::ShapeWordSizeUnsupported:
			return "shape word size unsupported";
		case LoadError::IndicesRankInvalid:
			return "indices is not 1-D";
		case LoadError::IndPtrRankInvalid:
			return "indptr is not 1-D";
		case LoadError::DataRankInvalid:
			return "data is not 1-D";
		case LoadError::IndexWordSizeUnsupported:
			return "index word size unsupported";
		case LoadError::DataWordSizeUnsupported:
			return "data word size unsupported";
		case LoadError::IndPtrEmpty:
			return "indptr empty";
		case LoadError::IndPtrNotMonotonic:
			return "indptr not nondecreasing";
		case LoadError::SizeMismatch:
			return "indices/data size mismatch";
		case LoadError::CannotInferFormat:
			return "cannot infer CSR/CSC";
		case LoadError::IndPtrBackMismatch:
			return "indptr.back() != nnz";
		default:
			return "unexpected failure";
	}
}

}  // namespace sparse_io

template <>
struct fmt::formatter<sparse_io::LoadError> : fmt::formatter<std::string_view> {
	auto format(sparse_io::LoadError e, fmt::format_context& ctx) const {
		return fmt::formatter<std::string_view>::format(sparse_io::to_string(e),
		                                                ctx);
	}
};

namespace sparse_io {

// ----------------------- type utilities -----------------------
template <class T>
struct is_std_complex : std::false_type {};
template <class T>
struct is_std_complex<std::complex<T>> : std::true_type {};
template <class T>
inline constexpr bool is_std_complex_v = is_std_complex<T>::value;

template <class T>
using complex_base_t = typename T::value_type;

// ----------------------- small helpers -----------------------
template <class To, class From>
static std::vector<To> convert_vec(std::vector<From> const& src) {
	std::vector<To> out;
	out.reserve(src.size());
	for (auto const& v : src)
		out.push_back(static_cast<To>(v));
	return out;
}

template <class Int>
static std::expected<std::vector<Int>, LoadError> read_integral_1d(
		cnpy::NpyArray const& arr,
		std::string_view name) {
	try {
		if (arr.shape.size() != 1) {
			spdlog::error("{}: not 1-D", name);
			return std::unexpected(LoadError::IndicesRankInvalid);
		}
		if (arr.word_size == 4) {
			return convert_vec<Int>(arr.as_vec<int32_t>());
		} else if (arr.word_size == 8) {
			return convert_vec<Int>(arr.as_vec<int64_t>());
		} else {
			spdlog::error("{}: unsupported word_size {}", name, arr.word_size);
			return std::unexpected(LoadError::IndexWordSizeUnsupported);
		}
	} catch (std::exception const& e) {
		spdlog::error("reading {} failed: {}", name, e.what());
		return std::unexpected(LoadError::Unexpected);
	} catch (...) {
		spdlog::error("reading {} failed: unknown error", name);
		return std::unexpected(LoadError::Unexpected);
	}
}

// Real or complex numeric loader with widening/narrowing where sensible.
// For real: accepts float32/float64 → Scalar.
// For complex: accepts complex64/complex128 → Scalar.
template <class Scalar>
static std::expected<std::vector<Scalar>, LoadError> read_numeric_1d(
		cnpy::NpyArray const& arr,
		std::string_view name) {
	try {
		if (arr.shape.size() != 1) {
			spdlog::error("{}: not 1-D", name);
			return std::unexpected(LoadError::DataRankInvalid);
		}

		if constexpr (!is_std_complex_v<Scalar>) {
			// Real path
			if (arr.word_size == sizeof(float)) {
				return convert_vec<Scalar>(arr.as_vec<float>());
			} else if (arr.word_size == sizeof(double)) {
				return convert_vec<Scalar>(arr.as_vec<double>());
			} else {
				spdlog::error("{}: unsupported real word_size {}", name, arr.word_size);
				return std::unexpected(LoadError::DataWordSizeUnsupported);
			}
		} else {
			// Complex path
			if (arr.word_size == sizeof(std::complex<float>)) {
				return convert_vec<Scalar>(arr.as_vec<std::complex<float>>());
			} else if (arr.word_size == sizeof(std::complex<double>)) {
				return convert_vec<Scalar>(arr.as_vec<std::complex<double>>());
			} else {
				spdlog::error("{}: unsupported complex word_size {}", name,
				              arr.word_size);
				return std::unexpected(LoadError::DataWordSizeUnsupported);
			}
		}
	} catch (std::exception const& e) {
		spdlog::error("reading {} failed: {}", name, e.what());
		return std::unexpected(LoadError::Unexpected);
	} catch (...) {
		spdlog::error("reading {} failed: unknown error", name);
		return std::unexpected(LoadError::Unexpected);
	}
}

static std::expected<std::pair<Eigen::Index, Eigen::Index>, LoadError>
read_shape(cnpy::NpyArray const& shapeArr) {
	try {
		if (shapeArr.shape.size() != 1) {
			spdlog::error("shape: not 1-D");
			return std::unexpected(LoadError::ShapeRankInvalid);
		}
		if (shapeArr.num_vals != 2) {
			spdlog::error("shape: length {}, expected 2", shapeArr.num_vals);
			return std::unexpected(LoadError::ShapeSizeInvalid);
		}
		if (shapeArr.word_size == 8) {
			auto v = shapeArr.as_vec<int64_t>();
			return std::pair<Eigen::Index, Eigen::Index>{
					static_cast<Eigen::Index>(v[0]), static_cast<Eigen::Index>(v[1])};
		} else if (shapeArr.word_size == 4) {
			auto v = shapeArr.as_vec<int32_t>();
			return std::pair<Eigen::Index, Eigen::Index>{
					static_cast<Eigen::Index>(v[0]), static_cast<Eigen::Index>(v[1])};
		} else {
			spdlog::error("shape: unsupported word_size {}", shapeArr.word_size);
			return std::unexpected(LoadError::ShapeWordSizeUnsupported);
		}
	} catch (std::exception const& e) {
		spdlog::error("shape: {}", e.what());
		return std::unexpected(LoadError::Unexpected);
	} catch (...) {
		spdlog::error("shape: unknown error");
		return std::unexpected(LoadError::Unexpected);
	}
}

template <class Index>
static bool is_nondecreasing_and_valid(std::vector<Index> const& ptrs) {
	return ranges::adjacent_find(ptrs, std::greater<Index>()) == ptrs.end();
}

// ----------------------- main loader -----------------------
template <class Scalar = double, int Storage = Eigen::ColMajor>
std::expected<Eigen::SparseMatrix<Scalar, Storage>, LoadError>
load_scipy_sparse_npz(std::string_view path,
                      std::optional<ScipyFormat> assume_format = std::nullopt) {
	static_assert(
			std::is_same_v<Scalar, float> || std::is_same_v<Scalar, double> ||
					std::is_same_v<Scalar, std::complex<float>> ||
					std::is_same_v<Scalar, std::complex<double>>,
			"Scalar must be float, double, complex<float>, or complex<double>");

	using Index = Eigen::Index;

	try {
		cnpy::NpyArray dataArr, indicesArr, indptrArr, shapeArr;

		// Note: cnpy throws on I/O or missing entries — catch and translate to
		// LoadError.
		try {
			dataArr = cnpy::npz_load(std::string(path), "data");
			indicesArr = cnpy::npz_load(std::string(path), "indices");
			indptrArr = cnpy::npz_load(std::string(path), "indptr");
			shapeArr = cnpy::npz_load(std::string(path), "shape");
		} catch (std::exception const& e) {
			spdlog::error("npz_load('{}'): {}", path, e.what());
			return std::unexpected(LoadError::NpzLoadFailure);
		} catch (...) {
			spdlog::error("npz_load('{}'): unknown error", path);
			return std::unexpected(LoadError::NpzLoadFailure);
		}

		// Shape
		auto shapeRes = read_shape(shapeArr);
		if (!shapeRes)
			return std::unexpected(shapeRes.error());
		auto const [n_rows, n_cols] = *shapeRes;

		// Indices / indptr
		auto indicesRes = read_integral_1d<Index>(indicesArr, "indices");
		if (!indicesRes)
			return std::unexpected(indicesRes.error());
		auto indptrRes = read_integral_1d<Index>(indptrArr, "indptr");
		if (!indptrRes)
			return std::unexpected(indptrRes.error());

		auto indices = std::move(*indicesRes);
		auto indptr = std::move(*indptrRes);

		if (indptr.empty()) {
			spdlog::error("indptr is empty");
			return std::unexpected(LoadError::IndPtrEmpty);
		}
		if (!is_nondecreasing_and_valid(indptr)) {
			spdlog::error("indptr is not nondecreasing");
			return std::unexpected(LoadError::IndPtrNotMonotonic);
		}

		// Data (real or complex)
		auto dataRes = read_numeric_1d<Scalar>(dataArr, "data");
		if (!dataRes)
			return std::unexpected(dataRes.error());
		auto values = std::move(*dataRes);

		Index const nnz = static_cast<Index>(values.size());
		if (static_cast<Index>(indices.size()) != nnz) {
			spdlog::error("indices.size() ({}) != data.size() ({})", indices.size(),
			              values.size());
			return std::unexpected(LoadError::SizeMismatch);
		}

		// CSR vs CSC detection (can override)
		ScipyFormat fmt_detected;
		if (assume_format) {
			fmt_detected = *assume_format;
		} else if (static_cast<Index>(indptr.size()) == n_rows + 1) {
			fmt_detected = ScipyFormat::CSR;
		} else if (static_cast<Index>(indptr.size()) == n_cols + 1) {
			fmt_detected = ScipyFormat::CSC;
		} else {
			spdlog::error("Cannot infer format: indptr.size()={}, rows={}, cols={}",
			              indptr.size(), n_rows, n_cols);
			return std::unexpected(LoadError::CannotInferFormat);
		}

		if (indptr.back() != nnz) {
			spdlog::error("indptr.back() ({}) != nnz ({})", indptr.back(), nnz);
			return std::unexpected(LoadError::IndPtrBackMismatch);
		}

		// Build triplets in a range-y way
		using Triplet = Eigen::Triplet<Scalar>;
		std::vector<Triplet> triplets;
		triplets.reserve(static_cast<std::size_t>(nnz));

		bool const isCSR = (fmt_detected == ScipyFormat::CSR);
		Index const outer = isCSR ? n_rows : n_cols;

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
									 return Triplet{r, c, values[static_cast<std::size_t>(k)]};
								 });
				});

		ranges::copy(outer_range, std::back_inserter(triplets));

		Eigen::SparseMatrix<Scalar, Storage> M(n_rows, n_cols);
		M.setFromTriplets(triplets.begin(), triplets.end());
		M.makeCompressed();

		spdlog::info("Loaded {}x{} sparse (nnz={}, format={}) from '{}'", n_rows,
		             n_cols, nnz, isCSR ? "CSR" : "CSC", path);
		return M;

	} catch (std::exception const& e) {
		spdlog::error("load_scipy_sparse_npz('{}') unexpected exception: {}", path,
		              e.what());
		return std::unexpected(LoadError::Unexpected);
	} catch (...) {
		spdlog::error("load_scipy_sparse_npz('{}') unknown exception", path);
		return std::unexpected(LoadError::Unexpected);
	}
}

}  // namespace sparse_io
