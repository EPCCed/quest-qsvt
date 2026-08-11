#include "polynomial/disc_norm.hpp"

namespace qsp_tools::polynomial {
template <>
auto certify_sup_norm_on_disc<double>(CertifiedDiscNormInput<double>,
                                      SupNormConfig<double> const&)
		-> std::expected<SupNormEnclosure<double>, SupNormFailure>;
}  // namespace qsp_tools::polynomial
