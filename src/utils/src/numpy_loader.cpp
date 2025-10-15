#include "numpy_loader.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <range/v3/algorithm/any_of.hpp>
#include <range/v3/algorithm/transform.hpp>
#include <range/v3/to_container.hpp>
#include <range/v3/view/iota.hpp>
#include <range/v3/view/transform.hpp>
#include <utility>


namespace utils::numpy {

namespace details {
using namespace std::string_view_literals;
auto scalar_from_attr(std::string_view s) -> ScalarKind {
	return (s.find("complex") != std::string_view::npos) ? ScalarKind::complex128
	                                                     : ScalarKind::real64;
}
auto link_exists(h5pp::File& file, std::string_view path) -> bool {
	return file.linkExists(std::string(path));
}
auto read_shape(h5pp::File& file, std::string_view obj)
		-> ReadResult<std::pair<std::int64_t, std::int64_t>> {
	if (auto v = read_attr<std::vector<std::int64_t>>(file, obj, "shape"sv); v) {
		if (v->size() == 2) {
			return std::pair{(*v)[0], (*v)[1]};
		}
	}
	if (auto a = read_attr<std::array<int64_t, 2>>(file, obj, "shape"sv); a) {
		return std::pair{(*a)[0], (*a)[1]};
	}
	return std::unexpected(
			Error{.code = NumpyReadError::MissingShape,
	          .context = fmt::format("missing/invalid shape on {}", obj)});
}
auto looks_sparse(h5pp::File& file) -> bool {
	return link_exists(file, "/matrix/data") &&
	       link_exists(file, "/matrix/indices") &&
	       link_exists(file, "/matrix/indptr");
}
auto looks_dense(h5pp::File& file) -> bool {
	return link_exists(file, "/matrix/dense");
}
}  // namespace details

auto read_h5_matrix(std::filesystem::path& fpath)
		-> ReadResult<Eigen::SparseMatrix<double>> {
	if (!std::filesystem::exists(fpath)) {
		return std::unexpected(
				Error{.code = NumpyReadError::FileNotFound, .context = fpath.string()});
	}

	// Open file
	h5pp::File file;
	try {
		file = h5pp::File(fpath.string(), h5pp::FileAccess::READONLY);
	} catch (std::exception const& e) {
		return std::unexpected(
				Error{.code = NumpyReadError::OpenFailed,
		          .context = fmt::format("{} ({})", fpath.string(), e.what())});
	}

	if (!details::link_exists(file, "/matrix")) {
		return std::unexpected(Error{.code = NumpyReadError::MissingMatrixGroup,
		                             .context = "/matrix"});
	}

	// Detect format & dtype
	auto const fmtAttr = details::read_attr_or<std::string>(
			file, "/matrix", "format", std::string{});
	bool const isSparse = (fmtAttr == "csr") || details::looks_sparse(file);
	bool const isDense = (fmtAttr == "dense") || details::looks_dense(file);
	if (!isSparse || isDense) {
		return std::unexpected(Error{.code = NumpyReadError::DetectFormatFailed,
		                             .context = "matrix format"});
	}

	auto shapeRes = details::read_shape(file, "/matrix");
	if (!shapeRes) {
		return std::unexpected(shapeRes.error());
	}
	auto const [m, n] = *shapeRes;

	auto const dtypeAttr = details::read_attr_or<std::string>(
			file, "/matrix", "dtype", std::string{"float64"});
	auto const kind = details::scalar_from_attr(dtypeAttr.value());
	// TODO: Add more dtype support
	if (kind != details::ScalarKind::real64) {
		return std::unexpected(Error{.code = NumpyReadError::DtypeUnsupported,
		                             .context = dtypeAttr.value()});
	}

	// ---- CSR path
	auto const baseRes =
			details::read_attr_or<std::int64_t>(file, "/matrix", "index_base", 0);
	auto const index_base = baseRes;

	auto indicesRes =
			details::read_ds<std::vector<std::int32_t>>(file, "/matrix/indices");
	if (!indicesRes) {
		return std::unexpected(indicesRes.error());
	}
	auto indptrRes =
			details::read_ds<std::vector<std::int32_t>>(file, "/matrix/indptr");
	if (!indptrRes) {
		return std::unexpected(indptrRes.error());
	}

	auto& indices = *indicesRes;
	auto& indptr = *indptrRes;

	// Adjust 1-based indexing if needed
	if (index_base == 1) {
		auto dec = [](std::int32_t x) { return x - 1; };
		ranges::transform(indices, indices.begin(), dec);
		ranges::transform(indptr, indptr.begin(), dec);
	}

	// Validate row pointer (length & monotonic & last == nnz)
	if (indptr.size() != static_cast<size_t>(m + 1) || indptr.empty()) {
		return std::unexpected(
				Error{.code = NumpyReadError::CSRRowPtrInvalid,
		          .context = fmt::format("rowptr size={}, expected m+1={}",
		                                 indptr.size(), m + 1)});
	}
	bool const badMono =
			ranges::any_of(ranges::views::iota(size_t{1}, indptr.size()),
	                   [&](size_t const i) { return indptr[i] < indptr[i - 1]; });
	if (badMono) {
		return std::unexpected(Error{.code = NumpyReadError::CSRRowPtrInvalid,
		                             .context = "nondecreasing violated"});
	}
	std::int64_t const nnz = indptr.back();

	auto dataRes = details::read_ds<std::vector<double>>(file, "/matrix/data");
	if (!dataRes) {
		return std::unexpected(dataRes.error());
	}
	auto& data = *dataRes;

	if (std::cmp_not_equal(data.size(), nnz) ||
	    std::cmp_not_equal(indices.size(), nnz)) {
		return std::unexpected(
				Error{.code = NumpyReadError::CSRLengthMismatch,
		          .context = fmt::format("nnz={}, data={}, idx={}", nnz,
		                                 data.size(), indices.size())});
	}
	if (!indices.empty()) {
		auto [minIt, maxIt] = std::ranges::minmax_element(indices);
		if (*minIt < 0 || *maxIt >= n) {
			return std::unexpected(
					Error{.code = NumpyReadError::CSRIndexOutOfBounds,
			          .context = fmt::format("[{}..{}] vs n={}", *minIt, *maxIt, n)});
		}
	}

	spdlog::debug("Loaded '{}'  ({}x{}, dtype={}, fmt={})", fpath.string(), m, n,
	              dtypeAttr.value(), fmtAttr.value());
	Eigen::Map<Eigen::SparseMatrix<double> const> const Amap(
			m, n, nnz, indptr.data(), indices.data(), data.data());
	Eigen::SparseMatrix<double> A = Amap;
	return A;
}

auto read_npz_matrix(std::filesystem::path const& fpath)
		-> ReadResult<Eigen::SparseMatrix<double>> {

}

}  // namespace utils::numpy

