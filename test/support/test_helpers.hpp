#pragma once

#include <Eigen/Dense>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <numbers>
#include <random>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace test::support {

namespace detail {

inline auto claim_unique_temp_directory(std::filesystem::path const& root,
                                        std::string_view stem,
                                        std::size_t max_attempts)
		-> std::filesystem::path {
	auto claimed = std::filesystem::path{};
	auto failure = std::error_code{};
	auto const attempts = std::views::iota(std::size_t{0}, max_attempts);
	[[maybe_unused]] auto const stop =
			std::ranges::find_if(attempts, [&](std::size_t attempt) {
				auto candidate =
						root / (std::string{stem} + "-" + std::to_string(attempt));
				auto error = std::error_code{};
				if (std::filesystem::create_directory(candidate, error)) {
					claimed = std::move(candidate);
					return true;
				}
				if (error && error != std::errc::file_exists) {
					failure = error;
					return true;
				}
				return false;
			});

	if (!claimed.empty()) {
		return claimed;
	}
	if (failure) {
		throw std::filesystem::filesystem_error{
				"failed to claim temporary directory", root, failure};
	}
	throw std::runtime_error{"exhausted temporary directory claim attempts"};
}

inline auto unique_temp_stem(std::string_view prefix) -> std::string {
	static std::atomic<std::uint64_t> sequence{0U};
	auto const stamp =
			std::chrono::steady_clock::now().time_since_epoch().count();
	auto const ticket = sequence.fetch_add(1U, std::memory_order_relaxed);
	return std::string{"quest-qsvt-"} + std::string{prefix} + "-" +
	       std::to_string(stamp) + "-" + std::to_string(ticket);
}

}  // namespace detail

class TempPath final {
 private:
	std::filesystem::path directory_;

 public:
	explicit TempPath(std::string_view prefix, std::string_view extension)
			: directory_(detail::claim_unique_temp_directory(
						std::filesystem::temp_directory_path(),
						detail::unique_temp_stem(prefix),
						128U)),
				path(directory_ / (std::string{prefix} + std::string{extension})) {}

	TempPath(TempPath const&) = delete;
	auto operator=(TempPath const&) -> TempPath& = delete;
	TempPath(TempPath&&) = delete;
	auto operator=(TempPath&&) -> TempPath& = delete;

	~TempPath() {
		auto error = std::error_code{};
		std::filesystem::remove_all(directory_, error);
	}

	std::filesystem::path path;
};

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
