//
// Created by Erich Essmann on 20/02/2025.
//
#pragma once

#include "config/eigen.hpp"

#include <Eigen/Dense>
#include <quest.h>

namespace conversion {
/*--------------------------------------------------
 | Fixed-size: CompMatr1 (2x2)
 *--------------------------------------------------*/

auto compmatr1_to_eigen(CompMatr1& quest_mat)
    -> Eigen::Map<Eigen::Matrix<qcomp, 2, 2, Eigen::RowMajor>>;
auto compmatr1_to_eigen(CompMatr1 const& quest_mat)
    -> Eigen::Map<Eigen::Matrix<qcomp, 2, 2, Eigen::RowMajor> const>;
auto eigen_to_compmatr1(Eigen::Ref<const Eigen::Matrix<qcomp, 2, 2>> eigen_mat)
    -> CompMatr1;

/*--------------------------------------------------
 | Fixed-size: CompMatr2 (4x4)
 *--------------------------------------------------*/

auto compmatr2_to_eigen(CompMatr2& quest_mat)
    -> Eigen::Map<Eigen::Matrix<qcomp, 4, 4, Eigen::RowMajor>>;
auto compmatr2_to_eigen(CompMatr2 const& quest_mat)
    -> Eigen::Map<Eigen::Matrix<qcomp, 4, 4, Eigen::RowMajor> const>;
auto eigen_to_compmatr2(Eigen::Ref<const Eigen::Matrix<qcomp, 4, 4>> eigen_mat)
    -> CompMatr2;

/*--------------------------------------------------
 | Dynamic-size: CompMatr
 *--------------------------------------------------*/
auto compmatr_to_eigen(CompMatr& quest_mat) -> Eigen::Map<
    Eigen::Matrix<qcomp, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>>;
auto compmatr_to_eigen(CompMatr const& quest_mat)
    -> Eigen::Map<Eigen::Matrix<qcomp,
                         Eigen::Dynamic,
                         Eigen::Dynamic,
                         Eigen::RowMajor> const>;
auto eigen_to_compmatr(
    Eigen::Ref<const Eigen::Matrix<qcomp, Eigen::Dynamic, Eigen::Dynamic>> eigen_mat)
    -> CompMatr;

/*--------------------------------------------------
 | Fixed-size: DiagMatr1 (2x1)
 *--------------------------------------------------*/

using DiagonalMatrix2c = Eigen::DiagonalMatrix<qcomp, 2>;

auto diagmatr1_to_eigen(DiagMatr1& quest_mat)
    -> Eigen::Map<Eigen::Vector<qcomp, 2>>;
auto diagmatr1_to_eigen(DiagMatr1 const& quest_mat)
    -> Eigen::Map<const Eigen::Vector<qcomp, 2>>;
auto diagmatr1_to_diagonal(DiagMatr1& quest_mat) -> DiagonalMatrix2c;
auto diagmatr1_to_diagonal(DiagMatr1 const& quest_mat) -> DiagonalMatrix2c;
auto eigen_to_diagmatr1(Eigen::Ref<const Eigen::Vector<qcomp, 2>> eigen_vec)
    -> DiagMatr1;

/*--------------------------------------------------
 | Fixed-size: DiagMatr2 (4x1)
 *--------------------------------------------------*/

using DiagonalMatrix4c = Eigen::DiagonalMatrix<qcomp, 4>;

auto diagmatr2_to_eigen(DiagMatr2& quest_mat)
    -> Eigen::Map<Eigen::Vector<qcomp, 4>>;
auto diagmatr2_to_eigen(DiagMatr2 const& quest_mat)
    -> Eigen::Map<const Eigen::Vector<qcomp, 4>>;
auto diagmatr2_to_diagonal(DiagMatr2& quest_mat) -> DiagonalMatrix4c;
auto diagmatr2_to_diagonal(DiagMatr2 const& quest_mat) -> DiagonalMatrix4c;
auto eigen_to_diagmatr2(Eigen::Ref<const Eigen::Vector<qcomp, 4>> eigen_vec)
    -> DiagMatr2;

/*--------------------------------------------------
 | Dynamic-size: DiagMatr
 *--------------------------------------------------*/

using DiagonalMatrixXc = Eigen::DiagonalMatrix<qcomp, Eigen::Dynamic>;

auto diagmatr_to_eigen(DiagMatr& quest_mat)
    -> Eigen::Map<Eigen::Vector<qcomp, Eigen::Dynamic>>;
auto diagmatr_to_eigen(DiagMatr const& quest_mat)
    -> Eigen::Map<const Eigen::Vector<qcomp, Eigen::Dynamic>>;
auto diagmatr_to_diagonal(DiagMatr& quest_mat) -> DiagonalMatrixXc;
auto diagmatr_to_diagonal(DiagMatr const& quest_mat) -> DiagonalMatrixXc;
auto eigen_to_diagmatr(
    Eigen::Ref<const Eigen::Vector<qcomp, Eigen::Dynamic>> eigen_vec)
    -> DiagMatr;

/*--------------------------------------------------
 | Dynamic-size: FullStateDiagMatr
 *--------------------------------------------------*/

auto fullstatediagmatr_to_eigen(FullStateDiagMatr& quest_mat)
    -> Eigen::Map<Eigen::Vector<qcomp, Eigen::Dynamic>>;
auto fullstatediagmatr_to_eigen(FullStateDiagMatr const& quest_mat)
    -> Eigen::Map<const Eigen::Vector<qcomp, Eigen::Dynamic>>;
auto fullstatediagmatr_to_diagonal(FullStateDiagMatr& quest_mat)
    -> DiagonalMatrixXc;
auto fullstatediagmatr_to_diagonal(FullStateDiagMatr const& quest_mat)
    -> DiagonalMatrixXc;
auto eigen_to_fullstatediagmatr(
    Eigen::Ref<const Eigen::Vector<qcomp, Eigen::Dynamic>> eigen_vec)
    -> FullStateDiagMatr;

}  // namespace conversion