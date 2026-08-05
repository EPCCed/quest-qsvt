#pragma once

#include <quest.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <type_traits>

namespace qsvt_tools::backend::quest::detail {

namespace testing {
struct UnitaryFlagIdentityProbe;
}  // namespace testing

class UnitaryFlagIdentityPrefix {
 protected:
	UnitaryFlagIdentityPrefix() noexcept = default;

 private:
	[[maybe_unused]] std::uintptr_t const guard_{0x51A17E1U};
};

/** Equality-only identity for QuEST's private unitarity-cache flag. */
class UnitaryFlagIdentity final : private UnitaryFlagIdentityPrefix {
 public:
	UnitaryFlagIdentity(UnitaryFlagIdentity const& other) noexcept
			: UnitaryFlagIdentityPrefix{}, address_{other.address_} {}
	auto operator=(UnitaryFlagIdentity const& other) noexcept
			-> UnitaryFlagIdentity& {
		address_ = other.address_;
		return *this;
	}
	[[nodiscard]] auto operator==(UnitaryFlagIdentity const&) const noexcept
			-> bool;

 private:
	explicit UnitaryFlagIdentity(int const* address) noexcept
			: UnitaryFlagIdentityPrefix{}, address_{address} {}

	int const* address_;

	friend class QuestNativeApi;
	friend struct testing::UnitaryFlagIdentityProbe;
};

inline auto UnitaryFlagIdentity::operator==(
		UnitaryFlagIdentity const& other) const noexcept -> bool {
	return address_ == other.address_;
}

namespace testing {

struct UnitaryFlagIdentityProbe final {
	[[nodiscard]] static auto capture(int const* address) noexcept
			-> UnitaryFlagIdentity {
		return UnitaryFlagIdentity{address};
	}
};

}  // namespace testing

enum class NativeErrorCode : std::uint8_t {
	environment_inactive,
	operation_failed,
};

enum class NativeOperation : std::uint8_t {
	create,
	write,
	sync,
	apply,
	probability,
	scale,
};

enum class NativeResourceKind : std::uint8_t {
	none,
	dense,
	diagonal,
};

/**
 * Non-owning callbacks for observing native matrix lifetimes.
 *
 * The pointed-to context must outlive the QuestNativeApi using this observer.
 * Callbacks run synchronously after a successful QuEST create or destroy call
 * and are required to be allocation-free as part of this source-private
 * diagnostic contract.
 */
struct NativeLifetimeObserverRef final {
	void* context{};
	void (*created)(void*, NativeResourceKind) noexcept {};
	void (*destroyed)(void*, NativeResourceKind) noexcept {};

	constexpr void observe_created(NativeResourceKind resource) const noexcept {
		if (created != nullptr) {
			created(context, resource);
		}
	}

	constexpr void observe_destroyed(NativeResourceKind resource) const noexcept {
		if (destroyed != nullptr) {
			destroyed(context, resource);
		}
	}
};

struct NativeError final {
	NativeErrorCode code{};
	NativeOperation operation{};
	NativeResourceKind resource{};
	std::optional<std::size_t> attempt_ordinal{};
	auto operator==(NativeError const&) const -> bool = default;
};

template <class Api>
concept NativeCompMatrApi =
		std::is_nothrow_move_constructible_v<typename Api::CompMatrix> &&
		std::is_nothrow_move_assignable_v<typename Api::CompMatrix> &&
		std::is_nothrow_destructible_v<typename Api::CompMatrix> &&
		requires(Api& api,
             Api const& const_api,
             typename Api::CompMatrix& matrix,
             std::uint32_t qubits,
             std::size_t row,
             std::size_t column,
             qcomp value) {
			{ const_api.environment_active() } noexcept -> std::same_as<bool>;
			{
				api.create_comp_matrix(qubits)
			} -> std::same_as<std::expected<typename Api::CompMatrix, NativeError>>;
			{
				api.write_comp(matrix, row, column, value)
			} -> std::same_as<std::expected<void, NativeError>>;
			{
				api.sync_comp(matrix)
			} -> std::same_as<std::expected<void, NativeError>>;
			{
				const_api.comp_unitary_flag_identity(matrix)
			} noexcept -> std::same_as<UnitaryFlagIdentity>;
			{ api.invalidate_comp_unitary(matrix) } noexcept -> std::same_as<void>;
			{ api.destroy_comp(matrix) } noexcept -> std::same_as<void>;
		};

template <class Api>
concept NativeDiagMatrApi =
		std::is_nothrow_move_constructible_v<typename Api::DiagMatrix> &&
		std::is_nothrow_move_assignable_v<typename Api::DiagMatrix> &&
		std::is_nothrow_destructible_v<typename Api::DiagMatrix> &&
		requires(Api& api,
             Api const& const_api,
             typename Api::DiagMatrix& matrix,
             std::uint32_t qubits,
             std::size_t index,
             qcomp value) {
			{ const_api.environment_active() } noexcept -> std::same_as<bool>;
			{
				api.create_diag_matrix(qubits)
			} -> std::same_as<std::expected<typename Api::DiagMatrix, NativeError>>;
			{
				api.write_diag(matrix, index, value)
			} -> std::same_as<std::expected<void, NativeError>>;
			{
				api.sync_diag(matrix)
			} -> std::same_as<std::expected<void, NativeError>>;
			{ api.destroy_diag(matrix) } noexcept -> std::same_as<void>;
		};

template <class Api>
concept NativeStatevectorApi = requires(Api& api,
                                        Qureg destination,
                                        Qureg source,
                                        std::uint32_t qubits,
                                        int qubit,
                                        int outcome,
                                        std::span<qcomp> coefficients,
                                        std::span<Qureg> components) {
	{
		api.create_statevector(qubits)
	} -> std::same_as<std::expected<Qureg, NativeError>>;
	{ api.destroy_statevector(destination) } noexcept -> std::same_as<void>;
	{
		api.initialize_zero(destination)
	} -> std::same_as<std::expected<void, NativeError>>;
	{
		api.clone_statevector(destination, source)
	} -> std::same_as<std::expected<void, NativeError>>;
	{
		api.weighted_sum_statevectors(destination, coefficients, components)
	} -> std::same_as<std::expected<void, NativeError>>;
	{
		api.qubit_outcome_probability(source, qubit, outcome)
	} -> std::same_as<std::expected<double, NativeError>>;
};

class QuestNativeApi final {
 public:
	using CompMatrix = CompMatr;
	using DiagMatrix = DiagMatr;

