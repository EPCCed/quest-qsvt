#pragma once

#include "test_support.hpp"

namespace qsp_pipeline_test::admission_work {

inline auto sign_source() -> Polynomial {
	// Exact stored binomial-sign-7 fixture, including its 15/16 output scale.
	return Polynomial{{Scalar{}, Scalar{0x1.1f1cp+0, 0.0}, Scalar{},
	                   Scalar{-0x1.cb6p-3, 0.0}, Scalar{},
	                   Scalar{0x1.6f8p-5, 0.0}, Scalar{},
	                   Scalar{-0x1.2cp-8, 0.0}},
	                  0};
}

inline auto sign_target() -> qsp_tools::polynomial::Laurent<Scalar> {
	// The phase lift has coefficient l1 norm 5715/4096 and value 15/16 at one.
	return qsp_tools::polynomial::Laurent<Scalar>{
			{Scalar{-0x1.2cp-9, 0.0}, Scalar{0x1.6f8p-6, 0.0},
			 Scalar{-0x1.cb6p-4, 0.0}, Scalar{0x1.1f1cp-1, 0.0},
			 Scalar{0x1.1f1cp-1, 0.0}, Scalar{-0x1.cb6p-4, 0.0},
			 Scalar{0x1.6f8p-6, 0.0}, Scalar{-0x1.2cp-9, 0.0}},
			0};
}

auto check_synthesis_sequenced(bool limit_completion) -> void;
auto check_synthesis_scheduled(bool limit_completion) -> void;

}  // namespace qsp_pipeline_test::admission_work
