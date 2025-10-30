module;
#include <complex>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>
#include <type_traits>
#include <variant>

#include <fmt/format.h>
#include <fmt/std.h>
#include <Eigen/Dense>
#include <Eigen/Sparse>

export module io.matrix.common;

export namespace utils::reader {

/**
 * @brief Concept for types having a nested value_type.
 */
template <typename T>
concept has_value_type = requires { typename T::value_type; };

/**
 * @brief Concept for std::complex-like numbers with floating-point value_type.
 */
template <typename T>
concept complex_number = has_value_type<T> && requires {
	requires std::same_as<T, std::complex<typename T::value_type>>;
	requires std::floating_point<typename T::value_type>;
};

template <typename... Callable>
struct matrix_vistor : Callable... {
	using Callable::operator()...;
};

// ---- Common format / dtype --------------------------------------------------
enum class SciPyFormat : std::uint8_t { CSR, CSC };
enum class ScalarKind : std::uint8_t { real32, real64, complex64, complex128 };

// Map C++ scalar type -> ScalarKind
template <class T>
struct scalar_kind_of;
template <>
struct scalar_kind_of<float> {
	static constexpr ScalarKind value = ScalarKind::real32;
};
template <>
struct scalar_kind_of<double> {
	static constexpr ScalarKind value = ScalarKind::real64;
};
template <>
struct scalar_kind_of<std::complex<float>> {
	static constexpr ScalarKind value = ScalarKind::complex64;
};
template <>
struct scalar_kind_of<std::complex<double>> {
	static constexpr ScalarKind value = ScalarKind::complex128;
};
template <class T>
inline constexpr ScalarKind scalar_kind_v = scalar_kind_of<T>::value;

constexpr auto is_complex(ScalarKind k) -> bool {
	return k == ScalarKind::complex64 || k == ScalarKind::complex128;
}

template <typename Scalar>
concept readable =
		std::same_as<Scalar, float> || std::same_as<Scalar, double> ||
		std::same_as<Scalar, std::complex<float>> ||
		std::same_as<Scalar, std::complex<double>>;

// Canonical dtype names for diagnostics
constexpr auto dtype_name(ScalarKind k) -> std::string_view {
	using enum ScalarKind;
	switch (k) {
		case real32:
			return "float32";
		case real64:
			return "float64";
		case complex64:
			return "complex64";
		case complex128:
			return "complex128";
	}
	return "unknown";
}

// ---- Error enums ------------------------------------------------------------
// Generic I/O
enum class IoError : std::uint8_t {
	FileNotFound,
	OpenFailed,
	ArchiveEntryMissing,
	ReadFailure
};

// NumPy (.npz) sparse
enum class NpzSparseError : std::uint8_t {
	ShapeRankInvalid,
	ShapeSizeInvalid,
	ShapeWordSizeUnsupported,
	IndicesRankInvalid,
	IndPtrRankInvalid,
	DataRankInvalid,
	IndexWordSizeUnsupported,
	DataWordSizeUnsupported,
	IndPtrEmpty,
	IndPtrNotMonotonic,
	SizeMismatch,
	CannotInferFormat,
	IndPtrBackMismatch,
	DtypeMismatch,
	Unexpected
};

// HDF5 sparse
enum class H5SparseError : std::uint8_t {
	MissingMatrixGroup,
	DetectFormatFailed,
	MissingShape,
	DtypeUnsupported,  // dtype not supported at all
	DtypeMismatch,     // dtype supported but mismatches requested Scalar
	H5ReadFailed,
	CSRRowPtrInvalid,
	CSRLengthMismatch,
	CSRIndexOutOfBounds,
	ShapeMismatch,  // shape inconsistent with arrays
	Unexpected
};

// Unified error type used by all loaders
using Error = std::variant<IoError, NpzSparseError, H5SparseError>;

// Convenience alias for results
template <typename T>
using ReadResult = std::expected<T, Error>;

constexpr auto to_string(SciPyFormat f) -> std::string_view {
	switch (f) {
		case SciPyFormat::CSR:
			return "CSR";
		case SciPyFormat::CSC:
			return "CSC";
	}
	return "unknown";
}
constexpr auto to_string(IoError e) -> std::string_view {
	using enum IoError;
	switch (e) {
		case FileNotFound:
			return "file not found";
		case OpenFailed:
			return "open failed";
		case ArchiveEntryMissing:
			return "archive entry missing";
		case ReadFailure:
			return "read failure";
	}
	return "io error";
}
constexpr auto to_string(NpzSparseError e) -> std::string_view {
	using enum NpzSparseError;
	switch (e) {
		case ShapeRankInvalid:
			return "shape is not 1-D";
		case ShapeSizeInvalid:
			return "shape length not 2";
		case ShapeWordSizeUnsupported:
			return "shape word size unsupported";
		case IndicesRankInvalid:
			return "indices is not 1-D";
		case IndPtrRankInvalid:
			return "indptr is not 1-D";
		case DataRankInvalid:
			return "data is not 1-D";
		case IndexWordSizeUnsupported:
			return "index word size unsupported";
		case DataWordSizeUnsupported:
			return "data word size unsupported";
		case IndPtrEmpty:
			return "indptr empty";
		case IndPtrNotMonotonic:
			return "indptr not nondecreasing";
		case SizeMismatch:
			return "indices/data size mismatch";
		case CannotInferFormat:
			return "cannot infer CSR/CSC from indptr";
		case IndPtrBackMismatch:
			return "indptr.back() != nnz";
		case DtypeMismatch:
			return "dtype mismatch";
		case Unexpected:
			return "unexpected failure";
	}
	return "npz sparse error";
}
constexpr auto to_string(H5SparseError e) -> std::string_view {
	using enum H5SparseError;
	switch (e) {
		case MissingMatrixGroup:
			return "missing /matrix group";
		case DetectFormatFailed:
			return "format detection failed";
		case MissingShape:
			return "missing/invalid shape";
		case DtypeUnsupported:
			return "dtype unsupported";
		case DtypeMismatch:
			return "dtype mismatch";
		case H5ReadFailed:
			return "hdf5 read failed";
		case CSRRowPtrInvalid:
			return "csr row pointer invalid";
		case CSRLengthMismatch:
			return "csr length mismatch";
		case CSRIndexOutOfBounds:
			return "csr index out of bounds";
		case ShapeMismatch:
			return "shape mismatch";
		case Unexpected:
			return "unexpected failure";
	}
	return "h5 sparse error";
}

// Variant of matrices you may pass around (keep if helpful)
using MatrixFormat = std::variant<Eigen::MatrixXf,
                                  Eigen::MatrixXd,
                                  Eigen::MatrixXcf,
                                  Eigen::MatrixXcd,
                                  Eigen::SparseMatrix<float>,
                                  Eigen::SparseMatrix<double>,
                                  Eigen::SparseMatrix<std::complex<float>>,
                                  Eigen::SparseMatrix<std::complex<double>>>;

}  // namespace utils::loader

