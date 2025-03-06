#include "conversion.hpp"
#include "config/eigen.hpp"

#include <Eigen/Dense>
#include <cassert>
#include <cmath>
#include <quest.h>

namespace conversion {
/*--------------------------------------------------
 | Fixed-size: CompMatr1 (2x2)
 *--------------------------------------------------*/

auto compmatr1_to_eigen(CompMatr1& quest_mat)
    -> Eigen::Map<Eigen::Matrix<qcomp, 2, 2, Eigen::RowMajor>> {
  return Eigen::Map<Eigen::Matrix<qcomp, 2, 2, Eigen::RowMajor>>(
      &quest_mat.elems[0][0]);
}

auto compmatr1_to_eigen(CompMatr1 const& quest_mat)
    -> Eigen::Map<Eigen::Matrix<qcomp, 2, 2, Eigen::RowMajor> const> {
  return Eigen::Map<Eigen::Matrix<qcomp, 2, 2, Eigen::RowMajor> const>(
      &quest_mat.elems[0][0]);
}

auto eigen_to_compmatr1(Eigen::Ref<const Eigen::Matrix<qcomp, 2, 2>> eigen_mat)
    -> CompMatr1 {
  CompMatr1 result;
  result.numQubits = 1;
  result.numRows = 2;
  
  for (int i = 0; i < 2; ++i) {
    for (int j = 0; j < 2; ++j) {
      result.elems[i][j] = eigen_mat(i, j);
    }
  }
  
  return result;
}

/*--------------------------------------------------
 | Fixed-size: CompMatr2 (4x4)
 *--------------------------------------------------*/

auto compmatr2_to_eigen(CompMatr2& quest_mat)
    -> Eigen::Map<Eigen::Matrix<qcomp, 4, 4, Eigen::RowMajor>> {
  return Eigen::Map<Eigen::Matrix<qcomp, 4, 4, Eigen::RowMajor>>(
      &quest_mat.elems[0][0]);
}

auto compmatr2_to_eigen(CompMatr2 const& quest_mat)
    -> Eigen::Map<Eigen::Matrix<qcomp, 4, 4, Eigen::RowMajor> const> {
  return Eigen::Map<Eigen::Matrix<qcomp, 4, 4, Eigen::RowMajor> const>(
      &quest_mat.elems[0][0]);
}

auto eigen_to_compmatr2(Eigen::Ref<const Eigen::Matrix<qcomp, 4, 4>> eigen_mat)
    -> CompMatr2 {
  CompMatr2 result;
  result.numQubits = 2;
  result.numRows = 4;
  
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      result.elems[i][j] = eigen_mat(i, j);
    }
  }
  
  return result;
}

/*--------------------------------------------------
 | Dynamic-size: CompMatr
 *--------------------------------------------------*/
auto compmatr_to_eigen(CompMatr& quest_mat) -> Eigen::Map<
    Eigen::Matrix<qcomp, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>> {
  return Eigen::Map<Eigen::Matrix<qcomp, Eigen::Dynamic, Eigen::Dynamic,
                                 Eigen::RowMajor>>(
      quest_mat.cpuElemsFlat, quest_mat.numRows, quest_mat.numRows);
}

auto compmatr_to_eigen(CompMatr const& quest_mat)
    -> Eigen::Map<Eigen::Matrix<qcomp,
                               Eigen::Dynamic,
                               Eigen::Dynamic,
                               Eigen::RowMajor> const> {
  return Eigen::Map<Eigen::Matrix<qcomp, Eigen::Dynamic, Eigen::Dynamic,
                                 Eigen::RowMajor> const>(
      quest_mat.cpuElemsFlat, quest_mat.numRows, quest_mat.numRows);
}

