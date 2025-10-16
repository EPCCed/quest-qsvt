//
// Created by Erich Essmann on 15/10/2025.
//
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
#include <range/v3/view/for_each.hpp>
#include <range/v3/view/iota.hpp>
#include <range/v3/view/transform.hpp>

#include "cnpy.h"  // cnpy::npz_load, NpyArray, as_vec<T>()  :contentReference[oaicite:2]{index=2}
#include "loader_common.hpp"

namespace utils::loader::numpy {

template <class T>
struct is_std_complex : std::false_type {};
template <class T>
struct is_std_complex<std::complex<T>> : std::true_type {};
template <class T>
inline constexpr bool is_std_complex_v = is_std_complex<T>::value;

template <class To, class From>
static std::vector<To> convert_vec(std::vector<From> const& src) {
	std::vector<To> out;
	out.reserve(src.size());
	for (auto const& v : src)
		out.push_back(static_cast<To>(v));
	return out;
}

enum class Which1D : std::uint8_t { Indices, IndPtr, Data };

template <class Int>
static ReadResult<std::vector<Int>> read_integral_1d(cnpy::NpyArray const& arr,
                                                     Which1D which) {
	try {
		if (arr.shape.size() != 1) {
			return std::unexpected(Error{which == Which1D::IndPtr
			                                 ? NpzSparseError::IndPtrRankInvalid
			                                 : NpzSparseError::IndicesRankInvalid});
		}
		if (arr.word_size == 4) {
			return convert_vec<Int>(
					arr.as_vec<int32_t>());  //  :contentReference[oaicite:3]{index=3}
		} else if (arr.word_size == 8) {
			return convert_vec<Int>(arr.as_vec<int64_t>());
		} else {
			return std::unexpected(Error{NpzSparseError::IndexWordSizeUnsupported});
		}
	} catch (std::exception const& e) {
		spdlog::error("read_integral_1d: {}", e.what());
		return std::unexpected(Error{NpzSparseError::Unexpected});
	} catch (...) {
		spdlog::error("read_integral_1d: unknown error");
		return std::unexpected(Error{NpzSparseError::Unexpected});
	}
}

template <class Scalar>
static ReadResult<std::vector<Scalar>> read_numeric_1d(
		cnpy::NpyArray const& arr) {
	try {
		if (arr.shape.size() != 1) {
			return std::unexpected(Error{NpzSparseError::DataRankInvalid});
		}
		if constexpr (!is_std_complex_v<Scalar>) {
			if (arr.word_size == sizeof(float)) {
				return convert_vec<Scalar>(arr.as_vec<float>());
			} else if (arr.word_size == sizeof(double)) {
				return convert_vec<Scalar>(arr.as_vec<double>());
			} else {
				return std::unexpected(Error{NpzSparseError::DataWordSizeUnsupported});
			}
		} else {
			if (arr.word_size == sizeof(std::complex<float>)) {
				return convert_vec<Scalar>(arr.as_vec<std::complex<float>>());
			} else if (arr.word_size == sizeof(std::complex<double>)) {
				return convert_vec<Scalar>(arr.as_vec<std::complex<double>>());
			} else {
				return std::unexpected(Error{NpzSparseError::DataWordSizeUnsupported});
			}
		}
	} catch (std::exception const& e) {
		spdlog::error("read_numeric_1d: {}", e.what());
		return std::unexpected(Error{NpzSparseError::Unexpected});
	} catch (...) {
		spdlog::error("read_numeric_1d: unknown error");
		return std::unexpected(Error{NpzSparseError::Unexpected});
	}
}

static ReadResult<std::pair<Eigen::Index, Eigen::Index>> read_shape(
		cnpy::NpyArray const& shapeArr) {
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

template <class Index>
static bool is_nondecreasing_and_valid(std::vector<Index> const& ptrs) {
	return ranges::adjacent_find(ptrs, std::greater<Index>()) == ptrs.end();
}

// ---- main API ---------------------------------------------------------------

template <class Scalar = double, int Storage = Eigen::ColMajor>
ReadResult<Eigen::SparseMatrix<Scalar, Storage>> load_scipy_sparse_npz(
		std::filesystem::path const& path,
		std::optional<SciPyFormat> assume_format = std::nullopt) {
	static_assert(
			std::is_same_v<Scalar, float> || std::is_same_v<Scalar, double> ||
					std::is_same_v<Scalar, std::complex<float>> ||
					std::is_same_v<Scalar, std::complex<double>>,
			"Scalar must be float, double, complex<float>, or complex<double>");

	using Index = Eigen::Index;
	try {
		cnpy::NpyArray dataArr;
		cnpy::NpyArray indicesArr;
		cnpy::NpyArray indptrArr;
		cnpy::NpyArray shapeArr;

		// cnpy throws if file/entry is missing—translate to IoError::OpenFailed
		// here. We could refine to IoError::ArchiveEntryMissing if you want to
		// inspect exception text.
		try {
			dataArr = cnpy::npz_load(
					std::string(path), "data");
			indicesArr =
					cnpy::npz_load(std::string(path),
			                   "indices");
			indptrArr =
					cnpy::npz_load(std::string(path),
			                   "indptr");
			shapeArr =
					cnpy::npz_load(std::string(path),
			                   "shape");
		} catch (std::exception const& e) {
			spdlog::error("npz_load('{}') failed: {}", path, e.what());
			return std::unexpected(Error{IoError::OpenFailed});
		} catch (...) {
			spdlog::error("npz_load('{}') failed: unknown error", path);
			return std::unexpected(Error{IoError::OpenFailed});
		}

		auto shapeRes = read_shape(shapeArr);
		if (!shapeRes)
			return std::unexpected(shapeRes.error());
		auto const [n_rows, n_cols] = *shapeRes;

		auto indicesRes = read_integral_1d<Index>(indicesArr, Which1D::Indices);
		if (!indicesRes)
			return std::unexpected(indicesRes.error());
		auto indptrRes = read_integral_1d<Index>(indptrArr, Which1D::IndPtr);
		if (!indptrRes)
			return std::unexpected(indptrRes.error());

		auto indices = std::move(*indicesRes);
		auto indptr = std::move(*indptrRes);

		if (indptr.empty()) {
			return std::unexpected(Error{NpzSparseError::IndPtrEmpty});
		}
		if (!is_nondecreasing_and_valid(indptr)) {
			return std::unexpected(Error{NpzSparseError::IndPtrNotMonotonic});
		}

		auto dataRes = read_numeric_1d<Scalar>(dataArr);
		if (!dataRes)
			return std::unexpected(dataRes.error());
		auto values = std::move(*dataRes);

		Index const nnz = static_cast<Index>(values.size());
		if (static_cast<Index>(indices.size()) != nnz) {
			return std::unexpected(Error{NpzSparseError::SizeMismatch});
		}

		SciPyFormat fmt_detected;
		if (assume_format) {
			fmt_detected = *assume_format;
		} else if (static_cast<Index>(indptr.size()) == n_rows + 1) {
			fmt_detected = SciPyFormat::CSR;
		} else if (static_cast<Index>(indptr.size()) == n_cols + 1) {
			fmt_detected = SciPyFormat::CSC;
		} else {
			return std::unexpected(Error{NpzSparseError::CannotInferFormat});
		}

		if (indptr.back() != nnz) {
			return std::unexpected(Error{NpzSparseError::IndPtrBackMismatch});
		}

		// Triplets via range-v3
		using Triplet = Eigen::Triplet<Scalar>;
		std::vector<Triplet> triplets;
		triplets.reserve(static_cast<std::size_t>(nnz));

		bool const isCSR = (fmt_detected == SciPyFormat::CSR);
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
									 return Triplet{static_cast<int>(r), static_cast<int>(c), values[static_cast<std::size_t>(k)]};
								 });
				});

		ranges::copy(outer_range, std::back_inserter(triplets));

		Eigen::SparseMatrix<Scalar, Storage> M(n_rows, n_cols);
		M.setFromTriplets(triplets.begin(), triplets.end());
		M.makeCompressed();

		spdlog::info("npz sparse loaded: {}x{} nnz={} ({}) from '{}'", n_rows,
		             n_cols, nnz, (isCSR ? "CSR" : "CSC"), path);
		return M;
	} catch (std::exception const& e) {
		spdlog::error("load_scipy_sparse_npz('{}') unexpected exception: {}", path,
		              e.what());
		return std::unexpected(Error{NpzSparseError::Unexpected});
	} catch (...) {
		spdlog::error("load_scipy_sparse_npz('{}') unexpected unknown exception",
		              path);
		return std::unexpected(Error{NpzSparseError::Unexpected});
	}
}

}  // namespace utils::loader::numpy