template <>
struct fmt::formatter<utils::reader::SciPyFormat>
		: fmt::formatter<std::string_view> {
	auto format(utils::reader::SciPyFormat v, format_context& ctx) const;
};
template <>
struct fmt::formatter<utils::reader::ScalarKind>
		: fmt::formatter<std::string_view> {
	auto format(utils::reader::ScalarKind v, format_context& ctx) const;
};
template <>
struct fmt::formatter<utils::reader::IoError>
		: fmt::formatter<std::string_view> {
	auto format(utils::reader::IoError v, format_context& ctx) const;
};
template <>
struct fmt::formatter<utils::reader::NpzSparseError>
		: fmt::formatter<std::string_view> {
	auto format(utils::reader::NpzSparseError v, format_context& ctx) const;
};
template <>
struct fmt::formatter<utils::reader::H5SparseError>
		: fmt::formatter<std::string_view> {
	auto format(utils::reader::H5SparseError v, format_context& ctx) const;
};

// Unified Error -> string
template <>
struct fmt::formatter<utils::reader::Error> {
	template <typename ParseContext>
	constexpr auto parse(ParseContext& ctx) -> decltype(ctx.begin()) {
		return ctx.begin();
	}
	auto format(utils::reader::Error& e, format_context& ctx) const
			-> decltype(ctx.out());
};