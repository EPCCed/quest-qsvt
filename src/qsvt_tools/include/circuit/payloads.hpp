#pragma once

#include <circuit/errors.hpp>

#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::circuit {

class PayloadFactoryAccess;
class PayloadContentAccess;
class PayloadNumericsAccess;

namespace detail {
template <class Value>
class PayloadContent;
class ProjectorDescriptor;
}  // namespace detail

class UnitaryPayload;
class IsometryPayload;
class DiagonalPayload;
class PauliPayload;
class DenseProjectorPayload;
using UnitaryHandle = std::shared_ptr<UnitaryPayload const>;
using IsometryHandle = std::shared_ptr<IsometryPayload const>;
using DiagonalHandle = std::shared_ptr<DiagonalPayload const>;
using PauliHandle = std::shared_ptr<PauliPayload const>;
using DenseProjectorHandle = std::shared_ptr<DenseProjectorPayload const>;

/** Relative tolerance used only during payload admission proofs. */
struct ValidationTolerance {
	double relative = 1e-10;
};

/**
 * Admit immutable payload descriptors.
 *
 * Numerical factories reject non-finite or structurally invalid values and
 * retain proof bounds plus the numerical-environment fingerprint in each
 * descriptor. Immutable numerical content is a separate value object: equal
 * content may later be pooled without merging independently admitted
 * descriptors or discarding their evidence. Signed zero is normalized only
 * for exact-content identity, not by mutating the exposed numerical value.
 *
 * Descriptors support copy construction, including from rvalues, without
 * changing the source. Copy and move assignment are intentionally unavailable:
 * a retained descriptor must never replace its content or admission evidence.
 * Reassign the owning handle to select another descriptor.
 */
[[nodiscard]] auto make_unitary(Eigen::MatrixXcd value,
                                ValidationTolerance tolerance = {})
		-> std::expected<UnitaryHandle, BuildError>;
[[nodiscard]] auto make_isometry(Eigen::MatrixXcd value,
                                 ValidationTolerance tolerance = {})
		-> std::expected<IsometryHandle, BuildError>;
[[nodiscard]] auto make_diagonal(Eigen::VectorXcd value,
                                 ValidationTolerance tolerance = {})
		-> std::expected<DiagonalHandle, BuildError>;
[[nodiscard]] auto make_pauli_word(std::string value)
		-> std::expected<PauliHandle, BuildError>;
[[nodiscard]] auto make_dense_projector(Eigen::MatrixXcd value,
                                        ValidationTolerance tolerance = {})
		-> std::expected<DenseProjectorHandle, BuildError>;

/** Factory-admitted unitary descriptor retaining content and proof evidence. */
class UnitaryPayload final {
 public:
	/** Copy the admitted descriptor without modifying its source. */
	UnitaryPayload(UnitaryPayload const&) noexcept = default;
	auto operator=(UnitaryPayload const&) -> UnitaryPayload& = delete;
	auto operator=(UnitaryPayload&&) -> UnitaryPayload& = delete;

	[[nodiscard]] auto value() const noexcept -> Eigen::MatrixXcd const&;
	[[nodiscard]] auto bytes() const noexcept -> std::size_t;

 private:
	struct FingerprintStorage final {
		std::uint32_t proof_model_version{};
		int rounding_mode{};
		bool gradual_underflow{};
		std::uint64_t relevant_fp_control_bits{};
	};
	struct NumericsStorage final {
		std::size_t dimension{};
		double left_gram_error_bound{};
		double right_gram_error_bound{};
		double max_row_norm_bound{};
		double max_column_norm_bound{};
	};
	UnitaryPayload(
			std::shared_ptr<detail::PayloadContent<Eigen::MatrixXcd> const> content,
			FingerprintStorage,
			NumericsStorage);
	std::shared_ptr<detail::PayloadContent<Eigen::MatrixXcd> const> content_;
	FingerprintStorage fingerprint_;
	NumericsStorage numerics_;

