#pragma once

#include <Eigen/Dense>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <exception>
#include <filesystem>
#include <numbers>
#include <random>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <boost/uuid/random_generator.hpp>
#include <boost/uuid/uuid_io.hpp>

namespace test::support {

namespace detail {

inline constexpr std::size_t temp_directory_attempts = 16U;

using TempDirectoryRemoveAll = std::uintmax_t (*) (
		std::filesystem::path const&, std::error_code&);

inline auto remove_temp_directory(std::filesystem::path const& root,
							  std::error_code& error) -> std::uintmax_t {
	return std::filesystem::remove_all(root, error);
}

struct TempDirectoryTestAccess;

inline auto is_valid_temp_component(std::string_view name) -> bool {
	if (name.empty() || name == "." || name == ".." || name.contains('\0') ||
	    name.contains('/') || name.contains('\\')) {
		return false;
	}

	auto const path = std::filesystem::path{name};
	return !path.is_absolute() && !path.has_parent_path() &&
	       path.filename() == path;
}

}  // namespace detail

/** Failure categories returned by TempDirectory operations. */
enum class TempErrorCode {
	InvalidName,
	NoTemporaryDirectory,
	EntropyFailure,
	CreateDirectoryFailure,
	ExhaustedCandidates,
	NoOwnership,
	CleanupFailure,
};

/** Recoverable temporary-storage failure with optional filesystem evidence. */
struct TempError final {
	TempErrorCode code;
	std::error_code system_error{};
};

namespace detail {

template <typename Generator>
auto create_uuid_temp_directory(std::filesystem::path const& root,
	                              std::string_view prefix,
	                              Generator&& generator)
		-> std::expected<std::filesystem::path, TempError> {
	for ([[maybe_unused]] auto const attempt :
		 std::views::iota(std::size_t{0}, temp_directory_attempts)) {
		auto uuid = boost::uuids::uuid{};
		try {
			uuid = std::forward<Generator>(generator)();
		} catch (std::exception const&) {
			return std::unexpected{
					TempError{.code = TempErrorCode::EntropyFailure}};
		} catch (...) {
			return std::unexpected{
					TempError{.code = TempErrorCode::EntropyFailure}};
		}

		auto const candidate =
				root / (std::string{"quest-qsvt-"} + std::string{prefix} + "-" +
				        boost::uuids::to_string(uuid));
		auto error = std::error_code{};
		if (std::filesystem::create_directory(candidate, error)) {
			return candidate;
		}
		if (error && error != std::errc::file_exists) {
			return std::unexpected{TempError{
					.code = TempErrorCode::CreateDirectoryFailure,
					.system_error = error,
			}};
		}
	}

	return std::unexpected{TempError{.code = TempErrorCode::ExhaustedCandidates}};
}

}  // namespace detail

/**
 * Move-only owner of an isolated UUIDv4 test sandbox.
 *
 * Use create() and child() instead of composing unvalidated temporary paths.
 * Explicit cleanup reports errors; destruction performs best-effort cleanup.
 */
class TempDirectory final {
 private:
	std::filesystem::path root_;
	detail::TempDirectoryRemoveAll remove_all_ = detail::remove_temp_directory;

	explicit TempDirectory(std::filesystem::path root) : root_(std::move(root)) {}

	friend struct detail::TempDirectoryTestAccess;

 public:
	TempDirectory(TempDirectory const&) = delete;
	auto operator=(TempDirectory const&) -> TempDirectory& = delete;

	TempDirectory(TempDirectory&& other) noexcept
			: root_(std::move(other.root_)),
			  remove_all_(std::exchange(other.remove_all_, detail::remove_temp_directory)) {
		other.root_.clear();
	}

	auto operator=(TempDirectory&& other) noexcept -> TempDirectory& {
		if (this == &other) {
			return *this;
		}

		try {
			auto const cleaned = cleanup();
			if (!cleaned) {
				return *this;
			}
		} catch (...) {
			return *this;
		}

		root_.swap(other.root_);
		std::swap(remove_all_, other.remove_all_);
		return *this;
	}

	~TempDirectory() noexcept {
		try {
			static_cast<void>(cleanup());
		} catch (...) {
		}
	}