	QuestNativeApi() = default;
	~QuestNativeApi() = default;
	QuestNativeApi(QuestNativeApi const&) = delete;
	auto operator=(QuestNativeApi const&) -> QuestNativeApi& = delete;
	QuestNativeApi(QuestNativeApi&&) = delete;
	auto operator=(QuestNativeApi&&) -> QuestNativeApi& = delete;

	[[nodiscard]] auto environment_active() const noexcept -> bool;
	void set_lifetime_observer(NativeLifetimeObserverRef observer) noexcept;

	[[nodiscard]] auto create_comp_matrix(std::uint32_t qubits)
			-> std::expected<CompMatrix, NativeError>;
	[[nodiscard]] auto write_comp(CompMatrix& matrix,
	                              std::size_t row,
	                              std::size_t column,
	                              qcomp value)
			-> std::expected<void, NativeError>;
	[[nodiscard]] auto sync_comp(CompMatrix& matrix)
			-> std::expected<void, NativeError>;
	[[nodiscard]] auto comp_unitary_flag_identity(
			CompMatrix const& matrix) const noexcept -> UnitaryFlagIdentity;
	void invalidate_comp_unitary(CompMatrix& matrix) noexcept;
	void destroy_comp(CompMatrix& matrix) noexcept;
	[[nodiscard]] auto apply_basis_projector(Qureg,
	                                         std::span<int> qubits,
	                                         std::span<int> states)
			-> std::expected<void, NativeError>;
	[[nodiscard]] auto left_apply_comp(Qureg,
	                                   std::span<int> targets,
	                                   CompMatrix const&)
			-> std::expected<void, NativeError>;
	[[nodiscard]] auto left_apply_diag(Qureg,
	                                   std::span<int> targets,
	                                   DiagMatrix const&)
			-> std::expected<void, NativeError>;
	[[nodiscard]] auto total_probability(Qureg)
			-> std::expected<double, NativeError>;
	[[nodiscard]] auto scale_statevector(Qureg, double)
			-> std::expected<void, NativeError>;
	[[nodiscard]] auto create_statevector(std::uint32_t qubits)
			-> std::expected<Qureg, NativeError>;
	void destroy_statevector(Qureg&) noexcept;
	[[nodiscard]] auto initialize_zero(Qureg) -> std::expected<void, NativeError>;
	[[nodiscard]] auto clone_statevector(Qureg destination, Qureg source)
			-> std::expected<void, NativeError>;
	[[nodiscard]] auto weighted_sum_statevectors(Qureg destination,
	                                             std::span<qcomp> coefficients,
	                                             std::span<Qureg> components)
			-> std::expected<void, NativeError>;
	[[nodiscard]] auto qubit_outcome_probability(Qureg, int qubit, int outcome)
			-> std::expected<double, NativeError>;

	[[nodiscard]] auto create_diag_matrix(std::uint32_t qubits)
			-> std::expected<DiagMatrix, NativeError>;
	[[nodiscard]] auto write_diag(DiagMatrix& matrix,
	                              std::size_t index,
	                              qcomp value)
			-> std::expected<void, NativeError>;
	[[nodiscard]] auto sync_diag(DiagMatrix& matrix)
			-> std::expected<void, NativeError>;
	void destroy_diag(DiagMatrix& matrix) noexcept;

 private:
	NativeLifetimeObserverRef lifetime_observer_{};
};

static_assert(NativeCompMatrApi<QuestNativeApi>);
static_assert(NativeDiagMatrApi<QuestNativeApi>);
static_assert(NativeStatevectorApi<QuestNativeApi>);

}  // namespace qsvt_tools::backend::quest::detail
