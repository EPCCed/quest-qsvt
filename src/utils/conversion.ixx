//
// Created by Erich Essmann on 20/02/2025.
//
module;
#include "config/eigen.hpp"

#include <Eigen/Dense>

export module conversion;
import quest;

export namespace conversion {
/*--------------------------------------------------
 | Fixed-size: CompMatr1 (2x2)
 *--------------------------------------------------*/

auto compmatr1_to_eigen(quest::CompMatr1& quest_mat)
    -> Eigen::Map<Eigen::Matrix<quest::qcomp, 2, 2, Eigen::RowMajor>>;
auto compmatr1_to_eigen(quest::CompMatr1 const& quest_mat)
    -> Eigen::Map<Eigen::Matrix<quest::qcomp, 2, 2, Eigen::RowMajor> const>;
auto eigen_to_compmatr1(Eigen::Ref<const Eigen::Matrix<quest::qcomp, 2, 2>> eigen_mat)
    -> quest::CompMatr1;

/*--------------------------------------------------
 | Fixed-size: CompMatr2 (4x4)
 *--------------------------------------------------*/

auto compmatr2_to_eigen(quest::CompMatr2& quest_mat)
    -> Eigen::Map<Eigen::Matrix<quest::qcomp, 4, 4, Eigen::RowMajor>>;
auto compmatr2_to_eigen(quest::CompMatr2 const& quest_mat)
    -> Eigen::Map<Eigen::Matrix<quest::qcomp, 4, 4, Eigen::RowMajor> const>;
auto eigen_to_compmatr2(Eigen::Ref<const Eigen::Matrix<quest::qcomp, 4, 4>> eigen_mat)
    -> quest::CompMatr2;

/*--------------------------------------------------
 | Dynamic-size: CompMatr
 *--------------------------------------------------*/
auto compmatr_to_eigen(quest::CompMatr& quest_mat) -> Eigen::Map<
    Eigen::Matrix<quest::qcomp, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>>;
auto compmatr_to_eigen(quest::CompMatr const& quest_mat)
    -> Eigen::Map<Eigen::Matrix<quest::qcomp,
                         Eigen::Dynamic,
                         Eigen::Dynamic,
                         Eigen::RowMajor> const>;
auto eigen_to_compmatr(
    Eigen::Ref<const Eigen::Matrix<quest::qcomp, Eigen::Dynamic, Eigen::Dynamic>> eigen_mat)
    -> quest::CompMatr;

/*--------------------------------------------------
 | Fixed-size: DiagMatr1 (2x1)
 *--------------------------------------------------*/

using DiagonalMatrix2c = Eigen::DiagonalMatrix<quest::qcomp, 2>;

auto diagmatr1_to_eigen(quest::DiagMatr1& quest_mat)
    -> Eigen::Map<Eigen::Vector<quest::qcomp, 2>>;
auto diagmatr1_to_eigen(quest::DiagMatr1 const& quest_mat)
    -> Eigen::Map<const Eigen::Vector<quest::qcomp, 2>>;
auto diagmatr1_to_diagonal(quest::DiagMatr1& quest_mat) -> DiagonalMatrix2c;
auto diagmatr1_to_diagonal(quest::DiagMatr1 const& quest_mat) -> DiagonalMatrix2c;
auto eigen_to_diagmatr1(Eigen::Ref<const Eigen::Vector<quest::qcomp, 2>> eigen_vec)
    -> quest::DiagMatr1;

/*--------------------------------------------------
 | Fixed-size: DiagMatr2 (4x1)
 *--------------------------------------------------*/

using DiagonalMatrix4c = Eigen::DiagonalMatrix<quest::qcomp, 4>;

auto diagmatr2_to_eigen(quest::DiagMatr2& quest_mat)
    -> Eigen::Map<Eigen::Vector<quest::qcomp, 4>>;
auto diagmatr2_to_eigen(quest::DiagMatr2 const& quest_mat)
    -> Eigen::Map<const Eigen::Vector<quest::qcomp, 4>>;
auto diagmatr2_to_diagonal(quest::DiagMatr2& quest_mat) -> DiagonalMatrix4c;
auto diagmatr2_to_diagonal(quest::DiagMatr2 const& quest_mat) -> DiagonalMatrix4c;
auto eigen_to_diagmatr2(Eigen::Ref<const Eigen::Vector<quest::qcomp, 4>> eigen_vec)
    -> quest::DiagMatr2;

/*--------------------------------------------------
 | Dynamic-size: DiagMatr
 *--------------------------------------------------*/

using DiagonalMatrixXc = Eigen::DiagonalMatrix<quest::qcomp, Eigen::Dynamic>;

auto diagmatr_to_eigen(quest::DiagMatr& quest_mat)
    -> Eigen::Map<Eigen::Vector<quest::qcomp, Eigen::Dynamic>>;
auto diagmatr_to_eigen(quest::DiagMatr const& quest_mat)
    -> Eigen::Map<const Eigen::Vector<quest::qcomp, Eigen::Dynamic>>;
auto diagmatr_to_diagonal(quest::DiagMatr& quest_mat) -> DiagonalMatrixXc;
auto diagmatr_to_diagonal(quest::DiagMatr const& quest_mat) -> DiagonalMatrixXc;
auto eigen_to_diagmatr(
    Eigen::Ref<const Eigen::Vector<quest::qcomp, Eigen::Dynamic>> eigen_vec)
    -> quest::DiagMatr;

/*--------------------------------------------------
 | Dynamic-size: FullStateDiagMatr
 *--------------------------------------------------*/

auto fullstatediagmatr_to_eigen(quest::FullStateDiagMatr& quest_mat)
    -> Eigen::Map<Eigen::Vector<quest::qcomp, Eigen::Dynamic>>;
auto fullstatediagmatr_to_eigen(quest::FullStateDiagMatr const& quest_mat)
    -> Eigen::Map<const Eigen::Vector<quest::qcomp, Eigen::Dynamic>>;
auto fullstatediagmatr_to_diagonal(quest::FullStateDiagMatr& quest_mat)
    -> DiagonalMatrixXc;
auto fullstatediagmatr_to_diagonal(quest::FullStateDiagMatr const& quest_mat)
    -> DiagonalMatrixXc;
auto eigen_to_fullstatediagmatr(
    Eigen::Ref<const Eigen::Vector<quest::qcomp, Eigen::Dynamic>> eigen_vec)
    -> quest::FullStateDiagMatr;

}  // namespace conversion