#include "remez.hpp"

namespace qsp_tools::remez {
struct UnsupportedFunction {
	template <typename Scalar>
	auto operator()(Scalar const& value) const -> Scalar {
		return value * value;
	}
};

using UnsupportedTarget =
		decltype(make_certified_target<double>(UnsupportedFunction{}));

template <>
auto remez_approximation<double, UnsupportedFunction>(
		UnsupportedTarget const&,
		int,
		critical_point::interval_t<double> const&,
		RemezConfig<double> const&)
		-> std::expected<RemezReport<double>, RemezFailure>;
}  // namespace qsp_tools::remez
