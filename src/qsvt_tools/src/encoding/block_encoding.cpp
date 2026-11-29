#define QUEST_QSVT_DEFINING_BLOCK_ENCODING 1
#include "encoding/block_encoding.hpp"

namespace qsvt_tools::block_encoding {

template auto spectral_norm<Eigen::MatrixXd>(
		Eigen::MatrixBase<Eigen::MatrixXd> const&, double) -> std::optional<double>;
template auto spectral_norm<Eigen::MatrixXcd>(
		Eigen::MatrixBase<Eigen::MatrixXcd> const&, double) -> std::optional<double>;

template auto matrix_sqrt<Eigen::MatrixXd>(
		Eigen::EigenBase<Eigen::MatrixXd> const&, double)
		-> std::optional<Eigen::MatrixXd>;
template auto matrix_sqrt<Eigen::MatrixXcd>(
		Eigen::EigenBase<Eigen::MatrixXcd> const&, double)
		-> std::optional<Eigen::MatrixXcd>;

template auto create_block_encoding<Eigen::MatrixXd>(
		Eigen::EigenBase<Eigen::MatrixXd> const&)
		-> block_encoding_return_t<Eigen::MatrixXd>;
template auto create_block_encoding<Eigen::MatrixXcd>(
		Eigen::EigenBase<Eigen::MatrixXcd> const&)
		-> block_encoding_return_t<Eigen::MatrixXcd>;

}  // namespace qsvt_tools::block_encoding
