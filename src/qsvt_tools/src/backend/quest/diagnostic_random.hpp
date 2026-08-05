#pragma once

#include <complex>
#include <random>

namespace qsvt_tools::analysis::detail {

[[nodiscard]] auto complex_rademacher(std::mt19937_64& engine) noexcept
		-> std::complex<double>;

}  // namespace qsvt_tools::analysis::detail
