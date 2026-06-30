// test_conversion.cpp
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <complex>
#include <random>

// Include Quest and Eigen
#include <Eigen/Dense>
#include "config/eigen.hpp"

#include "test_helpers.hpp"

import quest;
import conversion;

using Catch::Matchers::AllMatch;
using Catch::Matchers::WithinAbs;

// Helper function to seed and initialize a random generator
auto get_random_generator() -> std::mt19937& {
	static auto gen = test::support::make_rng(2025U);
	return gen;
}

void check_complex_equal(quest::qcomp const& actual,
                         quest::qcomp const& expected,
                         double epsilon = 1e-12) {
	REQUIRE_THAT(std::abs(actual - expected), WithinAbs(0.0, epsilon));
}

// Helper function to assert Eigen matrices are near equal
template <typename DerivedA, typename DerivedB>
void check_matrices_equal(Eigen::MatrixBase<DerivedA> const& a,
                          Eigen::MatrixBase<DerivedB> const& b,
                          double epsilon = 1e-12) {
	REQUIRE(a.rows() == b.rows());
	REQUIRE(a.cols() == b.cols());
	REQUIRE_THAT(test::support::dense_abs_diffs(a, b),
	             AllMatch(WithinAbs(0.0, epsilon)));
}

// Helper to check vector equality
template <typename DerivedA, typename DerivedB>
void check_vectors_equal(Eigen::MatrixBase<DerivedA> const& a,
                         Eigen::MatrixBase<DerivedB> const& b,
                         double epsilon = 1e-10) {
	REQUIRE(a.size() == b.size());
	REQUIRE_THAT(test::support::dense_abs_diffs(a, b),
	             AllMatch(WithinAbs(0.0, epsilon)));
}

// Initialize Quest environment for testing
struct QuestFixture {};

// Initialize random number generator
TEST_CASE("Initialize random generator", "[conversion][init]") {
	get_random_generator();
}

TEST_CASE_METHOD(QuestFixture,
                 "CompMatr1 conversions",
                 "[conversion][fixed-size]") {
	// Create a random 2x2 matrix
	Eigen::Matrix<quest::qcomp, 2, 2> orig_matrix =
			test::support::random_complex_matrix(2, 2, get_random_generator());

	SECTION("Eigen to Quest conversion") {
		// Convert Eigen to Quest
		quest::CompMatr1 quest_mat = conversion::eigen_to_compmatr1(orig_matrix);

		// Check dimensions
		REQUIRE(quest_mat.numQubits == 1);
		REQUIRE(quest_mat.numRows == 2);

		auto quest_as_eigen = conversion::compmatr1_to_eigen(quest_mat);
		check_matrices_equal(quest_as_eigen, orig_matrix);
	}

	SECTION("Quest to Eigen conversion") {
		// Create a Quest matrix
		quest::CompMatr1 quest_mat;
		quest_mat.numQubits = 1;
		quest_mat.numRows = 2;

		for (int i = 0; i < 2; ++i) {
			for (int j = 0; j < 2; ++j) {
				quest_mat.elems[i][j] = orig_matrix(i, j);
			}
		}

		// Convert Quest to Eigen
		auto eigen_mat = conversion::compmatr1_to_eigen(quest_mat);

		// Check dimensions
		REQUIRE(eigen_mat.rows() == 2);
		REQUIRE(eigen_mat.cols() == 2);

		// Check individual elements
		check_matrices_equal(eigen_mat, orig_matrix);

		// Modify Eigen matrix and verify Quest matrix changes
		eigen_mat(0, 0) = quest::qcomp(1.0, 2.0);
		check_complex_equal(quest_mat.elems[0][0], quest::qcomp(1.0, 2.0));
	}

	SECTION("Roundtrip conversion") {
		// Eigen -> Quest -> Eigen
		quest::CompMatr1 quest_mat = conversion::eigen_to_compmatr1(orig_matrix);
		auto eigen_mat = conversion::compmatr1_to_eigen(quest_mat);

		check_matrices_equal(eigen_mat, orig_matrix);
	}
}

