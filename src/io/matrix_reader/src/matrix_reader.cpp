module;
#include <filesystem>

module io.matrix;
import io.matrix.hdf5;
import io.matrix.core;

namespace utils::reader {
auto read_h5_matrix(std::filesystem::path const& fpath)
		-> ReadResult<MatrixFormat> {
	return hdf5::read_h5_matrix(fpath);
}

}  // namespace utils::loader
