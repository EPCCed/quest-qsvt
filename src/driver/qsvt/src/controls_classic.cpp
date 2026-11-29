#include "controls_impl.hpp"

namespace qsvt::driver::impl {

auto solve_classic_payload_from_variant(
		driver_common::QspExecutionOwner& execution,
		driver_common::PolyVariant const& poly_variant)
		-> std::expected<ClassicPayload, std::string> {
	auto observed = UnprofiledQspExecution{
			execution, driver_common::qsp_graph::NoopObserver{}};
	return control_detail::solve_classic_payload_from_variant(observed,
	                                                          poly_variant);
}

auto solve_classic_payload_from_variant(
		UnprofiledQspExecution& execution,
		driver_common::PolyVariant const& poly_variant)
		-> std::expected<ClassicPayload, std::string> {
	return control_detail::solve_classic_payload_from_variant(execution,
	                                                          poly_variant);
}

auto classic_inverse_payload(driver_common::QspExecutionOwner& execution,
                             inverse_selection const& selection)
		-> std::expected<ClassicPayload, std::string> {
	auto observed = UnprofiledQspExecution{
			execution, driver_common::qsp_graph::NoopObserver{}};
	return control_detail::classic_inverse_payload(observed, selection);
}

auto classic_inverse_payload(UnprofiledQspExecution& execution,
                             inverse_selection const& selection)
		-> std::expected<ClassicPayload, std::string> {
	return control_detail::classic_inverse_payload(execution, selection);
}

}  // namespace qsvt::driver::impl