TEST_CASE_METHOD(QuestFixture,
                 "CompMatr2 conversions",
                 "[conversion][fixed-size]") {
	// Create a random 4x4 matrix
	Eigen::Matrix<quest::qcomp, 4, 4> orig_matrix =
			test::support::random_complex_matrix(4, 4, get_random_generator());

	SECTION("Eigen to Quest conversion") {
		// Convert Eigen to Quest
		quest::CompMatr2 quest_mat = conversion::eigen_to_compmatr2(orig_matrix);

		// Check dimensions
		REQUIRE(quest_mat.numQubits == 2);
		REQUIRE(quest_mat.numRows == 4);

		auto quest_as_eigen = conversion::compmatr2_to_eigen(quest_mat);
		check_matrices_equal(quest_as_eigen, orig_matrix);
	}

	SECTION("Quest to Eigen conversion") {
		// Create a Quest matrix
		quest::CompMatr2 quest_mat;
		quest_mat.numQubits = 2;
		quest_mat.numRows = 4;

		for (int i = 0; i < 4; ++i) {
			for (int j = 0; j < 4; ++j) {
				quest_mat.elems[i][j] = orig_matrix(i, j);
			}
		}

		// Convert Quest to Eigen
		auto eigen_mat = conversion::compmatr2_to_eigen(quest_mat);

		// Check dimensions
		REQUIRE(eigen_mat.rows() == 4);
		REQUIRE(eigen_mat.cols() == 4);

		// Check individual elements
		check_matrices_equal(eigen_mat, orig_matrix);

		// Modify Eigen matrix and verify Quest matrix changes
		eigen_mat(0, 0) = quest::qcomp(1.0, 2.0);
		check_complex_equal(quest_mat.elems[0][0], quest::qcomp(1.0, 2.0));
	}

	SECTION("Roundtrip conversion") {
		// Eigen -> Quest -> Eigen
		quest::CompMatr2 quest_mat = conversion::eigen_to_compmatr2(orig_matrix);
		auto eigen_mat = conversion::compmatr2_to_eigen(quest_mat);

		check_matrices_equal(eigen_mat, orig_matrix);
	}
}

TEST_CASE_METHOD(QuestFixture,
                 "CompMatr conversions",
                 "[conversion][dynamic-size]") {
	int const num_qubits = 3;
	int const dim = 1 << num_qubits;  // 2^n

	// Create a random square matrix of size 2^n x 2^n
	Eigen::Matrix<quest::qcomp, Eigen::Dynamic, Eigen::Dynamic> orig_matrix =
			test::support::random_complex_matrix(dim, dim, get_random_generator());

	SECTION("Eigen to Quest conversion") {
		// Convert Eigen to Quest
		quest::CompMatr quest_mat = conversion::eigen_to_compmatr(orig_matrix);

		// Check dimensions
		REQUIRE(quest_mat.numQubits == num_qubits);
		REQUIRE(quest_mat.numRows == dim);

		auto quest_as_eigen = conversion::compmatr_to_eigen(quest_mat);
		check_matrices_equal(quest_as_eigen, orig_matrix);

		// Clean up
		quest::destroyCompMatr(quest_mat);
	}

	SECTION("Quest to Eigen conversion") {
		// Create a Quest matrix
		quest::CompMatr quest_mat = quest::createCompMatr(num_qubits);

		for (int i = 0; i < dim; ++i) {
			for (int j = 0; j < dim; ++j) {
				quest_mat.cpuElems[i][j] = orig_matrix(i, j);
			}
		}
		quest::syncCompMatr(quest_mat);

		// Convert Quest to Eigen
		auto eigen_mat = conversion::compmatr_to_eigen(quest_mat);

		// Check dimensions
		REQUIRE(eigen_mat.rows() == dim);
		REQUIRE(eigen_mat.cols() == dim);

		// Check individual elements
		check_matrices_equal(eigen_mat, orig_matrix);

		// Modify Eigen matrix and verify Quest matrix changes
		eigen_mat(0, 0) = quest::qcomp(1.0, 2.0);
		check_complex_equal(quest_mat.cpuElems[0][0], quest::qcomp(1.0, 2.0));

		// Clean up
		quest::destroyCompMatr(quest_mat);
	}

	SECTION("Roundtrip conversion") {
		// Eigen -> Quest -> Eigen
		quest::CompMatr quest_mat = conversion::eigen_to_compmatr(orig_matrix);
		auto eigen_mat = conversion::compmatr_to_eigen(quest_mat);

		check_matrices_equal(eigen_mat, orig_matrix);

		// Clean up
		quest::destroyCompMatr(quest_mat);
	}
}

