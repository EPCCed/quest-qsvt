#include "matrix_reader.hpp"
#include "h5_reader.hpp"

namespace utils::reader {
auto read_h5_matrix(std::filesystem::path const& fpath)
		-> ReadResult<MatrixFormat> {
	return hdf5::read_h5_matrix(fpath);
}

}  // namespace utils::reader
