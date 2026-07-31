#pragma once

#include <circuit/payloads.hpp>

#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>

namespace qsvt_tools::circuit {

struct NumericEnvironmentFingerprint final {
	std::uint32_t proof_model_version{};
	int rounding_mode{};
	bool gradual_underflow{};
	std::uint64_t relevant_fp_control_bits{};
	auto operator==(NumericEnvironmentFingerprint const&) const -> bool = default;
};

enum class NumericEnvironmentIssue : std::uint8_t {
	unsupported_binary64,
	unsupported_evaluation_method,
	unsupported_rounding,
	unsupported_subnormals,
	unsupported_control_state,
};

struct NumericEnvironmentObservation final {
	int rounding_mode{};
	bool gradual_underflow{};
	bool control_state_observable{};
	std::uint64_t relevant_fp_control_bits{};
};

[[nodiscard]] auto numeric_environment_control_mask() noexcept -> std::uint64_t;
[[nodiscard]] auto observe_numeric_environment() noexcept
		-> NumericEnvironmentObservation;
[[nodiscard]] auto classify_numeric_environment(
		NumericEnvironmentObservation const&) noexcept
		-> std::expected<NumericEnvironmentFingerprint, NumericEnvironmentIssue>;
[[nodiscard]] auto capture_numeric_environment() noexcept
		-> std::expected<NumericEnvironmentFingerprint, NumericEnvironmentIssue>;

struct UnitaryNumerics final {
	std::size_t dimension{};
	double left_gram_error_bound{};
	double right_gram_error_bound{};
	double max_row_norm_bound{};
	double max_column_norm_bound{};
};

struct IsometryNumerics final {
	std::size_t rows{};
	std::size_t columns{};
	double gram_operator_norm_bound{};
	double max_row_norm_bound{};
};

struct DiagonalNumerics final {
	std::size_t dimension{};
	double max_modulus_error_bound{};
};

struct ProjectorNumerics final {
	std::size_t dimension{};
	double antihermitian_error_bound{};
	double left_idempotence_error_bound{};
	double right_idempotence_error_bound{};
	double max_entry_bound{};
	double max_row_norm_bound{};
	double max_column_norm_bound{};
};

class PayloadNumericsAccess final {
 public:
	[[nodiscard]] static auto fingerprint(UnitaryPayload const&) noexcept
			-> NumericEnvironmentFingerprint;
	[[nodiscard]] static auto fingerprint(IsometryPayload const&) noexcept
			-> NumericEnvironmentFingerprint;
	[[nodiscard]] static auto fingerprint(DiagonalPayload const&) noexcept
			-> NumericEnvironmentFingerprint;
	[[nodiscard]] static auto fingerprint(DenseProjectorPayload const&) noexcept
			-> NumericEnvironmentFingerprint;

	[[nodiscard]] static auto numerics(UnitaryPayload const&) noexcept
			-> UnitaryNumerics;
	[[nodiscard]] static auto numerics(IsometryPayload const&) noexcept
			-> IsometryNumerics;
	[[nodiscard]] static auto numerics(DiagonalPayload const&) noexcept
			-> DiagonalNumerics;
	[[nodiscard]] static auto numerics(DenseProjectorPayload const&) noexcept
			-> ProjectorNumerics;
};

namespace testing {

using NumericEnvironmentCapture = auto (*)() noexcept
		-> std::expected<NumericEnvironmentFingerprint, NumericEnvironmentIssue>;

struct UnitaryProofWork final {
	std::size_t gram_centers{};
	std::size_t source_squared_terms{};
	std::size_t source_norm_roots{};
	std::size_t gram_cells{};
	std::size_t scalar_dot_terms{};
	std::size_t sqrt_binary_search_fallbacks{};
	auto operator==(UnitaryProofWork const&) const -> bool = default;
};

[[nodiscard]] auto make_unitary_with_capture(Eigen::MatrixXcd,
                                             ValidationTolerance,
                                             NumericEnvironmentCapture)
		-> std::expected<UnitaryHandle, BuildError>;
[[nodiscard]] auto make_unitary_with_capture_and_work(Eigen::MatrixXcd,
                                                      ValidationTolerance,
                                                      NumericEnvironmentCapture,
                                                      UnitaryProofWork&)
		-> std::expected<UnitaryHandle, BuildError>;
[[nodiscard]] auto make_isometry_with_capture(Eigen::MatrixXcd,
                                              ValidationTolerance,
                                              NumericEnvironmentCapture)
		-> std::expected<IsometryHandle, BuildError>;
[[nodiscard]] auto make_diagonal_with_capture(Eigen::VectorXcd,
                                              ValidationTolerance,
                                              NumericEnvironmentCapture)
		-> std::expected<DiagonalHandle, BuildError>;
[[nodiscard]] auto make_dense_projector_with_capture(Eigen::MatrixXcd,
                                                     ValidationTolerance,
                                                     NumericEnvironmentCapture)
		-> std::expected<DenseProjectorHandle, BuildError>;

}  // namespace testing
}  // namespace qsvt_tools::circuit