TEST_CASE_METHOD(QuestFixture,
                 "DiagMatr1 conversions",
                 "[conversion][fixed-size]") {
	// Create a random 2-element vector
	Eigen::Vector<quest::qcomp, 2> orig_vector =
			test::support::random_complex_vector(2, get_random_generator());

	SECTION("Eigen to Quest conversion") {
		// Convert Eigen to Quest
		quest::DiagMatr1 quest_mat = conversion::eigen_to_diagmatr1(orig_vector);

		// Check dimensions
		REQUIRE(quest_mat.numQubits == 1);
		REQUIRE(quest_mat.numElems == 2);

		auto quest_as_eigen = conversion::diagmatr1_to_eigen(quest_mat);
		check_vectors_equal(quest_as_eigen, orig_vector);
	}

	SECTION("Quest to Eigen conversion") {
		// Create a Quest matrix
		quest::DiagMatr1 quest_mat;
		quest_mat.numQubits = 1;
		quest_mat.numElems = 2;

		for (int i = 0; i < 2; ++i) {
			quest_mat.elems[i] = orig_vector(i);
		}

		// Convert Quest to Eigen vector
		auto eigen_vec = conversion::diagmatr1_to_eigen(quest_mat);

		// Check dimensions
		REQUIRE(eigen_vec.size() == 2);

		// Check individual elements
		check_vectors_equal(eigen_vec, orig_vector);

		// Modify Eigen vector and verify Quest matrix changes
		eigen_vec(0) = quest::qcomp(1.0, 2.0);
		check_complex_equal(quest_mat.elems[0], quest::qcomp(1.0, 2.0));

		// Test diagonal matrix conversion
		auto diag_mat = conversion::diagmatr1_to_diagonal(quest_mat);
		REQUIRE(diag_mat.rows() == 2);
		REQUIRE(diag_mat.cols() == 2);
		check_complex_equal(diag_mat.diagonal()(0), quest::qcomp(1.0, 2.0));
		check_complex_equal(diag_mat.diagonal()(1), orig_vector(1));
	}

	SECTION("Roundtrip conversion") {
		// Eigen -> Quest -> Eigen
		quest::DiagMatr1 quest_mat = conversion::eigen_to_diagmatr1(orig_vector);
		auto eigen_vec = conversion::diagmatr1_to_eigen(quest_mat);

		check_vectors_equal(eigen_vec, orig_vector);
	}
}

TEST_CASE_METHOD(QuestFixture,
                 "DiagMatr2 conversions",
                 "[conversion][fixed-size]") {
	// Create a random 4-element vector
	Eigen::Vector<quest::qcomp, 4> orig_vector =
			test::support::random_complex_vector(4, get_random_generator());

	SECTION("Eigen to Quest conversion") {
		// Convert Eigen to Quest
		quest::DiagMatr2 quest_mat = conversion::eigen_to_diagmatr2(orig_vector);

		// Check dimensions
		REQUIRE(quest_mat.numQubits == 2);
		REQUIRE(quest_mat.numElems == 4);

		auto quest_as_eigen = conversion::diagmatr2_to_eigen(quest_mat);
		check_vectors_equal(quest_as_eigen, orig_vector);
	}

	SECTION("Quest to Eigen conversion") {
		// Create a Quest matrix
		quest::DiagMatr2 quest_mat;
		quest_mat.numQubits = 2;
		quest_mat.numElems = 4;

		for (int i = 0; i < 4; ++i) {
			quest_mat.elems[i] = orig_vector(i);
		}

		// Convert Quest to Eigen vector
		auto eigen_vec = conversion::diagmatr2_to_eigen(quest_mat);

		// Check dimensions
		REQUIRE(eigen_vec.size() == 4);

		// Check individual elements
		check_vectors_equal(eigen_vec, orig_vector);

		// Modify Eigen vector and verify Quest matrix changes
		eigen_vec(0) = quest::qcomp(1.0, 2.0);
		check_complex_equal(quest_mat.elems[0], quest::qcomp(1.0, 2.0));

		// Test diagonal matrix conversion
		auto diag_mat = conversion::diagmatr2_to_diagonal(quest_mat);
		REQUIRE(diag_mat.rows() == 4);
		REQUIRE(diag_mat.cols() == 4);
		check_complex_equal(diag_mat.diagonal()(0), quest::qcomp(1.0, 2.0));
	}

	SECTION("Roundtrip conversion") {
		// Eigen -> Quest -> Eigen
		quest::DiagMatr2 quest_mat = conversion::eigen_to_diagmatr2(orig_vector);
		auto eigen_vec = conversion::diagmatr2_to_eigen(quest_mat);

		check_vectors_equal(eigen_vec, orig_vector);
	}
}

