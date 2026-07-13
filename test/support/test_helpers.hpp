#pragma once

#include <Eigen/Dense>

#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <random>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace test::support {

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
