// test_conversion.cpp
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_templated.hpp>

#include <complex>
#include <random>

// Include Quest and Eigen
#include "config/eigen.hpp"
#include <Eigen/Dense>

// Import modules
import conversion;
import quest;

using Catch::Matchers::WithinRel;

// Custom matcher for complex numbers
template <typename T>
class ComplexWithinRel : public Catch::Matchers::MatcherBase<std::complex<T>> {
private:
    std::complex<T> m_target;
    double m_epsilon;

public:
    ComplexWithinRel(std::complex<T> target, double epsilon)
        : m_target(target), m_epsilon(epsilon) {}

    bool match(const std::complex<T>& value) const override {
        const auto relDiffRe = std::abs(value.real() - m_target.real()) / (std::abs(m_target.real()) + m_epsilon);
        const auto relDiffIm = std::abs(value.imag() - m_target.imag()) / (std::abs(m_target.imag()) + m_epsilon);
        return relDiffRe <= m_epsilon && relDiffIm <= m_epsilon;
    }

    std::string describe() const override {
        std::ostringstream ss;
        ss << "is within relative error " << m_epsilon << " of " << m_target;
        return ss.str();
    }
};

template <typename T>
ComplexWithinRel<T> ComplexWithinRelMatcher(std::complex<T> target, double epsilon = 1e-8) {
    return ComplexWithinRel<T>(target, epsilon);
}

// Helper function to seed and initialize a random generator
std::mt19937& get_random_generator() {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    return gen;
}

// Helper function to generate random complex values
quest::qcomp random_qcomp() {
    std::uniform_real_distribution<double> dist(-1.0, 1.0);
    auto& gen = get_random_generator();
    return quest::qcomp(dist(gen), dist(gen));
}

// Helper function to assert Eigen matrices are near equal
template <typename DerivedA, typename DerivedB>
void check_matrices_equal(const Eigen::MatrixBase<DerivedA>& a,
                         const Eigen::MatrixBase<DerivedB>& b,
                         double epsilon = 1e-12) {
    REQUIRE(a.rows() == b.rows());
    REQUIRE(a.cols() == b.cols());

    for (int i = 0; i < a.rows(); ++i) {
        for (int j = 0; j < a.cols(); ++j) {
            REQUIRE_THAT(a(i,j).real(), WithinRel(b(i,j).real(), epsilon));
            REQUIRE_THAT(a(i,j).imag(), WithinRel(b(i,j).imag(), epsilon));
        }
    }
}

// Helper function to check diagonal matrix equality
template <typename DerivedA, typename DerivedB>
void check_diagonal_matrices_equal(const Eigen::DiagonalBase<DerivedA>& a,
                                  const Eigen::DiagonalBase<DerivedB>& b,
                                  double epsilon = 1e-12) {
    REQUIRE(a.rows() == b.rows());
    REQUIRE(a.cols() == b.cols());

    for (int i = 0; i < a.rows(); ++i) {
        REQUIRE_THAT(a.diagonal()(i).real(), WithinRel(b.diagonal()(i).real(), epsilon));
        REQUIRE_THAT(a.diagonal()(i).imag(), WithinRel(b.diagonal()(i).imag(), epsilon));
    }
}

// Helper to check vector equality
template <typename DerivedA, typename DerivedB>
void check_vectors_equal(const Eigen::MatrixBase<DerivedA>& a,
                        const Eigen::MatrixBase<DerivedB>& b,
                        double epsilon = 1e-10) {
    REQUIRE(a.size() == b.size());

    for (int i = 0; i < a.size(); ++i) {
        REQUIRE_THAT(a(i).real(), WithinRel(b(i).real(), epsilon));
        REQUIRE_THAT(a(i).imag(), WithinRel(b(i).imag(), epsilon));
    }
}

// Initialize Quest environment for testing
struct QuestFixture {
};

// Initialize random number generator
TEST_CASE("Initialize random generator", "[conversion][init]") {
    get_random_generator();
}