TEST_CASE_METHOD(QuestFixture,
                 "DiagMatr conversions",
                 "[conversion][dynamic-size]") {
	int const num_qubits = 3;
	int const dim = 1 << num_qubits;  // 2^n

	// Create a random vector of size 2^n
	Eigen::Vector<quest::qcomp, Eigen::Dynamic> orig_vector =
			test::support::random_complex_vector(dim, get_random_generator());

	SECTION("Eigen to Quest conversion") {
		// Convert Eigen to Quest
		quest::DiagMatr quest_mat = conversion::eigen_to_diagmatr(orig_vector);

		// Check dimensions
		REQUIRE(quest_mat.numQubits == num_qubits);
		REQUIRE(quest_mat.numElems == dim);

		auto quest_as_eigen = conversion::diagmatr_to_eigen(quest_mat);
		check_vectors_equal(quest_as_eigen, orig_vector);

		// Clean up
		quest::destroyDiagMatr(quest_mat);
	}

	SECTION("Quest to Eigen conversion") {
		// Create a Quest matrix
		quest::DiagMatr quest_mat = quest::createDiagMatr(num_qubits);

		for (int i = 0; i < dim; ++i) {
			quest_mat.cpuElems[i] = orig_vector(i);
		}
		quest::syncDiagMatr(quest_mat);

		// Convert Quest to Eigen vector
		auto eigen_vec = conversion::diagmatr_to_eigen(quest_mat);

		// Check dimensions
		REQUIRE(eigen_vec.size() == dim);

		// Check individual elements
		check_vectors_equal(eigen_vec, orig_vector);

		// Modify Eigen vector and verify Quest matrix changes
		eigen_vec(0) = quest::qcomp(1.0, 2.0);
		check_complex_equal(quest_mat.cpuElems[0], quest::qcomp(1.0, 2.0));

		// Test diagonal matrix conversion
		auto diag_mat = conversion::diagmatr_to_diagonal(quest_mat);
		REQUIRE(diag_mat.rows() == dim);
		REQUIRE(diag_mat.cols() == dim);
		check_complex_equal(diag_mat.diagonal()(0), quest::qcomp(1.0, 2.0));

		// Clean up
		quest::destroyDiagMatr(quest_mat);
	}

	SECTION("Roundtrip conversion") {
		// Eigen -> Quest -> Eigen
		quest::DiagMatr quest_mat = conversion::eigen_to_diagmatr(orig_vector);
		auto eigen_vec = conversion::diagmatr_to_eigen(quest_mat);

		check_vectors_equal(eigen_vec, orig_vector);

		// Clean up
		quest::destroyDiagMatr(quest_mat);
	}
}

TEST_CASE_METHOD(QuestFixture,
                 "FullStateDiagMatr conversions",
                 "[conversion][dynamic-size]") {
	int const num_qubits = 3;
	int const dim = 1 << num_qubits;  // 2^n

	// Create a random vector of size 2^n
	Eigen::Vector<quest::qcomp, Eigen::Dynamic> orig_vector =
			test::support::random_complex_vector(dim, get_random_generator());

	SECTION("Eigen to Quest conversion") {
		// Convert Eigen to Quest
		quest::FullStateDiagMatr quest_mat =
				conversion::eigen_to_full_state_diag(orig_vector);

		// Check dimensions
		REQUIRE(quest_mat.numQubits == num_qubits);
		REQUIRE(quest_mat.numElems == dim);

		auto quest_as_eigen = conversion::full_state_diag_to_eigen(quest_mat);
		check_vectors_equal(quest_as_eigen, orig_vector);

		// Clean up
		quest::destroyFullStateDiagMatr(quest_mat);
	}

	SECTION("Quest to Eigen conversion") {
		// Create a Quest matrix
		quest::FullStateDiagMatr quest_mat = quest::createFullStateDiagMatr(num_qubits);

		for (int i = 0; i < dim; ++i) {
			quest_mat.cpuElems[i] = orig_vector(i);
		}
		quest::syncFullStateDiagMatr(quest_mat);

		// Convert Quest to Eigen vector
		auto eigen_vec = conversion::full_state_diag_to_eigen(quest_mat);

		// Check dimensions
		REQUIRE(eigen_vec.size() == dim);

		// Check individual elements
		check_vectors_equal(eigen_vec, orig_vector);

		// Modify Eigen vector and verify Quest matrix changes
		eigen_vec(0) = quest::qcomp(1.0, 2.0);
		check_complex_equal(quest_mat.cpuElems[0], quest::qcomp(1.0, 2.0));

		// Test diagonal matrix conversion
		auto diag_mat = conversion::full_state_diag_to_diagonal(quest_mat);
		REQUIRE(diag_mat.rows() == dim);
		REQUIRE(diag_mat.cols() == dim);
		check_complex_equal(diag_mat.diagonal()(0), quest::qcomp(1.0, 2.0));

		// Clean up
		quest::destroyFullStateDiagMatr(quest_mat);
	}

	SECTION("Roundtrip conversion") {
		// Eigen -> Quest -> Eigen
		quest::FullStateDiagMatr quest_mat =
				conversion::eigen_to_full_state_diag(orig_vector);
		auto eigen_vec = conversion::full_state_diag_to_eigen(quest_mat);

		check_vectors_equal(eigen_vec, orig_vector);

		// Clean up
		quest::destroyFullStateDiagMatr(quest_mat);
	}
}
