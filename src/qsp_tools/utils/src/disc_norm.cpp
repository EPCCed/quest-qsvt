#include "polynomial/disc_norm.hpp"

#include "disc_norm_impl.hpp"

namespace qsp_tools::polynomial::detail {

auto FloatDiscNormCore::run(CertifiedDiscNormInput<float> const& input,
                            SupNormConfig<float> const& config)
		-> std::expected<SupNormEnclosure<float>, SupNormFailure> {
	auto state = analytic_disc_norm_state(input.state_, config);
	if (!state) {
		return std::unexpected(state.error());
	}
	return SupNormEnclosure<float>{std::move(*state)};
}

auto DoubleDiscNormCore::run(CertifiedDiscNormInput<double> const& input,
                             SupNormConfig<double> const& config)
		-> std::expected<SupNormEnclosure<double>, SupNormFailure> {
	auto state = analytic_disc_norm_state(input.state_, config);
	if (!state) {
		return std::unexpected(state.error());
	}
	return SupNormEnclosure<double>{std::move(*state)};
}

auto LongDoubleDiscNormCore::run(
		CertifiedDiscNormInput<long double> const& input,
		SupNormConfig<long double> const& config)
		-> std::expected<SupNormEnclosure<long double>, SupNormFailure> {
	auto state = analytic_disc_norm_state(input.state_, config);
	if (!state) {
		return std::unexpected(state.error());
	}
	return SupNormEnclosure<long double>{std::move(*state)};
}

auto run_disc_norm_core(CertifiedDiscNormInput<float> const& input,
                        SupNormConfig<float> const& config)
		-> std::expected<SupNormEnclosure<float>, SupNormFailure> {
	return FloatDiscNormCore::run(input, config);
}

auto run_disc_norm_core(CertifiedDiscNormInput<double> const& input,
                        SupNormConfig<double> const& config)
		-> std::expected<SupNormEnclosure<double>, SupNormFailure> {
	return DoubleDiscNormCore::run(input, config);
}

auto run_disc_norm_core(CertifiedDiscNormInput<long double> const& input,
                        SupNormConfig<long double> const& config)
		-> std::expected<SupNormEnclosure<long double>, SupNormFailure> {
	return LongDoubleDiscNormCore::run(input, config);
}

}  // namespace qsp_tools::polynomial::detail

namespace qsp_tools::polynomial {

auto certify_sup_norm_on_disc(CertifiedDiscNormInput<float> input,
                              SupNormConfig<float> const& config)
		-> std::expected<SupNormEnclosure<float>, SupNormFailure> {
	return certify_sup_norm_on_disc(hpx::execution::sequenced_executor{},
	                                std::move(input), config)
	    .get();
}

auto certify_sup_norm_on_disc(CertifiedDiscNormInput<double> input,
                              SupNormConfig<double> const& config)
		-> std::expected<SupNormEnclosure<double>, SupNormFailure> {
	return certify_sup_norm_on_disc(hpx::execution::sequenced_executor{},
	                                std::move(input), config)
	    .get();
}

auto certify_sup_norm_on_disc(CertifiedDiscNormInput<long double> input,
                              SupNormConfig<long double> const& config)
		-> std::expected<SupNormEnclosure<long double>, SupNormFailure> {
	return certify_sup_norm_on_disc(hpx::execution::sequenced_executor{},
	                                std::move(input), config)
	    .get();
}

}  // namespace qsp_tools::polynomial
