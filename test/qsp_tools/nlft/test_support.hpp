#pragma once

#include <Eigen/Dense>

namespace nlft_test_support {

template <typename Original, typename Recovered>
[[nodiscard]] auto compute_L_infinity_error(Original const& original,
                                            Recovered const& recovered)
		-> double {
	auto const original_norm =
			original.template lpNorm<Eigen::Infinity>();
	if (original_norm < 1e-14) {
		return (original - recovered).template lpNorm<Eigen::Infinity>();
	}
	return (original - recovered).template lpNorm<Eigen::Infinity>() /
	       original_norm;
}

}  // namespace nlft_test_support
