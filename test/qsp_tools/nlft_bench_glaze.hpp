#pragma once

#include <glaze/glaze.hpp>

#include "nlft_bench_contract.hpp"

template <>
struct glz::meta<test::nlft_bench::ForwardReferenceRole> {
	using enum test::nlft_bench::ForwardReferenceRole;
	static constexpr auto value = enumerate("mathematical_oracle",
	                                        MathematicalOracle,
	                                        "regression_reference",
	                                        RegressionReference);
};
