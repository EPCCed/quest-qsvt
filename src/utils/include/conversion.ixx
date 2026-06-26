//
// Created by Erich Essmann on 20/02/2025.
//
module;
#include "config/eigen.hpp"

#include <Eigen/Dense>

export module conversion;
import quest;

/**
 * @brief Namespace for conversion utilities between QuEST and Eigen library
 * types
 *
 * This namespace provides functions to convert between QuEST's matrix
 * representations and Eigen's matrix and vector types. This enables seamless
 * integration between QuEST's quantum simulation capabilities and Eigen's
 * powerful linear algebra operations.
 */
export namespace conversion {

/*--------------------------------------------------
 | Fixed-size: CompMatr1 (2x2)
 *--------------------------------------------------*/

/**
 * @brief Converts a QuEST 2x2 complex matrix to an Eigen matrix (mutable
 * version)
 *
 * @param quest_mat Reference to a QuEST CompMatr1 (2x2 complex matrix)
 * @return Eigen::Map<Eigen::Matrix<qcomp, 2, 2, Eigen::RowMajor>> Mapped Eigen
 * matrix
 */
auto compmatr1_to_eigen(quest::CompMatr1& quest_mat)
		-> Eigen::Map<Eigen::Matrix<quest::qcomp, 2, 2, Eigen::RowMajor>>;

/**
 * @brief Converts a QuEST 2x2 complex matrix to an Eigen matrix (const version)
 *
 * @param quest_mat Const reference to a QuEST CompMatr1 (2x2 complex matrix)
 * @return Eigen::Map<Eigen::Matrix<qcomp, 2, 2, Eigen::RowMajor> const> Mapped
 * const Eigen matrix
 */
auto compmatr1_to_eigen(quest::CompMatr1 const& quest_mat)
		-> Eigen::Map<Eigen::Matrix<quest::qcomp, 2, 2, Eigen::RowMajor> const>;

/**
 * @brief Converts an Eigen 2x2 complex matrix to a QuEST matrix
 *
 * @param eigen_mat Eigen 2x2 complex matrix reference
 * @return CompMatr1 New QuEST 2x2 complex matrix
 */
auto eigen_to_compmatr1(Eigen::Ref<Eigen::Matrix<quest::qcomp, 2, 2> const> eigen_mat)
		-> quest::CompMatr1;

/*--------------------------------------------------
 | Fixed-size: CompMatr2 (4x4)
 *--------------------------------------------------*/

/**
 * @brief Converts a QuEST 4x4 complex matrix to an Eigen matrix (mutable
 * version)
 *
 * @param quest_mat Reference to a QuEST CompMatr2 (4x4 complex matrix)
 * @return Eigen::Map<Eigen::Matrix<qcomp, 4, 4, Eigen::RowMajor>> Mapped Eigen
 * matrix
 */
auto compmatr2_to_eigen(quest::CompMatr2& quest_mat)
		-> Eigen::Map<Eigen::Matrix<quest::qcomp, 4, 4, Eigen::RowMajor>>;

/**
 * @brief Converts a QuEST 4x4 complex matrix to an Eigen matrix (const version)
 *
 * @param quest_mat Const reference to a QuEST CompMatr2 (4x4 complex matrix)
 * @return Eigen::Map<Eigen::Matrix<qcomp, 4, 4, Eigen::RowMajor> const> Mapped
 * const Eigen matrix
 */
auto compmatr2_to_eigen(quest::CompMatr2 const& quest_mat)
		-> Eigen::Map<Eigen::Matrix<quest::qcomp, 4, 4, Eigen::RowMajor> const>;

/**
 * @brief Converts an Eigen 4x4 complex matrix to a QuEST matrix
 *
 * @param eigen_mat Eigen 4x4 complex matrix reference
 * @return CompMatr2 New QuEST 4x4 complex matrix
 */
auto eigen_to_compmatr2(Eigen::Ref<Eigen::Matrix<quest::qcomp, 4, 4> const> eigen_mat)
		-> quest::CompMatr2;

/*--------------------------------------------------
 | Dynamic-size: CompMatr
 *--------------------------------------------------*/

/**
 * @brief Converts a QuEST dynamic-size complex matrix to an Eigen matrix
 * (mutable version)
 *
 * @param quest_mat Reference to a QuEST CompMatr (dynamic-size complex matrix)
 * @return Eigen::Map<Eigen::Matrix<qcomp, Eigen::Dynamic, Eigen::Dynamic,
 * Eigen::RowMajor>> Mapped Eigen matrix with dynamic size
 */
auto compmatr_to_eigen(quest::CompMatr& quest_mat) -> Eigen::Map<
		Eigen::Matrix<quest::qcomp, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>>;

/**
 * @brief Converts a QuEST dynamic-size complex matrix to an Eigen matrix (const
 * version)
 *
 * @param quest_mat Const reference to a QuEST CompMatr (dynamic-size complex
 * matrix)
 * @return Eigen::Map<Eigen::Matrix<qcomp, Eigen::Dynamic, Eigen::Dynamic,
 * Eigen::RowMajor> const> Mapped const Eigen matrix with dynamic size
 */
auto compmatr_to_eigen(quest::CompMatr const& quest_mat) -> Eigen::Map<
		Eigen::
				Matrix<quest::qcomp, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor> const>;

/**
 * @brief Converts an Eigen dynamic-size complex matrix to a QuEST matrix
 *
 * @param eigen_mat Eigen dynamic-size complex matrix reference
 * @return CompMatr New QuEST dynamic-size complex matrix
 */
auto eigen_to_compmatr(
		Eigen::Ref<Eigen::Matrix<quest::qcomp, Eigen::Dynamic, Eigen::Dynamic> const>
				eigen_mat) -> quest::CompMatr;

/*--------------------------------------------------
 | Fixed-size: DiagMatr1 (2x1)
 *--------------------------------------------------*/

/**
 * @brief Type alias for 2x2 diagonal complex matrix in Eigen
 */
using DiagonalMatrix2c = Eigen::DiagonalMatrix<quest::qcomp, 2>;

/**
 * @brief Converts a QuEST 2-element diagonal matrix to an Eigen vector (mutable
 * version)
 *
 * @param quest_mat Reference to a QuEST DiagMatr1 (2-element diagonal matrix)
 * @return Eigen::Map<Eigen::Vector<qcomp, 2>> Mapped Eigen vector
 */
auto diagmatr1_to_eigen(quest::DiagMatr1& quest_mat)
		-> Eigen::Map<Eigen::Vector<quest::qcomp, 2>>;

/**
 * @brief Converts a QuEST 2-element diagonal matrix to an Eigen vector (const
 * version)
 *
 * @param quest_mat Const reference to a QuEST DiagMatr1 (2-element diagonal
 * matrix)
 * @return Eigen::Map<const Eigen::Vector<qcomp, 2>> Mapped const Eigen vector
 */
auto diagmatr1_to_eigen(quest::DiagMatr1 const& quest_mat)
		-> Eigen::Map<Eigen::Vector<quest::qcomp, 2> const>;

/**
 * @brief Converts a QuEST 2-element diagonal matrix to an Eigen diagonal matrix
 * (mutable version)
 *
 * @param quest_mat Reference to a QuEST DiagMatr1 (2-element diagonal matrix)
 * @return DiagonalMatrix2c Eigen 2x2 diagonal matrix
 */
auto diagmatr1_to_diagonal(quest::DiagMatr1& quest_mat) -> DiagonalMatrix2c;

/**
 * @brief Converts a QuEST 2-element diagonal matrix to an Eigen diagonal matrix
 * (const version)
 *
 * @param quest_mat Const reference to a QuEST DiagMatr1 (2-element diagonal
 * matrix)
 * @return DiagonalMatrix2c Eigen 2x2 diagonal matrix
 */
auto diagmatr1_to_diagonal(quest::DiagMatr1 const& quest_mat) -> DiagonalMatrix2c;

/**
 * @brief Converts an Eigen 2-element vector to a QuEST diagonal matrix
 *
 * @param eigen_vec Eigen 2-element complex vector reference
 * @return DiagMatr1 New QuEST 2-element diagonal matrix
 */
auto eigen_to_diagmatr1(Eigen::Ref<Eigen::Vector<quest::qcomp, 2> const> eigen_vec)
		-> quest::DiagMatr1;

/*--------------------------------------------------
 | Fixed-size: DiagMatr2 (4x1)
 *--------------------------------------------------*/

/**
 * @brief Type alias for 4x4 diagonal complex matrix in Eigen
 */
using DiagonalMatrix4c = Eigen::DiagonalMatrix<quest::qcomp, 4>;

/**
 * @brief Converts a QuEST 4-element diagonal matrix to an Eigen vector (mutable
 * version)
 *
 * @param quest_mat Reference to a QuEST DiagMatr2 (4-element diagonal matrix)
 * @return Eigen::Map<Eigen::Vector<qcomp, 4>> Mapped Eigen vector
 */
auto diagmatr2_to_eigen(quest::DiagMatr2& quest_mat)
		-> Eigen::Map<Eigen::Vector<quest::qcomp, 4>>;

/**
 * @brief Converts a QuEST 4-element diagonal matrix to an Eigen vector (const
 * version)
 *
 * @param quest_mat Const reference to a QuEST DiagMatr2 (4-element diagonal
 * matrix)
 * @return Eigen::Map<const Eigen::Vector<qcomp, 4>> Mapped const Eigen vector
 */
auto diagmatr2_to_eigen(quest::DiagMatr2 const& quest_mat)
		-> Eigen::Map<Eigen::Vector<quest::qcomp, 4> const>;

/**
 * @brief Converts a QuEST 4-element diagonal matrix to an Eigen diagonal matrix
 * (mutable version)
 *
 * @param quest_mat Reference to a QuEST DiagMatr2 (4-element diagonal matrix)
 * @return DiagonalMatrix4c Eigen 4x4 diagonal matrix
 */
auto diagmatr2_to_diagonal(quest::DiagMatr2& quest_mat) -> DiagonalMatrix4c;

/**
 * @brief Converts a QuEST 4-element diagonal matrix to an Eigen diagonal matrix
 * (const version)
 *
 * @param quest_mat Const reference to a QuEST DiagMatr2 (4-element diagonal
 * matrix)
 * @return DiagonalMatrix4c Eigen 4x4 diagonal matrix
 */
auto diagmatr2_to_diagonal(quest::DiagMatr2 const& quest_mat) -> DiagonalMatrix4c;

/**
 * @brief Converts an Eigen 4-element vector to a QuEST diagonal matrix
 *
 * @param eigen_vec Eigen 4-element complex vector reference
 * @return DiagMatr2 New QuEST 4-element diagonal matrix
 */
auto eigen_to_diagmatr2(Eigen::Ref<Eigen::Vector<quest::qcomp, 4> const> eigen_vec)
		-> quest::DiagMatr2;

/*--------------------------------------------------
 | Dynamic-size: DiagMatr
 *--------------------------------------------------*/

/**
 * @brief Type alias for dynamic-size diagonal complex matrix in Eigen
 */
using DiagonalMatrixXc = Eigen::DiagonalMatrix<quest::qcomp, Eigen::Dynamic>;

/**
 * @brief Converts a QuEST dynamic-size diagonal matrix to an Eigen vector
 * (mutable version)
 *
 * @param quest_mat Reference to a QuEST DiagMatr (dynamic-size diagonal matrix)
 * @return Eigen::Map<Eigen::Vector<qcomp, Eigen::Dynamic>> Mapped Eigen vector
 * with dynamic size
 */
auto diagmatr_to_eigen(quest::DiagMatr& quest_mat)
		-> Eigen::Map<Eigen::Vector<quest::qcomp, Eigen::Dynamic>>;

/**
 * @brief Converts a QuEST dynamic-size diagonal matrix to an Eigen vector
 * (const version)
 *
 * @param quest_mat Const reference to a QuEST DiagMatr (dynamic-size diagonal
 * matrix)
 * @return Eigen::Map<const Eigen::Vector<qcomp, Eigen::Dynamic>> Mapped const
 * Eigen vector with dynamic size
 */
auto diagmatr_to_eigen(quest::DiagMatr const& quest_mat)
		-> Eigen::Map<Eigen::Vector<quest::qcomp, Eigen::Dynamic> const>;

/**
 * @brief Converts a QuEST dynamic-size diagonal matrix to an Eigen diagonal
 * matrix (mutable version)
 *
 * @param quest_mat Reference to a QuEST DiagMatr (dynamic-size diagonal matrix)
 * @return DiagonalMatrixXc Eigen dynamic-size diagonal matrix
 */
auto diagmatr_to_diagonal(quest::DiagMatr& quest_mat) -> DiagonalMatrixXc;

/**
 * @brief Converts a QuEST dynamic-size diagonal matrix to an Eigen diagonal
 * matrix (const version)
 *
 * @param quest_mat Const reference to a QuEST DiagMatr (dynamic-size diagonal
 * matrix)
 * @return DiagonalMatrixXc Eigen dynamic-size diagonal matrix
 */
auto diagmatr_to_diagonal(quest::DiagMatr const& quest_mat) -> DiagonalMatrixXc;

/**
 * @brief Converts an Eigen dynamic-size vector to a QuEST diagonal matrix
 *
 * @param eigen_vec Eigen dynamic-size complex vector reference
 * @return DiagMatr New QuEST dynamic-size diagonal matrix
 */
auto eigen_to_diagmatr(
		Eigen::Ref<Eigen::Vector<quest::qcomp, Eigen::Dynamic> const> eigen_vec)
		-> quest::DiagMatr;

/*--------------------------------------------------
 | Dynamic-size: FullStateDiagMatr
 *--------------------------------------------------*/

/**
 * @brief Converts a QuEST full state diagonal matrix to an Eigen vector
 * (mutable version)
 *
 * @param quest_mat Reference to a QuEST FullStateDiagMatr
 * @return Eigen::Map<Eigen::Vector<qcomp, Eigen::Dynamic>> Mapped Eigen vector
 * with dynamic size
 */
auto full_state_diag_to_eigen(quest::FullStateDiagMatr& quest_mat)
		-> Eigen::Map<Eigen::Vector<quest::qcomp, Eigen::Dynamic>>;

/**
 * @brief Converts a QuEST full state diagonal matrix to an Eigen vector (const
 * version)
 *
 * @param quest_mat Const reference to a QuEST FullStateDiagMatr
 * @return Eigen::Map<const Eigen::Vector<qcomp, Eigen::Dynamic>> Mapped const
 * Eigen vector with dynamic size
 */
auto full_state_diag_to_eigen(quest::FullStateDiagMatr const& quest_mat)
		-> Eigen::Map<Eigen::Vector<quest::qcomp, Eigen::Dynamic> const>;

/**
 * @brief Converts a QuEST full state diagonal matrix to an Eigen diagonal
 * matrix (mutable version)
 *
 * @param quest_mat Reference to a QuEST FullStateDiagMatr
 * @return DiagonalMatrixXc Eigen dynamic-size diagonal matrix
 */
auto full_state_diag_to_diagonal(quest::FullStateDiagMatr& quest_mat)
		-> DiagonalMatrixXc;

/**
 * @brief Converts a QuEST full state diagonal matrix to an Eigen diagonal
 * matrix (const version)
 *
 * @param quest_mat Const reference to a QuEST FullStateDiagMatr
 * @return DiagonalMatrixXc Eigen dynamic-size diagonal matrix
 */
auto full_state_diag_to_diagonal(quest::FullStateDiagMatr const& quest_mat)
		-> DiagonalMatrixXc;

/**
 * @brief Converts an Eigen dynamic-size vector to a QuEST full state diagonal
 * matrix
 *
 * @param eigen_vec Eigen dynamic-size complex vector reference
 * @return FullStateDiagMatr New QuEST full state diagonal matrix
 */
auto eigen_to_full_state_diag(
		Eigen::Ref<Eigen::Vector<quest::qcomp, Eigen::Dynamic> const> eigen_vec)
		-> quest::FullStateDiagMatr;

}  // namespace conversion