	/** Create and atomically claim a sandbox below the system temporary root. */
	[[nodiscard]] static auto create(std::string_view prefix)
			-> std::expected<TempDirectory, TempError> {
		if (!detail::is_valid_temp_component(prefix)) {
			return std::unexpected{TempError{.code = TempErrorCode::InvalidName}};
		}

		auto error = std::error_code{};
		auto root = std::filesystem::temp_directory_path(error);
		if (error) {
			return std::unexpected{TempError{
					.code = TempErrorCode::NoTemporaryDirectory,
					.system_error = error,
			}};
		}

		try {
			auto generator = boost::uuids::random_generator{};
			auto claimed = detail::create_uuid_temp_directory(root, prefix, generator);
			if (!claimed) {
				return std::unexpected{claimed.error()};
			}
			return TempDirectory{std::move(*claimed)};
		} catch (std::filesystem::filesystem_error const& failure) {
			return std::unexpected{TempError{
					.code = TempErrorCode::CreateDirectoryFailure,
					.system_error = failure.code(),
			}};
		} catch (std::exception const&) {
			return std::unexpected{
					TempError{.code = TempErrorCode::EntropyFailure}};
		} catch (...) {
			return std::unexpected{
					TempError{.code = TempErrorCode::EntropyFailure}};
		}
	}

	/** Return the owned sandbox root, or an empty path after ownership moves. */
	[[nodiscard]] auto root() const noexcept -> std::filesystem::path const& {
		return root_;
	}

	/** Form a child path from one validated path component. */
	[[nodiscard]] auto child(std::string_view name) const
			-> std::expected<std::filesystem::path, TempError> {
		if (!detail::is_valid_temp_component(name)) {
			return std::unexpected{TempError{.code = TempErrorCode::InvalidName}};
		}
		if (root_.empty()) {
			return std::unexpected{TempError{.code = TempErrorCode::NoOwnership}};
		}
		return root_ / std::filesystem::path{name};
	}

	/** Remove the sandbox; retain ownership and evidence when removal fails. */
	auto cleanup() -> std::expected<void, TempError> {
		if (root_.empty()) {
			return {};
		}

		auto error = std::error_code{};
		remove_all_(root_, error);
		if (error) {
			return std::unexpected{TempError{
					.code = TempErrorCode::CleanupFailure,
					.system_error = error,
			}};
		}
		root_.clear();
		return {};
	}
};

namespace detail {

struct TempDirectoryTestAccess final {
	static auto set_remover(TempDirectory& directory,
							TempDirectoryRemoveAll remover) noexcept -> void {
		directory.remove_all_ = remover;
	}