TEST_CASE_METHOD(QuestFixture, "CompMatr1 conversions", "[conversion][fixed-size]") {
    // Create a random 2x2 matrix
    Eigen::Matrix<quest::qcomp, 2, 2> orig_matrix;
    orig_matrix << random_qcomp(), random_qcomp(),
                   random_qcomp(), random_qcomp();

    SECTION("Eigen to Quest conversion") {
        // Convert Eigen to Quest
        quest::CompMatr1 quest_mat = conversion::eigen_to_compmatr1(orig_matrix);

        // Check dimensions
        REQUIRE(quest_mat.numQubits == 1);
        REQUIRE(quest_mat.numRows == 2);

        // Check individual elements
        for (int i = 0; i < 2; ++i) {
            for (int j = 0; j < 2; ++j) {
                REQUIRE_THAT(quest_mat.elems[i][j], ComplexWithinRelMatcher(orig_matrix(i, j)));
            }
        }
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
        REQUIRE_THAT(quest_mat.elems[0][0], ComplexWithinRelMatcher(quest::qcomp(1.0, 2.0)));
    }

    SECTION("Roundtrip conversion") {
        // Eigen -> Quest -> Eigen
        quest::CompMatr1 quest_mat = conversion::eigen_to_compmatr1(orig_matrix);
        auto eigen_mat = conversion::compmatr1_to_eigen(quest_mat);

        check_matrices_equal(eigen_mat, orig_matrix);
    }
}

TEST_CASE_METHOD(QuestFixture, "CompMatr2 conversions", "[conversion][fixed-size]") {
    // Create a random 4x4 matrix
    Eigen::Matrix<quest::qcomp, 4, 4> orig_matrix;
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            orig_matrix(i, j) = random_qcomp();
        }
    }

    SECTION("Eigen to Quest conversion") {
        // Convert Eigen to Quest
        quest::CompMatr2 quest_mat = conversion::eigen_to_compmatr2(orig_matrix);

        // Check dimensions
        REQUIRE(quest_mat.numQubits == 2);
        REQUIRE(quest_mat.numRows == 4);

        // Check individual elements
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                REQUIRE_THAT(quest_mat.elems[i][j], ComplexWithinRelMatcher(orig_matrix(i, j)));
            }
        }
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
        REQUIRE_THAT(quest_mat.elems[0][0], ComplexWithinRelMatcher(quest::qcomp(1.0, 2.0)));
    }

    SECTION("Roundtrip conversion") {
        // Eigen -> Quest -> Eigen
        quest::CompMatr2 quest_mat = conversion::eigen_to_compmatr2(orig_matrix);
        auto eigen_mat = conversion::compmatr2_to_eigen(quest_mat);

        check_matrices_equal(eigen_mat, orig_matrix);
    }
}

