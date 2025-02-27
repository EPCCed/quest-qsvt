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

/*--------------------------------------------------
 | Fixed-size: CompMatr2 (4x4)
 *--------------------------------------------------*/

auto compmatr2_to_eigen(quest::CompMatr2& quest_mat)
	-> Eigen::Map<Eigen::Matrix<quest::qcomp, 4, 4, Eigen::RowMajor>>;
auto compmatr2_to_eigen(quest::CompMatr2 const& quest_mat)
	-> Eigen::Map<Eigen::Matrix<quest::qcomp, 4, 4, Eigen::RowMajor> const>;

/*--------------------------------------------------
 | Dynamic-size: CompMatr
 *--------------------------------------------------*/
auto compmatr_to_eigen(quest::CompMatr& quest_mat)
    -> Eigen::Map<Eigen::Matrix<quest::qcomp,
                                Eigen::Dynamic,
                                Eigen::Dynamic,
                                Eigen::RowMajor>>;
auto compmatr_to_eigen(quest::CompMatr const& quest_mat)
	-> Eigen::Map<Eigen::Matrix<quest::qcomp,
								Eigen::Dynamic,
								Eigen::Dynamic,
								Eigen::RowMajor> const>;

}  // namespace conversion
