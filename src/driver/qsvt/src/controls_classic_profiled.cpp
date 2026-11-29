#include "controls_impl.hpp"

namespace qsvt::driver::impl {

auto solve_classic_payload_from_variant(
		ProfiledQspExecution& execution,
		driver_common::PolyVariant const& poly_variant)
		-> std::expected<ClassicPayload, std::string> {
	return control_detail::solve_classic_payload_from_variant(execution,
	                                                          poly_variant);
}

auto classic_inverse_payload(ProfiledQspExecution& execution,
                             inverse_selection const& selection)
		-> std::expected<ClassicPayload, std::string> {
	return control_detail::classic_inverse_payload(execution, selection);
}

}  // namespace qsvt::driver::impl