	friend class PayloadFactoryAccess;
	friend class PayloadContentAccess;
	friend class PayloadNumericsAccess;
};

/** Factory-admitted isometry descriptor retaining content and proof evidence. */
class IsometryPayload final {
 public:
	/** Copy the admitted descriptor without modifying its source. */
	IsometryPayload(IsometryPayload const&) noexcept = default;
	auto operator=(IsometryPayload const&) -> IsometryPayload& = delete;
	auto operator=(IsometryPayload&&) -> IsometryPayload& = delete;

	[[nodiscard]] auto value() const noexcept -> Eigen::MatrixXcd const&;
	[[nodiscard]] auto bytes() const noexcept -> std::size_t;

 private:
	struct FingerprintStorage final {
		std::uint32_t proof_model_version{};
		int rounding_mode{};
		bool gradual_underflow{};
		std::uint64_t relevant_fp_control_bits{};
	};
	struct NumericsStorage final {
		std::size_t rows{};
		std::size_t columns{};
		double gram_operator_norm_bound{};
		double max_row_norm_bound{};
	};
	IsometryPayload(
			std::shared_ptr<detail::PayloadContent<Eigen::MatrixXcd> const> content,
			FingerprintStorage,
			NumericsStorage);
	std::shared_ptr<detail::PayloadContent<Eigen::MatrixXcd> const> content_;
	FingerprintStorage fingerprint_;
	NumericsStorage numerics_;

	friend class PayloadFactoryAccess;
	friend class PayloadContentAccess;
	friend class PayloadNumericsAccess;
};

/** Factory-admitted unit-modulus diagonal descriptor and proof evidence. */
class DiagonalPayload final {
 public:
	/** Copy the admitted descriptor without modifying its source. */
	DiagonalPayload(DiagonalPayload const&) noexcept = default;
	auto operator=(DiagonalPayload const&) -> DiagonalPayload& = delete;
	auto operator=(DiagonalPayload&&) -> DiagonalPayload& = delete;

	[[nodiscard]] auto value() const noexcept -> Eigen::VectorXcd const&;
	[[nodiscard]] auto bytes() const noexcept -> std::size_t;

 private:
	struct FingerprintStorage final {
		std::uint32_t proof_model_version{};
		int rounding_mode{};
		bool gradual_underflow{};
		std::uint64_t relevant_fp_control_bits{};
	};
	struct NumericsStorage final {
		std::size_t dimension{};
		double max_modulus_error_bound{};
	};
	DiagonalPayload(
			std::shared_ptr<detail::PayloadContent<Eigen::VectorXcd> const> content,
			FingerprintStorage,
			NumericsStorage);
	std::shared_ptr<detail::PayloadContent<Eigen::VectorXcd> const> content_;
	FingerprintStorage fingerprint_;
	NumericsStorage numerics_;

	friend class PayloadFactoryAccess;
	friend class PayloadContentAccess;
	friend class PayloadNumericsAccess;
};

/** Factory-admitted exact Pauli-word descriptor. */
class PauliPayload final {
 public:
	/** Copy the admitted descriptor without modifying its source. */
	PauliPayload(PauliPayload const&) noexcept = default;
	auto operator=(PauliPayload const&) -> PauliPayload& = delete;
	auto operator=(PauliPayload&&) -> PauliPayload& = delete;

	[[nodiscard]] auto value() const noexcept -> std::string const&;
	[[nodiscard]] auto bytes() const noexcept -> std::size_t;

 private:
	PauliPayload(
			std::shared_ptr<detail::PayloadContent<std::string> const> content);
	std::shared_ptr<detail::PayloadContent<std::string> const> content_;

	friend auto make_pauli_word(std::string)
			-> std::expected<PauliHandle, BuildError>;
	friend class PayloadContentAccess;
};

