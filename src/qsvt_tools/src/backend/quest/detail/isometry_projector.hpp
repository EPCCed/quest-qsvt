#pragma once

#include "native_resource.hpp"

#include <bit>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>

namespace qsvt_tools::backend::quest::detail {

/** Compile V V^dagger directly into one owned native matrix. */
template <NativeCompMatrApi Api>
[[nodiscard]] auto compile_isometry_projector(Api& api,
                                              Eigen::MatrixXcd const& isometry)
		-> std::expected<UniqueNativeCompMatr<Api>, NativeError> {
	auto const width = std::bit_width(static_cast<std::size_t>(isometry.rows()));
	auto const arity = static_cast<std::uint32_t>(width - 1);
	auto owner = UniqueNativeCompMatr<Api>::create(api, arity);
	if (!owner) {
		return std::unexpected(owner.error());
	}
	for (Eigen::Index row = 0; row < isometry.rows(); ++row) {
		for (Eigen::Index column = 0; column < isometry.rows(); ++column) {
			auto value = std::complex<double>{};
			for (Eigen::Index logical = 0; logical < isometry.cols(); ++logical) {
				value += isometry(row, logical) * std::conj(isometry(column, logical));
			}
			if (auto written =
			        api.write_comp(owner->get(), static_cast<std::size_t>(row),
			                       static_cast<std::size_t>(column),
			                       qcomp{value.real(), value.imag()});
			    !written) {
				return std::unexpected(written.error());
			}
		}
	}
	if (auto synchronized = api.sync_comp(owner->get()); !synchronized) {
		return std::unexpected(synchronized.error());
	}
	api.invalidate_comp_unitary(owner->get());
	return std::move(*owner);
}

}  // namespace qsvt_tools::backend::quest::detail