auto eigen_to_compmatr(
    Eigen::Ref<const Eigen::Matrix<qcomp, Eigen::Dynamic, Eigen::Dynamic>> eigen_mat)
    -> CompMatr {
  int dim = static_cast<int>(eigen_mat.rows());
  assert(eigen_mat.rows() == eigen_mat.cols() && "Matrix must be square");
  
  // Calculate number of qubits needed (log2 of dimension)
  int num_qubits = static_cast<int>(std::log2(dim));
  assert((1 << num_qubits) == dim && "Matrix dimension must be a power of 2");
  
  // Create Quest matrix
  CompMatr result = createCompMatr(num_qubits);
  
  // Copy data
  for (int i = 0; i < dim; ++i) {
    for (int j = 0; j < dim; ++j) {
      result.cpuElems[i][j] = eigen_mat(i, j);
    }
  }
  
  // Make sure CPU elements are synced to GPU if needed
  syncCompMatr(result);
  
  return result;
}

/*--------------------------------------------------
 | Fixed-size: DiagMatr1 (2x1)
 *--------------------------------------------------*/

using DiagonalMatrix2c = Eigen::DiagonalMatrix<qcomp, 2>;

auto diagmatr1_to_eigen(DiagMatr1& quest_mat)
    -> Eigen::Map<Eigen::Vector<qcomp, 2>> {
  return Eigen::Map<Eigen::Vector<qcomp, 2>>(quest_mat.elems);
}

auto diagmatr1_to_eigen(DiagMatr1 const& quest_mat)
    -> Eigen::Map<const Eigen::Vector<qcomp, 2>> {
  return Eigen::Map<const Eigen::Vector<qcomp, 2>>(quest_mat.elems);
}

auto diagmatr1_to_diagonal(DiagMatr1& quest_mat) -> DiagonalMatrix2c {
  return diagmatr1_to_eigen(quest_mat).asDiagonal();
}

auto diagmatr1_to_diagonal(DiagMatr1 const& quest_mat) -> DiagonalMatrix2c {
  return diagmatr1_to_eigen(quest_mat).asDiagonal();
}

auto eigen_to_diagmatr1(Eigen::Ref<const Eigen::Vector<qcomp, 2>> eigen_vec)
    -> DiagMatr1 {
  DiagMatr1 result;
  result.numQubits = 1;
  result.numElems = 2;
  
  for (int i = 0; i < 2; ++i) {
    result.elems[i] = eigen_vec(i);
  }
  
  return result;
}

/*--------------------------------------------------
 | Fixed-size: DiagMatr2 (4x1)
 *--------------------------------------------------*/

using DiagonalMatrix4c = Eigen::DiagonalMatrix<qcomp, 4>;

auto diagmatr2_to_eigen(DiagMatr2& quest_mat)
    -> Eigen::Map<Eigen::Vector<qcomp, 4>> {
  return Eigen::Map<Eigen::Vector<qcomp, 4>>(quest_mat.elems);
}

auto diagmatr2_to_eigen(DiagMatr2 const& quest_mat)
    -> Eigen::Map<const Eigen::Vector<qcomp, 4>> {
  return Eigen::Map<const Eigen::Vector<qcomp, 4>>(quest_mat.elems);
}

auto diagmatr2_to_diagonal(DiagMatr2& quest_mat) -> DiagonalMatrix4c {
  return diagmatr2_to_eigen(quest_mat).asDiagonal();
}

auto diagmatr2_to_diagonal(DiagMatr2 const& quest_mat) -> DiagonalMatrix4c {
  return diagmatr2_to_eigen(quest_mat).asDiagonal();
}

auto eigen_to_diagmatr2(Eigen::Ref<const Eigen::Vector<qcomp, 4>> eigen_vec)
    -> DiagMatr2 {
  DiagMatr2 result;
  result.numQubits = 2;
  result.numElems = 4;
  
  for (int i = 0; i < 4; ++i) {
    result.elems[i] = eigen_vec(i);
  }
  
  return result;
}

/*--------------------------------------------------
 | Dynamic-size: DiagMatr
 *--------------------------------------------------*/

using DiagonalMatrixXc = Eigen::DiagonalMatrix<qcomp, Eigen::Dynamic>;