/** Factory-admitted Hermitian-idempotent descriptor and proof evidence. */
class DenseProjectorPayload final {
 public:
	/** Copy the admitted descriptor without modifying its source. */
	DenseProjectorPayload(DenseProjectorPayload const&) noexcept = default;
	auto operator=(DenseProjectorPayload const&)
			-> DenseProjectorPayload& = delete;
	auto operator=(DenseProjectorPayload&&) -> DenseProjectorPayload& = delete;

	[[nodiscard]] auto value() const noexcept -> Eigen::MatrixXcd const&;
	[[nodiscard]] auto bytes() const noexcept -> std::size_t;

 private:
	struct FingerprintStorage final {
		std::uint32_t proof_model_version{};
		int rounding_mode{};
		bool gradual_underflow{};
		std::uint64_t relevant_fp_control_bits{};
	};
	struct NumericsStorage final {
		std::size_t dimension{};
		double antihermitian_error_bound{};
		double left_idempotence_error_bound{};
		double right_idempotence_error_bound{};
		double max_entry_bound{};
		double max_row_norm_bound{};
		double max_column_norm_bound{};
	};
	DenseProjectorPayload(
			std::shared_ptr<detail::PayloadContent<Eigen::MatrixXcd> const> content,
			FingerprintStorage,
			NumericsStorage);
	std::shared_ptr<detail::PayloadContent<Eigen::MatrixXcd> const> content_;
	FingerprintStorage fingerprint_;
	NumericsStorage numerics_;

	friend class PayloadFactoryAccess;
	friend class PayloadContentAccess;
	friend class PayloadNumericsAccess;
};

/** Structural projector whose sorted unique indices select basis states. */
struct CoordinateProjector {
	std::size_t dimension;
	std::vector<std::size_t> basis_indices;
};

struct IsometryProjector {
	IsometryHandle isometry;
};

struct DenseProjector {
	DenseProjectorHandle projector;
};

using Projector =
		std::variant<CoordinateProjector, IsometryProjector, DenseProjector>;

/**
 * Factory-admitted immutable projector descriptor.
 *
 * The alternative preserves coordinate structure or the nested isometry/dense
 * descriptor. Descriptor identity remains distinct from exact nested content.
 */
class ProjectorHandle final {
 public:
	ProjectorHandle() noexcept = default;
	ProjectorHandle(ProjectorHandle const&) noexcept = default;
	ProjectorHandle(ProjectorHandle&&) noexcept = default;
	auto operator=(ProjectorHandle const&) noexcept -> ProjectorHandle& = default;
	auto operator=(ProjectorHandle&&) noexcept -> ProjectorHandle& = default;
	~ProjectorHandle() = default;

	[[nodiscard]] explicit operator bool() const noexcept {
		return static_cast<bool>(owner_);
	}
	[[nodiscard]] auto get() const noexcept -> Projector const*;
	[[nodiscard]] auto operator*() const noexcept -> Projector const&;
	[[nodiscard]] auto operator->() const noexcept -> Projector const*;

	friend auto operator==(ProjectorHandle const&,
	                       ProjectorHandle const&) noexcept -> bool = default;
	friend auto operator==(ProjectorHandle const& handle, std::nullptr_t) noexcept
			-> bool {
		return !handle;
	}

 private:
	explicit ProjectorHandle(
			std::shared_ptr<detail::ProjectorDescriptor const> owner) noexcept
			: owner_{std::move(owner)} {}

	std::shared_ptr<detail::ProjectorDescriptor const> owner_;

	friend class PayloadFactoryAccess;
	friend class PayloadContentAccess;
};

[[nodiscard]] auto make_projector(CoordinateProjector projector)
		-> std::expected<ProjectorHandle, BuildError>;
[[nodiscard]] auto make_projector(IsometryProjector projector)
		-> std::expected<ProjectorHandle, BuildError>;
[[nodiscard]] auto make_projector(DenseProjector projector)
		-> std::expected<ProjectorHandle, BuildError>;

}  // namespace qsvt_tools::circuit