	static auto reset_remover(TempDirectory& directory) noexcept -> void {
		directory.remove_all_ = remove_temp_directory;
	}
};

}  // namespace detail

struct ClassicPhaseJson {
	std::string convention;
	std::vector<double> angles;
};

template <typename DerivedA, typename DerivedB>
auto dense_abs_diffs(Eigen::DenseBase<DerivedA> const& lhs,
                     Eigen::DenseBase<DerivedB> const& rhs)
		-> std::vector<double> {
	using std::abs;

	std::vector<double> diffs;
	if (lhs.rows() != rhs.rows() || lhs.cols() != rhs.cols()) {
		return diffs;
	}

	diffs.reserve(static_cast<std::size_t>(lhs.size()));
	for (Eigen::Index row = 0; row < lhs.rows(); ++row) {
		for (Eigen::Index col = 0; col < lhs.cols(); ++col) {
			diffs.push_back(static_cast<double>(abs(lhs(row, col) - rhs(row, col))));
		}
	}
	return diffs;
}

template <typename Derived>
auto dense_abs_values(Eigen::DenseBase<Derived> const& values)
		-> std::vector<double> {
	using std::abs;

	std::vector<double> out;
	out.reserve(static_cast<std::size_t>(values.size()));
	for (Eigen::Index row = 0; row < values.rows(); ++row) {
		for (Eigen::Index col = 0; col < values.cols(); ++col) {
			out.push_back(static_cast<double>(abs(values(row, col))));
		}
	}
	return out;
}

template <std::ranges::input_range Left, std::ranges::input_range Right>
auto range_abs_diffs(Left const& lhs, Right const& rhs) -> std::vector<double> {
	using std::abs;

	std::vector<double> diffs;
	auto lhs_it = std::ranges::begin(lhs);
	auto rhs_it = std::ranges::begin(rhs);
	auto lhs_end = std::ranges::end(lhs);
	auto rhs_end = std::ranges::end(rhs);
	for (; lhs_it != lhs_end && rhs_it != rhs_end; ++lhs_it, ++rhs_it) {
		diffs.push_back(static_cast<double>(abs(*lhs_it - *rhs_it)));
	}
	return diffs;
}

template <std::ranges::input_range Range>
auto range_abs_values(Range const& values) -> std::vector<double> {
	using std::abs;

	std::vector<double> out;
	for (auto const& value : values) {
		out.push_back(static_cast<double>(abs(value)));
	}
	return out;
}

inline auto make_rng(std::uint32_t seed = 42U) -> std::mt19937 {
	return std::mt19937{seed};
}

inline auto make_rng64(std::uint64_t seed = 42U) -> std::mt19937_64 {
	return std::mt19937_64{seed};
}

template <typename Engine, typename Real = double>
auto uniform_real(Engine& rng, Real lo = Real{-1}, Real hi = Real{1}) -> Real {
	std::uniform_real_distribution<Real> dist(lo, hi);
	return dist(rng);
}

template <typename Engine>
auto random_complex(Engine& rng, double lo = -1.0, double hi = 1.0)
		-> std::complex<double> {
	return {uniform_real(rng, lo, hi), uniform_real(rng, lo, hi)};
}

template <typename Engine>
auto random_complex_matrix(Eigen::Index rows,
                           Eigen::Index cols,
                           Engine& rng,
                           double lo = -1.0,
                           double hi = 1.0) -> Eigen::MatrixXcd {
	Eigen::MatrixXcd matrix(rows, cols);
	for (Eigen::Index row = 0; row < rows; ++row) {
		for (Eigen::Index col = 0; col < cols; ++col) {
			matrix(row, col) = random_complex(rng, lo, hi);
		}
	}
	return matrix;
}

template <typename Engine>
auto random_complex_vector(Eigen::Index size,
                           Engine& rng,
                           double lo = -1.0,
                           double hi = 1.0) -> Eigen::VectorXcd {
	Eigen::VectorXcd vec(size);
	for (Eigen::Index idx = 0; idx < size; ++idx) {
		vec(idx) = random_complex(rng, lo, hi);
	}
	return vec;
}

template <typename Engine>
auto random_hermitian_matrix(Eigen::Index size,
                             Engine& rng,
                             double lo = -1.0,
                             double hi = 1.0) -> Eigen::MatrixXcd {
	auto const dense = random_complex_matrix(size, size, rng, lo, hi);
	return 0.5 * (dense + dense.adjoint());
}

template <typename Engine>
auto random_angle_pairs(std::size_t count, Engine& rng)
		-> std::vector<std::pair<double, double>> {
	std::uniform_real_distribution<double> dist(0.0, 2.0 * std::numbers::pi);
	std::vector<std::pair<double, double>> angles;
	angles.reserve(count);
	for (std::size_t idx = 0; idx < count; ++idx) {
		angles.emplace_back(dist(rng), dist(rng));
	}
	return angles;
}

inline auto basis_state(Eigen::Index dim, Eigen::Index index)
		-> Eigen::VectorXcd {
	Eigen::VectorXcd state = Eigen::VectorXcd::Zero(dim);
	if (index >= 0 && index < dim) {
		state(index) = 1.0;
	}
	return state;
}

inline auto normalize(Eigen::VectorXcd state) -> Eigen::VectorXcd {
	double const norm = state.norm();
	if (norm > 0.0) {
		state /= norm;
	}
	return state;
}

inline auto real_overlap(Eigen::VectorXcd const& lhs,
                         Eigen::VectorXcd const& rhs) -> double {
	return std::real(lhs.dot(rhs));
}

}  // namespace test::support