auto diagmatr_to_eigen(DiagMatr& quest_mat)
    -> Eigen::Map<Eigen::Vector<qcomp, Eigen::Dynamic>> {
  return Eigen::Map<Eigen::Vector<qcomp, Eigen::Dynamic>>(
      quest_mat.cpuElems, quest_mat.numElems);
}

auto diagmatr_to_eigen(DiagMatr const& quest_mat)
    -> Eigen::Map<const Eigen::Vector<qcomp, Eigen::Dynamic>> {
  return Eigen::Map<const Eigen::Vector<qcomp, Eigen::Dynamic>>(
      quest_mat.cpuElems, quest_mat.numElems);
}

auto diagmatr_to_diagonal(DiagMatr& quest_mat) -> DiagonalMatrixXc {
  return diagmatr_to_eigen(quest_mat).asDiagonal();
}

auto diagmatr_to_diagonal(DiagMatr const& quest_mat) -> DiagonalMatrixXc {
  return diagmatr_to_eigen(quest_mat).asDiagonal();
}

auto eigen_to_diagmatr(
    Eigen::Ref<const Eigen::Vector<qcomp, Eigen::Dynamic>> eigen_vec)
    -> DiagMatr {
  int dim = static_cast<int>(eigen_vec.size());
  
  // Calculate number of qubits needed (log2 of dimension)
  int num_qubits = static_cast<int>(std::log2(dim));
  assert((1 << num_qubits) == dim && "Matrix dimension must be a power of 2");
  
  // Create Quest matrix
  DiagMatr result = createDiagMatr(num_qubits);
  
  // Copy data
  for (int i = 0; i < dim; ++i) {
    result.cpuElems[i] = eigen_vec(i);
  }
  
  // Make sure CPU elements are synced to GPU if needed
  syncDiagMatr(result);
  
  return result;
}

/*--------------------------------------------------
 | Dynamic-size: FullStateDiagMatr
 *--------------------------------------------------*/

auto fullstatediagmatr_to_eigen(FullStateDiagMatr& quest_mat)
    -> Eigen::Map<Eigen::Vector<qcomp, Eigen::Dynamic>> {
  return Eigen::Map<Eigen::Vector<qcomp, Eigen::Dynamic>>(
      quest_mat.cpuElems, quest_mat.numElems);
}

auto fullstatediagmatr_to_eigen(FullStateDiagMatr const& quest_mat)
    -> Eigen::Map<const Eigen::Vector<qcomp, Eigen::Dynamic>> {
  return Eigen::Map<const Eigen::Vector<qcomp, Eigen::Dynamic>>(
      quest_mat.cpuElems, quest_mat.numElems);
}

auto fullstatediagmatr_to_diagonal(FullStateDiagMatr& quest_mat)
    -> DiagonalMatrixXc {
  return fullstatediagmatr_to_eigen(quest_mat).asDiagonal();
}

auto fullstatediagmatr_to_diagonal(FullStateDiagMatr const& quest_mat)
    -> DiagonalMatrixXc {
  return fullstatediagmatr_to_eigen(quest_mat).asDiagonal();
}

auto eigen_to_fullstatediagmatr(
    Eigen::Ref<const Eigen::Vector<qcomp, Eigen::Dynamic>> eigen_vec)
    -> FullStateDiagMatr {
  int dim = static_cast<int>(eigen_vec.size());
  
  // Calculate number of qubits needed (log2 of dimension)
  int num_qubits = static_cast<int>(std::log2(dim));
  assert((1 << num_qubits) == dim && "Matrix dimension must be a power of 2");
  
  // Create Quest matrix
  FullStateDiagMatr result = createFullStateDiagMatr(num_qubits);
  
  // Copy data
  for (int i = 0; i < dim; ++i) {
    result.cpuElems[i] = eigen_vec(i);
  }
  
  // Make sure CPU elements are synced to GPU if needed
  syncFullStateDiagMatr(result);
  
  return result;
}

}  // namespace conversion