TEST_CASE_METHOD(QuestFixture, "CompMatr conversions", "[conversion][dynamic-size]") {
    const int num_qubits = 3;
    const int dim = 1 << num_qubits; // 2^n

    // Create a random square matrix of size 2^n x 2^n
    Eigen::Matrix<quest::qcomp, Eigen::Dynamic, Eigen::Dynamic> orig_matrix(dim, dim);
    for (int i = 0; i < dim; ++i) {
        for (int j = 0; j < dim; ++j) {
            orig_matrix(i, j) = random_qcomp();
        }
    }

    SECTION("Eigen to Quest conversion") {
        // Convert Eigen to Quest
        quest::CompMatr quest_mat = conversion::eigen_to_compmatr(orig_matrix);

        // Check dimensions
        REQUIRE(quest_mat.numQubits == num_qubits);
        REQUIRE(quest_mat.numRows == dim);

        // Check individual elements
        for (int i = 0; i < dim; ++i) {
            for (int j = 0; j < dim; ++j) {
                REQUIRE_THAT(quest_mat.cpuElems[i][j], ComplexWithinRelMatcher(orig_matrix(i, j)));
            }
        }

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
        REQUIRE_THAT(quest_mat.cpuElems[0][0], ComplexWithinRelMatcher(quest::qcomp(1.0, 2.0)));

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

TEST_CASE_METHOD(QuestFixture, "DiagMatr1 conversions", "[conversion][fixed-size]") {
    // Create a random 2-element vector
    Eigen::Vector<quest::qcomp, 2> orig_vector;
    orig_vector << random_qcomp(), random_qcomp();

    SECTION("Eigen to Quest conversion") {
        // Convert Eigen to Quest
        quest::DiagMatr1 quest_mat = conversion::eigen_to_diagmatr1(orig_vector);

        // Check dimensions
        REQUIRE(quest_mat.numQubits == 1);
        REQUIRE(quest_mat.numElems == 2);

        // Check individual elements
        for (int i = 0; i < 2; ++i) {
            REQUIRE_THAT(quest_mat.elems[i], ComplexWithinRelMatcher(orig_vector(i)));
        }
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
        REQUIRE_THAT(quest_mat.elems[0], ComplexWithinRelMatcher(quest::qcomp(1.0, 2.0)));

        // Test diagonal matrix conversion
        auto diag_mat = conversion::diagmatr1_to_diagonal(quest_mat);
        REQUIRE(diag_mat.rows() == 2);
        REQUIRE(diag_mat.cols() == 2);
        REQUIRE_THAT(diag_mat.diagonal()(0), ComplexWithinRelMatcher(quest::qcomp(1.0, 2.0)));
        REQUIRE_THAT(diag_mat.diagonal()(1), ComplexWithinRelMatcher(orig_vector(1)));
    }

    SECTION("Roundtrip conversion") {
        // Eigen -> Quest -> Eigen
        quest::DiagMatr1 quest_mat = conversion::eigen_to_diagmatr1(orig_vector);
        auto eigen_vec = conversion::diagmatr1_to_eigen(quest_mat);

        check_vectors_equal(eigen_vec, orig_vector);
    }
}

TEST_CASE_METHOD(QuestFixture, "DiagMatr2 conversions", "[conversion][fixed-size]") {
    // Create a random 4-element vector
    Eigen::Vector<quest::qcomp, 4> orig_vector;
    orig_vector << random_qcomp(), random_qcomp(), random_qcomp(), random_qcomp();

    SECTION("Eigen to Quest conversion") {
        // Convert Eigen to Quest
        quest::DiagMatr2 quest_mat = conversion::eigen_to_diagmatr2(orig_vector);

        // Check dimensions
        REQUIRE(quest_mat.numQubits == 2);
        REQUIRE(quest_mat.numElems == 4);

        // Check individual elements
        for (int i = 0; i < 4; ++i) {
            REQUIRE_THAT(quest_mat.elems[i], ComplexWithinRelMatcher(orig_vector(i)));
        }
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
        REQUIRE_THAT(quest_mat.elems[0], ComplexWithinRelMatcher(quest::qcomp(1.0, 2.0)));

        // Test diagonal matrix conversion
        auto diag_mat = conversion::diagmatr2_to_diagonal(quest_mat);
        REQUIRE(diag_mat.rows() == 4);
        REQUIRE(diag_mat.cols() == 4);
        REQUIRE_THAT(diag_mat.diagonal()(0), ComplexWithinRelMatcher(quest::qcomp(1.0, 2.0)));
    }

    SECTION("Roundtrip conversion") {
        // Eigen -> Quest -> Eigen
        quest::DiagMatr2 quest_mat = conversion::eigen_to_diagmatr2(orig_vector);
        auto eigen_vec = conversion::diagmatr2_to_eigen(quest_mat);

        check_vectors_equal(eigen_vec, orig_vector);
    }
}

TEST_CASE_METHOD(QuestFixture, "DiagMatr conversions", "[conversion][dynamic-size]") {
    const int num_qubits = 3;
    const int dim = 1 << num_qubits; // 2^n

    // Create a random vector of size 2^n
    Eigen::Vector<quest::qcomp, Eigen::Dynamic> orig_vector(dim);
    for (int i = 0; i < dim; ++i) {
        orig_vector(i) = random_qcomp();
    }

    SECTION("Eigen to Quest conversion") {
        // Convert Eigen to Quest
        quest::DiagMatr quest_mat = conversion::eigen_to_diagmatr(orig_vector);

        // Check dimensions
        REQUIRE(quest_mat.numQubits == num_qubits);
        REQUIRE(quest_mat.numElems == dim);

        // Check individual elements
        for (int i = 0; i < dim; ++i) {
            REQUIRE_THAT(quest_mat.cpuElems[i], ComplexWithinRelMatcher(orig_vector(i)));
        }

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
        REQUIRE_THAT(quest_mat.cpuElems[0], ComplexWithinRelMatcher(quest::qcomp(1.0, 2.0)));

        // Test diagonal matrix conversion
        auto diag_mat = conversion::diagmatr_to_diagonal(quest_mat);
        REQUIRE(diag_mat.rows() == dim);
        REQUIRE(diag_mat.cols() == dim);
        REQUIRE_THAT(diag_mat.diagonal()(0), ComplexWithinRelMatcher(quest::qcomp(1.0, 2.0)));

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

TEST_CASE_METHOD(QuestFixture, "FullStateDiagMatr conversions", "[conversion][dynamic-size]") {
    const int num_qubits = 3;
    const int dim = 1 << num_qubits; // 2^n

    // Create a random vector of size 2^n
    Eigen::Vector<quest::qcomp, Eigen::Dynamic> orig_vector(dim);
    for (int i = 0; i < dim; ++i) {
        orig_vector(i) = random_qcomp();
    }

    SECTION("Eigen to Quest conversion") {
        // Convert Eigen to Quest
        quest::FullStateDiagMatr quest_mat = conversion::eigen_to_fullstatediagmatr(orig_vector);

        // Check dimensions
        REQUIRE(quest_mat.numQubits == num_qubits);
        REQUIRE(quest_mat.numElems == dim);

        // Check individual elements
        for (int i = 0; i < dim; ++i) {
            REQUIRE_THAT(quest_mat.cpuElems[i], ComplexWithinRelMatcher(orig_vector(i)));
        }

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
        auto eigen_vec = conversion::fullstatediagmatr_to_eigen(quest_mat);

        // Check dimensions
        REQUIRE(eigen_vec.size() == dim);

        // Check individual elements
        check_vectors_equal(eigen_vec, orig_vector);

        // Modify Eigen vector and verify Quest matrix changes
        eigen_vec(0) = quest::qcomp(1.0, 2.0);
        REQUIRE_THAT(quest_mat.cpuElems[0], ComplexWithinRelMatcher(quest::qcomp(1.0, 2.0)));

        // Test diagonal matrix conversion
        auto diag_mat = conversion::fullstatediagmatr_to_diagonal(quest_mat);
        REQUIRE(diag_mat.rows() == dim);
        REQUIRE(diag_mat.cols() == dim);
        REQUIRE_THAT(diag_mat.diagonal()(0), ComplexWithinRelMatcher(quest::qcomp(1.0, 2.0)));

        // Clean up
        quest::destroyFullStateDiagMatr(quest_mat);
    }

    SECTION("Roundtrip conversion") {
        // Eigen -> Quest -> Eigen
        quest::FullStateDiagMatr quest_mat = conversion::eigen_to_fullstatediagmatr(orig_vector);
        auto eigen_vec = conversion::fullstatediagmatr_to_eigen(quest_mat);

        check_vectors_equal(eigen_vec, orig_vector);

        // Clean up
        quest::destroyFullStateDiagMatr(quest_mat);
    }
}