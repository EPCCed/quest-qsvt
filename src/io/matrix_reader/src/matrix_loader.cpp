#include "matrix_loader.hpp"
#include "h5_loader.hpp"
#include "npz_loader.hpp"

namespace utils::loader {
auto read_h5_matrix(std::filesystem::path const& fpath)
		-> ReadResult<MatrixFormat> {
	return hdf5::read_h5_matrix(fpath);
}

auto read_npz_matrix(std::filesystem::path const& fpath)
		-> ReadResult<Eigen::SparseMatrix<double>> {
	return numpy::load_scipy_sparse_npz(fpath);
}

}  // namespace utils::loader
