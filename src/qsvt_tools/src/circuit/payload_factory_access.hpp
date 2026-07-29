#pragma once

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
		return UnitaryHandle{new UnitaryPayload{
				std::move(value), bytes,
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
		return IsometryHandle{new IsometryPayload{
				std::move(value), bytes,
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
		return DiagonalHandle{new DiagonalPayload{
				std::move(value), bytes,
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
		return DenseProjectorHandle{new DenseProjectorPayload{
				std::move(value), bytes,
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
		return ProjectorHandle{
				std::make_shared<Projector const>(std::move(projector))};
	}
};

}  // namespace qsvt_tools::circuit