auto fmt::formatter<utils::numpy::NumpyReadError>::format(
		utils::numpy::NumpyReadError numpy_read_error,
		format_context& ctx) const -> format_context::iterator {
	using namespace utils::numpy;
	using namespace std::string_view_literals;
	switch (numpy_read_error) {
		case NumpyReadError::FileNotFound:
			return formatter<string_view>::format("Numpy read: FileNotFound"sv, ctx);
		case NumpyReadError::OpenFailed:
			return formatter<string_view>::format("Numpy read: OpenFailed"sv, ctx);
		case NumpyReadError::MissingMatrixGroup:
			return formatter<string_view>::format("Numpy read: MissingMatrixGroup"sv,
			                                      ctx);
		case NumpyReadError::DetectFormatFailed:
			return formatter<string_view>::format("Numpy read: DetectFormatFailed"sv,
			                                      ctx);
		case NumpyReadError::MissingShape:
			return formatter<string_view>::format("Numpy read: MissingShape"sv, ctx);
		case NumpyReadError::DtypeUnsupported:
			return formatter<string_view>::format("Numpy read: DtypeUnsupported"sv,
			                                      ctx);
		case NumpyReadError::H5ReadFailed:
			return formatter<string_view>::format("Numpy read: H5ReadFailed"sv, ctx);
		case NumpyReadError::CSRRowPtrInvalid:
			return formatter<string_view>::format("Numpy read: CSRRowPtrInvalid"sv,
			                                      ctx);
		case NumpyReadError::CSRLengthMismatch:
			return formatter<string_view>::format("Numpy read: CSRLengthMismatch"sv,
			                                      ctx);
		case NumpyReadError::CSRIndexOutOfBounds:
			return formatter<string_view>::format("Numpy read: CSRIndexOutOfBounds"sv,
			                                      ctx);
		case NumpyReadError::ShapeMismatch:
			return formatter<string_view>::format("Numpy read: ShapeMismatch"sv, ctx);
		default:
			return formatter<string_view>::format("Numpy read: Unknown error"sv, ctx);
	}
}