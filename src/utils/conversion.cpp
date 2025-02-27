//
// Created by Erich Essmann on 20/02/2025.
//
module;
#include "config/eigen.hpp"

#include <Eigen/Dense>

module conversion;
import quest;

namespace conversion {
/*--------------------------------------------------
 | Fixed-size: CompMatr1 (2x2)
 *--------------------------------------------------*/

auto compmatr1_to_eigen(quest::CompMatr1& quest_mat)
	-> Eigen::Map<Eigen::Matrix<quest::qcomp, 2, 2, Eigen::RowMajor>> {
  return Eigen::Map<Eigen::Matrix<quest::qcomp, 2, 2, Eigen::RowMajor>>(
	  &quest_mat.elems[0][0]);
}

auto compmatr1_to_eigen(quest::CompMatr1 const& quest_mat)
	-> Eigen::Map<Eigen::Matrix<quest::qcomp, 2, 2, Eigen::RowMajor> const> {
  return Eigen::Map<Eigen::Matrix<quest::qcomp, 2, 2, Eigen::RowMajor> const>(
	  &quest_mat.elems[0][0]);
}

/*--------------------------------------------------
 | Fixed-size: CompMatr2 (4x4)
 *--------------------------------------------------*/

auto compmatr2_to_eigen(quest::CompMatr2& quest_mat)
	-> Eigen::Map<Eigen::Matrix<quest::qcomp, 4, 4, Eigen::RowMajor>> {
  return Eigen::Map<Eigen::Matrix<quest::qcomp, 4, 4, Eigen::RowMajor>>(
	  &quest_mat.elems[0][0]);
}

auto compmatr2_to_eigen(quest::CompMatr2 const& quest_mat)
	-> Eigen::Map<Eigen::Matrix<quest::qcomp, 4, 4, Eigen::RowMajor> const> {
  return Eigen::Map<Eigen::Matrix<quest::qcomp, 4, 4, Eigen::RowMajor> const>(
	  &quest_mat.elems[0][0]);
}

/*--------------------------------------------------
 | Dynamic-size: CompMatr
 *--------------------------------------------------*/
auto compmatr_to_eigen(quest::CompMatr& questMat) -> Eigen::Map<
	Eigen::
		Matrix<quest::qcomp, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>> {
  return Eigen::Map<Eigen::Matrix<quest::qcomp, Eigen::Dynamic, Eigen::Dynamic,
								  Eigen::RowMajor>>(
	  questMat.cpuElemsFlat, questMat.numRows, questMat.numRows);
}

auto compmatr_to_eigen(quest::CompMatr const& questMat)
	-> Eigen::Map<Eigen::Matrix<quest::qcomp,
								Eigen::Dynamic,
								Eigen::Dynamic,
								Eigen::RowMajor> const> {
  return Eigen::Map<Eigen::Matrix<quest::qcomp, Eigen::Dynamic, Eigen::Dynamic,
								  Eigen::RowMajor> const>(
	  questMat.cpuElemsFlat, questMat.numRows, questMat.numRows);
}

}  // namespace conversion
