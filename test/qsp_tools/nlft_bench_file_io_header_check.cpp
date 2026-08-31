#include "nlft_bench_file_io.hpp"

static_assert(test::nlft_bench::file_io::Error::IoFailure !=
              test::nlft_bench::file_io::Error::ExistingOutput);
static_assert(test::nlft_bench::file_io::Overwrite::No !=
              test::nlft_bench::file_io::Overwrite::Yes);
