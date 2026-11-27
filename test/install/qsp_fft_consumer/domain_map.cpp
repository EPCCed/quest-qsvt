#include <remez.hpp>

#include <concepts>
#include <utility>

namespace {
template <std::floating_point Real>
auto consume_domain_map() -> bool {
	using qsp_tools::critical_point::interval_t;
	using qsp_tools::remez::RemezDomainMap;
	using qsp_tools::remez::RemezPolynomial;
	auto const map =
			RemezDomainMap<Real>::create(interval_t<Real>{Real{-0.25}, Real{0.75}});
	static_assert(std::same_as<decltype(map->standard_argument(0)), Real>);
	if (!map || map->standard_argument(0) != Real{-0.5}) {
		return false;
	}
	auto coefficients = typename RemezPolynomial<Real>::vector_type{2};
	coefficients << Real{0.125}, Real{0.5};
	auto const polynomial = RemezPolynomial<Real>::create(
			std::move(coefficients), interval_t<Real>{Real{2}, Real{6}});
	static_assert(std::same_as<decltype(polynomial->evaluate(3)), Real>);
	return polynomial && polynomial->evaluate(3) == Real{-0.125};
}
}  // namespace

auto verify_installed_domain_map() -> bool {
	return consume_domain_map<float>() && consume_domain_map<double>() &&
	       consume_domain_map<long double>();
}
