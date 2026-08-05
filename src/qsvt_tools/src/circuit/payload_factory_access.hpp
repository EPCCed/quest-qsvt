#pragma once

#include "content_identity.hpp"
#include "numeric_environment.hpp"

#include <circuit/payloads.hpp>

#include <cstddef>
#include <Eigen/Core>
#include <memory>
#include <utility>

namespace qsvt_tools::circuit {

/** Source-private payload construction for factory implementations and tests.
 */
class PayloadFactoryAccess final {
 public:
	static auto unitary(Eigen::MatrixXcd value,
	                    std::size_t bytes,
	                    NumericEnvironmentFingerprint const& environment,
	                    UnitaryNumerics const& numerics) -> UnitaryHandle {
		auto content = detail::make_payload_content(detail::ContentKind::unitary,
		                                            std::move(value), bytes);
		return UnitaryHandle{new UnitaryPayload{
				std::move(content),
				UnitaryPayload::FingerprintStorage{
						environment.proof_model_version, environment.rounding_mode,
						environment.gradual_underflow,
						environment.relevant_fp_control_bits},
				UnitaryPayload::NumericsStorage{
						numerics.dimension, numerics.left_gram_error_bound,
						numerics.right_gram_error_bound, numerics.max_row_norm_bound,
						numerics.max_column_norm_bound}}};
	}

	static auto isometry(Eigen::MatrixXcd value,
	                     std::size_t bytes,
	                     NumericEnvironmentFingerprint const& environment,
	                     IsometryNumerics const& numerics) -> IsometryHandle {
		auto content = detail::make_payload_content(detail::ContentKind::isometry,
		                                            std::move(value), bytes);
		return IsometryHandle{new IsometryPayload{
				std::move(content),
				IsometryPayload::FingerprintStorage{
						environment.proof_model_version, environment.rounding_mode,
						environment.gradual_underflow,
						environment.relevant_fp_control_bits},
				IsometryPayload::NumericsStorage{numerics.rows, numerics.columns,
		                                     numerics.gram_operator_norm_bound,
		                                     numerics.max_row_norm_bound}}};
	}

	static auto diagonal(Eigen::VectorXcd value,
	                     std::size_t bytes,
	                     NumericEnvironmentFingerprint const& environment,
	                     DiagonalNumerics const& numerics) -> DiagonalHandle {
		auto content = detail::make_payload_content(detail::ContentKind::diagonal,
		                                            std::move(value), bytes);
		return DiagonalHandle{new DiagonalPayload{
				std::move(content),
				DiagonalPayload::FingerprintStorage{
						environment.proof_model_version, environment.rounding_mode,
						environment.gradual_underflow,
						environment.relevant_fp_control_bits},
				DiagonalPayload::NumericsStorage{numerics.dimension,
		                                     numerics.max_modulus_error_bound}}};
	}

	static auto projector(Eigen::MatrixXcd value,
	                      std::size_t bytes,
	                      NumericEnvironmentFingerprint const& environment,
	                      ProjectorNumerics const& numerics)
			-> DenseProjectorHandle {
		auto content = detail::make_payload_content(
				detail::ContentKind::dense_projector, std::move(value), bytes);
		return DenseProjectorHandle{new DenseProjectorPayload{
				std::move(content),
				DenseProjectorPayload::FingerprintStorage{
						environment.proof_model_version, environment.rounding_mode,
						environment.gradual_underflow,
						environment.relevant_fp_control_bits},
				DenseProjectorPayload::NumericsStorage{
						numerics.dimension, numerics.antihermitian_error_bound,
						numerics.left_idempotence_error_bound,
						numerics.right_idempotence_error_bound, numerics.max_entry_bound,
						numerics.max_row_norm_bound, numerics.max_column_norm_bound}}};
	}

	static auto projector_handle(Projector projector) -> ProjectorHandle {
		if (auto const* coordinate = std::get_if<CoordinateProjector>(&projector)) {
			auto const digest = detail::make_digest(
					detail::ContentKind::coordinate_projector, *coordinate);
			return ProjectorHandle{
					std::make_shared<detail::CoordinateProjectorDescriptor const>(
							std::move(projector), digest)};
		}
		return ProjectorHandle{std::make_shared<detail::ProjectorDescriptor const>(
				std::move(projector))};
	}
};

}  // namespace qsvt_tools::circuit
