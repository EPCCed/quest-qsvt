#pragma once

#include "native_api.hpp"
#include "numerical_proof.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>

namespace qsvt_tools::backend::quest::detail {

namespace testing {
struct UnitaryCertificateProbe;
}  // namespace testing

template <class Api>
	requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
class NativeMatrixCache;
template <class Matrix>
class SynchronizedScratchRef;
struct UnitaryCertificateAccess;
class NativeExecutionRef;

enum class CertificateIssueCode : std::uint8_t {
	matrix_identity_mismatch,
	flag_identity_mismatch,
	flag_state_mismatch,
	not_ready,
	generation_mismatch,
	fingerprint_mismatch,
	epsilon_mismatch,
	instruction_mismatch,
	invalid_application,
	application_mismatch,
	uncertified_proof,
};

struct CertificateIssue final {
	CertificateIssueCode code{};
	std::size_t instruction_index{};
	auto operator==(CertificateIssue const&) const -> bool = default;
};

using CertificateError = std::variant<CertificateIssue, NativeError>;

struct DenseApplication final {
	Qureg qureg{};
	std::span<int> targets;
	std::span<int> controls;
	std::span<int> control_states;
};

struct CertifiedDenseApplication final {
	NativeExecutionRef const& execution;
	Qureg qureg{};
	std::span<int> targets;
	std::span<int> controls;
	std::span<int> control_states;
};

class CertifiedCompMatrRef final {
 public:
	CertifiedCompMatrRef(CertifiedCompMatrRef const&) = delete;
	auto operator=(CertifiedCompMatrRef const&) -> CertifiedCompMatrRef& = delete;
	CertifiedCompMatrRef(CertifiedCompMatrRef&&) noexcept;
	auto operator=(CertifiedCompMatrRef&&) -> CertifiedCompMatrRef& = delete;
	~CertifiedCompMatrRef() = default;

 private:
	CertifiedCompMatrRef(CompMatr const&,
	                     CompMatr const*,
	                     UnitaryFlagIdentity,
	                     std::uint64_t const*,
	                     std::uint64_t const*,
	                     bool const*,
	                     std::uint64_t,
	                     ProofContext) noexcept;

	CompMatr const* matrix_{};
	CompMatr const* expected_matrix_identity_{};
	UnitaryFlagIdentity flag_identity_;
	std::uint64_t const* content_generation_identity_{};
	std::uint64_t const* ready_generation_identity_{};
	bool const* ready_identity_{};
	std::uint64_t generation_{};
	ProofContext context_{};

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	friend class NativeMatrixCache;
	friend struct UnitaryCertificateAccess;
	friend auto bind_scratch_certificate(SynchronizedScratchRef<CompMatr> const&,
	                                     ProofContext) noexcept
			-> CertifiedCompMatrRef;
	friend struct testing::UnitaryCertificateProbe;
};

[[nodiscard]] auto bind_scratch_certificate(
		SynchronizedScratchRef<CompMatr> const&,
		ProofContext) noexcept -> CertifiedCompMatrRef;

[[nodiscard]] auto with_unitary_certificate(CertifiedCompMatrRef,
                                            UnitaryProof,
                                            DenseApplication const&)
		-> std::expected<void, CertificateError>;

[[nodiscard]] auto with_unitary_certificate(CertifiedCompMatrRef,
                                            UnitaryProof,
                                            CertifiedDenseApplication const&)
		-> std::expected<void, CertificateError>;

template <class Value>
concept ExactPreparedNativeValue =
		std::same_as<std::remove_cvref_t<Value>, CompMatr1> ||
		std::same_as<std::remove_cvref_t<Value>, CompMatr2> ||
		std::same_as<std::remove_cvref_t<Value>, DiagMatr1> ||
		std::same_as<std::remove_cvref_t<Value>, ProjectorCoefficients>;

template <ExactPreparedNativeValue Value, class Apply>
	requires std::invocable<Apply, Value const&>
decltype(auto) with_exact_native_value(Value const& value, Apply&& apply) {
	return std::invoke(std::forward<Apply>(apply), value);
}

template <class Prepared, class Apply>
	requires requires(Prepared const& prepared, Apply&& apply) {
		with_exact_native_value(prepared.matrix, std::forward<Apply>(apply));
	}
decltype(auto) with_prepared_native_value(Prepared const& prepared,
                                          Apply&& apply) {
	return with_exact_native_value(prepared.matrix, std::forward<Apply>(apply));
}

class UnitaryCertificate final {
 public:
	UnitaryCertificate() = delete;
	UnitaryCertificate(UnitaryCertificate const&) = delete;
	auto operator=(UnitaryCertificate const&) -> UnitaryCertificate& = delete;
	UnitaryCertificate(UnitaryCertificate&&) = delete;
	auto operator=(UnitaryCertificate&&) -> UnitaryCertificate& = delete;
	~UnitaryCertificate() = default;

 private:
	explicit UnitaryCertificate(CompMatr const& matrix) noexcept
			: matrix_identity_{std::addressof(matrix)} {}
	[[nodiscard]] static auto proof_is_certified(
			UnitaryProof const& proof) noexcept -> bool {
		return proof.certified_;
	}
	CompMatr const* matrix_identity_{};

	friend struct UnitaryCertificateAccess;
};

namespace testing {

using ErasedCertifiedApply = auto (*)(void*, CompMatr const&)
		-> std::expected<void, NativeError>;

[[nodiscard]] auto with_unitary_certificate_erased(CertifiedCompMatrRef,
                                                   UnitaryProof,
                                                   void*,
                                                   ErasedCertifiedApply)
		-> std::expected<void, CertificateError>;

template <class Apply>
	requires std::invocable<Apply&, CompMatr const&> &&
           std::same_as<std::invoke_result_t<Apply&, CompMatr const&>,
                        std::expected<void, NativeError>>
[[nodiscard]] auto with_unitary_certificate(CertifiedCompMatrRef matrix,
                                            UnitaryProof proof,
                                            Apply&& apply)
		-> std::expected<void, CertificateError> {
	auto invoke =
			[](void* erased,
	       CompMatr const& certified) -> std::expected<void, NativeError> {
		return std::invoke(*static_cast<std::remove_reference_t<Apply>*>(erased),
		                   certified);
	};
	return qsvt_tools::backend::quest::detail::testing::
			with_unitary_certificate_erased(std::move(matrix), std::move(proof),
	                                    std::addressof(apply), invoke);
}

struct UnitaryCertificateProbe final {
	[[nodiscard]] static auto bind(
			CompMatr const& matrix,
			CompMatr const* expected_matrix_identity,
			UnitaryFlagIdentity expected_flag_identity,
			std::uint64_t const* content_generation_identity,
			std::uint64_t const* ready_generation_identity,
			bool const* ready_identity,
			std::uint64_t generation,
			ProofContext context) noexcept -> CertifiedCompMatrRef;
};

}  // namespace testing

}  // namespace qsvt_tools::backend::quest::detail
