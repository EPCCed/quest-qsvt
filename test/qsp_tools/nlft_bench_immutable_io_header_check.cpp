#include "nlft_bench_immutable_io.hpp"

static_assert(test::nlft_bench::immutable_io::Error::IoFailure !=
              test::nlft_bench::immutable_io::Error::ExistingOutput);
