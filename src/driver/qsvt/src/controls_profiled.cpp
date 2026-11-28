#include "controls_impl.hpp"

namespace qsvt::driver::impl {

auto solve_controls(ProfiledQspExecution& execution,
                    driver_common::PolyVariant const& poly_variant)
		-> std::expected<GQSPControlSequence, std::string> {
	return control_detail::solve_controls(execution, poly_variant);
}

auto solve_controls(ProfiledQspExecution& execution,
                    driver_common::PolyVariant const& poly_variant,
                    driver_common::QspCatalogAttempt catalog)
		-> std::expected<GQSPControlSequence, std::string> {
	return control_detail::solve_controls(execution, poly_variant, catalog);
}

auto solve_route_controls(ProfiledQspExecution& execution,
                          PolynomialRouteInfo const& route)
		-> std::expected<GQSPControlSequence, std::string> {
	return control_detail::solve_route_controls(execution, route);
}

auto solve_inverse_controls(ProfiledQspExecution& execution,
                            inverse_selection const& selection)
		-> std::expected<GQSPControlSequence, std::string> {
	return control_detail::solve_inverse_controls(execution, selection);
}

}  // namespace qsvt::driver::impl
