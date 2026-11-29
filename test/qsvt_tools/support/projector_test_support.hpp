#pragma once

#include <payload_factory_access.hpp>

#include <utility>

namespace qsvt_tools::circuit::testing {

/** Source-private seam for malformed lowered-program validation tests. */
[[nodiscard]] inline auto make_projector_unchecked(Projector projector)
		-> ProjectorHandle {
	return PayloadFactoryAccess::projector_handle(std::move(projector));
}

}  // namespace qsvt_tools::circuit::testing
