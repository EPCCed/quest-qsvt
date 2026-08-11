#include "polynomial/disc_norm.hpp"

#include "disc_norm_impl.hpp"

namespace qsp_tools::polynomial::detail {

auto FloatDiscNormCore::run(CertifiedDiscNormInput<float> const& input,
                            SupNormConfig<float> const& config)
		-> std::expected<SupNormEnclosure<float>, SupNormFailure> {
	auto state = analytic_disc_norm_state(
			input.polynomial(), input.center(), input.radius(),
			input.source_allocated_range(), input.source_nonzero_support(),
			input.source_coefficient_payload_bytes(), config);
	if (!state) {
		return std::unexpected(state.error());
	}
	return SupNormEnclosure<float>{std::move(*state)};
}

auto DoubleDiscNormCore::run(CertifiedDiscNormInput<double> const& input,
                             SupNormConfig<double> const& config)
		-> std::expected<SupNormEnclosure<double>, SupNormFailure> {
	auto state = analytic_disc_norm_state(
			input.polynomial(), input.center(), input.radius(),
			input.source_allocated_range(), input.source_nonzero_support(),
			input.source_coefficient_payload_bytes(), config);
	if (!state) {
		return std::unexpected(state.error());
	}
	return SupNormEnclosure<double>{std::move(*state)};
}

auto LongDoubleDiscNormCore::run(
		CertifiedDiscNormInput<long double> const& input,
		SupNormConfig<long double> const& config)
		-> std::expected<SupNormEnclosure<long double>, SupNormFailure> {
	auto state = analytic_disc_norm_state(
			input.polynomial(), input.center(), input.radius(),
			input.source_allocated_range(), input.source_nonzero_support(),
			input.source_coefficient_payload_bytes(), config);
	if (!state) {
		return std::unexpected(state.error());
	}
	return SupNormEnclosure<long double>{std::move(*state)};
}

}  // namespace qsp_tools::polynomial::detail

namespace qsp_tools::polynomial {

auto certify_sup_norm_on_disc(CertifiedDiscNormInput<float> input,
                              SupNormConfig<float> const& config)
		-> std::expected<SupNormEnclosure<float>, SupNormFailure> {
	return detail::FloatDiscNormCore::run(input, config);
}

auto certify_sup_norm_on_disc(CertifiedDiscNormInput<double> input,
                              SupNormConfig<double> const& config)
		-> std::expected<SupNormEnclosure<double>, SupNormFailure> {
	return detail::DoubleDiscNormCore::run(input, config);
}

auto certify_sup_norm_on_disc(CertifiedDiscNormInput<long double> input,
                              SupNormConfig<long double> const& config)
		-> std::expected<SupNormEnclosure<long double>, SupNormFailure> {
	return detail::LongDoubleDiscNormCore::run(input, config);
}

}  // namespace qsp_tools::polynomial
