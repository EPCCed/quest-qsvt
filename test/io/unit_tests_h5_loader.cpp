//
// Created by Erich Essmann on 17/10/2025.
//
#include <concepts>
#include <Eigen/Core>
#include <Eigen/Sparse>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <complex>
#include <filesystem>
#include <type_traits>
#include <vector>

#include "h5_reader.hpp"
#include "reader_common.hpp"

using namespace utils::reader;
using utils::reader::hdf5::read_h5_matrix;

namespace testutil {

using Catch::Matchers::WithinAbs;

// ---------- Dense ----------
template <typename A, typename B, std::floating_point T>
void require_all_close(const Eigen::DenseBase<A>& lhs,
                       const Eigen::DenseBase<B>& rhs,
                       T tol = 1e-10) {
    CAPTURE(lhs.rows(), lhs.cols(), rhs.rows(), rhs.cols());
    if (lhs.rows() != rhs.rows() || lhs.cols() != rhs.cols()) {
        REQUIRE(lhs.rows() == rhs.rows());
        REQUIRE(lhs.cols() == rhs.cols());
        return; // early exit on shape mismatch
    }

    for (Eigen::Index i = 0; i < lhs.rows(); ++i) {
        for (Eigen::Index j = 0; j < lhs.cols(); ++j) {
            const auto diff = lhs(i, j) - rhs(i, j);          // works for real/complex
            const double err = static_cast<double>(std::abs(diff));
            INFO("at (" << i << "," << j << ") lhs=" << lhs(i, j) << " rhs=" << rhs(i, j));
            REQUIRE_THAT(err, WithinAbs(0.0, static_cast<double>(tol)));
        }
    }
}

// ---------- Sparse ----------
template <typename A, typename B, std::floating_point T>
void require_all_close(const Eigen::SparseMatrixBase<A>& lhs_in,
                       const Eigen::SparseMatrixBase<B>& rhs_in,
                       T tol = 1e-10) {
    using LSc = typename A::Scalar;
    using RSc = typename B::Scalar;
    using Sc  = std::common_type_t<LSc, RSc>;

    // Work on compressed copies for predictable iteration order
    Eigen::SparseMatrix<Sc, A::Options, typename A::StorageIndex> lhs(lhs_in.derived());
    Eigen::SparseMatrix<Sc, B::Options, typename B::StorageIndex> rhs(rhs_in.derived());
    lhs.makeCompressed();
    rhs.makeCompressed();

    CAPTURE(lhs.rows(), lhs.cols(), rhs.rows(), rhs.cols());
    if (lhs.rows() != rhs.rows() || lhs.cols() != rhs.cols()) {
        REQUIRE(lhs.rows() == rhs.rows());
        REQUIRE(lhs.cols() == rhs.cols());
        return; // early exit on shape mismatch
    }

    REQUIRE(lhs.isCompressed());
    REQUIRE(rhs.isCompressed());

    using LMat = std::decay_t<decltype(lhs)>;
    using RMat = std::decay_t<decltype(rhs)>;

    for (int k = 0; k < lhs.outerSize(); ++k) {
        typename LMat::InnerIterator itL(lhs, k);
        typename RMat::InnerIterator itR(rhs, k);

        // Compare only explicitly stored non-zeros, ensuring the same pattern
        while (static_cast<bool>(itL) && static_cast<bool>(itR)) {
            INFO("outer=" << k);
            REQUIRE(itL.row() == itR.row());
            REQUIRE(itL.col() == itR.col());

            const double err = static_cast<double>(std::abs(itL.value() - itR.value()));
            INFO("at (" << itL.row() << "," << itL.col()
                        << ") lhs=" << itL.value() << " rhs=" << itR.value());
            REQUIRE_THAT(err, WithinAbs(0.0, static_cast<double>(tol)));

            ++itL; ++itR;
        }

        // If one iterator still has entries, patterns differ (extra non-zero)
        if (static_cast<bool>(itL) || static_cast<bool>(itR)) {
            CAPTURE(k);
            REQUIRE_FALSE(static_cast<bool>(itL));
            REQUIRE_FALSE(static_cast<bool>(itR));
            return;
        }
    }
}

} // namespace testutil


static constexpr auto fixtures() -> std::filesystem::path {
	return std::filesystem::path(H5_FIXTURE_DIR);
}

TEST_CASE("HDF5 loader fixtures: dense & sparse", "[unit][loader][hdf5]") {
	auto const dir = fixtures();

	SECTION("Dense float64") {
		auto res = read_h5_matrix(dir / "dense_f64.h5");
		REQUIRE(res);
		Eigen::MatrixXd exp(2,3);
		exp << 1.0, 2.0, 3.0, 4.0, 5.0, 6.0;

		std::visit(matrix_visitor{[&exp](Eigen::MatrixXd& M) {
															 testutil::require_all_close(M, exp, 1e-10);
														 },
		                         [](auto&&) {}},
		           *res);
	}

	SECTION("Dense complex128") {
		auto res = read_h5_matrix(dir / "dense_c128.h5");
		REQUIRE(res);
		Eigen::MatrixXcd exp(2, 2);
		exp << std::complex{1.0, 2.0}, std::complex{0.0, 0.0}, std::complex{3.0, -4.0}, std::complex{5.0, 0.0};
		std::visit(matrix_visitor{
									 [&exp](Eigen::MatrixXcd& M) {
									 		testutil::require_all_close(M, exp, 1e-10);
									 },
									 [](auto&& ) {}},
		           *res);
	}

	SECTION("Sparse CSR float64") {
		auto res = read_h5_matrix(dir / "sparse_csr_f64.h5");
		REQUIRE(res);
		std::vector<Eigen::Triplet<double>> vals{{0, 1, 10.0}, {1, 0, 20.0}, {1, 2, 30.0}};
		Eigen::SparseMatrix<double> exp(3, 4);
		exp.setFromTriplets(vals.begin(), vals.end());
		exp.makeCompressed();

		std::visit(matrix_visitor{[&exp](Eigen::SparseMatrix<double>& M) {
															 testutil::require_all_close(M, exp, 1e-10);
															 REQUIRE(M.nonZeros() == 3);
														 },
		                         [](auto&&) { }},
		           *res);
	}

	SECTION("Sparse CSC complex64") {
		auto res = read_h5_matrix(dir / "sparse_csc_c64.h5");
		REQUIRE(res);
		std::vector<Eigen::Triplet<std::complex<float>>> vals{{1, 0, {1.0, 1.0}}, {0, 2, {2.0, -1.0}}, {2, 2, {0.0, -3.0}}};
		Eigen::SparseMatrix<std::complex<float>> exp(3, 4);
		exp.setFromTriplets(vals.begin(), vals.end());
		exp.makeCompressed();

		std::visit(matrix_visitor{[&exp](Eigen::SparseMatrix<std::complex<float>>& M) {
															 testutil::require_all_close(M, exp, 1e-10);
															 REQUIRE(M.nonZeros() == 3);
														 },
		                         [](auto&&) {}},
		           *res);
	}
}
