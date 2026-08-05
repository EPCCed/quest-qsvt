#include "detail/unitary_certificate.hpp"

#include "detail/native_execution.hpp"
#include "detail/structured_scratch.hpp"

#include <bit>
#include <cassert>
#include <cstdint>
#include <memory>
#include <utility>

namespace qsvt_tools::backend::quest::detail {
namespace {

[[nodiscard]] auto issue(CertificateIssueCode code, std::size_t instruction)
		-> CertificateError {
	return CertificateError{std::in_place_type<CertificateIssue>, code,
	                        instruction};
}

void mark_comp_unitary(CompMatr const& matrix) noexcept {
	assert(matrix.isApproxUnitary != nullptr);
	*matrix.isApproxUnitary = 1;
}

}  // namespace

struct UnitaryCertificateAccess final {
	[[nodiscard]] static auto execute(CertifiedCompMatrRef,
	                                  UnitaryProof,
	                                  void*,
	                                  testing::ErasedCertifiedApply)
			-> std::expected<void, CertificateError>;
	[[nodiscard]] static auto execute_dense(CertifiedCompMatrRef,
	                                        UnitaryProof,
	                                        CertifiedDenseApplication const&)
			-> std::expected<void, CertificateError>;
};

CertifiedCompMatrRef::CertifiedCompMatrRef(
		CompMatr const& matrix,
		CompMatr const* expected_matrix_identity,
		UnitaryFlagIdentity expected_flag_identity,
		std::uint64_t const* content_generation_identity,
		std::uint64_t const* ready_generation_identity,
		bool const* ready_identity,
		std::uint64_t generation,
		ProofContext context) noexcept
		: matrix_{std::addressof(matrix)},
			expected_matrix_identity_{expected_matrix_identity},
			flag_identity_{std::move(expected_flag_identity)},
			content_generation_identity_{content_generation_identity},
			ready_generation_identity_{ready_generation_identity},
			ready_identity_{ready_identity},
			generation_{generation},
			context_{context} {}

CertifiedCompMatrRef::CertifiedCompMatrRef(
		CertifiedCompMatrRef&& other) noexcept
		: matrix_{std::exchange(other.matrix_, nullptr)},
			expected_matrix_identity_{
					std::exchange(other.expected_matrix_identity_, nullptr)},
			flag_identity_{other.flag_identity_},
			content_generation_identity_{
					std::exchange(other.content_generation_identity_, nullptr)},
			ready_generation_identity_{
					std::exchange(other.ready_generation_identity_, nullptr)},
			ready_identity_{std::exchange(other.ready_identity_, nullptr)},
			generation_{std::exchange(other.generation_, 0U)},
			context_{other.context_} {}

auto bind_scratch_certificate(SynchronizedScratchRef<CompMatr> const& scratch,
                              ProofContext context) noexcept
		-> CertifiedCompMatrRef {
	context.application = scratch.application;
	return CertifiedCompMatrRef{*scratch.matrix_,
	                            scratch.matrix_,
	                            scratch.flag_identity_,
	                            scratch.content_generation_identity,
	                            scratch.ready_generation_identity,
	                            scratch.ready_identity,
	                            scratch.generation,
	                            context};
}

auto UnitaryCertificateAccess::execute(CertifiedCompMatrRef matrix,
                                       UnitaryProof proof,
                                       void* apply_context,
                                       testing::ErasedCertifiedApply apply)
		-> std::expected<void, CertificateError> {
	auto const instruction = matrix.context_.instruction_index;
	if (matrix.matrix_ == nullptr ||
	    matrix.matrix_ != matrix.expected_matrix_identity_) {
		return std::unexpected(
				issue(CertificateIssueCode::matrix_identity_mismatch, instruction));
	}
	if (matrix.matrix_->isApproxUnitary == nullptr) {
		return std::unexpected(
				issue(CertificateIssueCode::flag_identity_mismatch, instruction));
	}
	if (QuestNativeApi{}.comp_unitary_flag_identity(*matrix.matrix_) !=
	    matrix.flag_identity_) {
		return std::unexpected(
				issue(CertificateIssueCode::flag_identity_mismatch, instruction));
	}
	auto const flag_state = *matrix.matrix_->isApproxUnitary;
	if (flag_state != -1 && flag_state != 1) {
		return std::unexpected(
				issue(CertificateIssueCode::flag_state_mismatch, instruction));
	}
	if (matrix.ready_identity_ == nullptr || !*matrix.ready_identity_) {
		return std::unexpected(issue(CertificateIssueCode::not_ready, instruction));
	}
	if (matrix.content_generation_identity_ == nullptr ||
	    matrix.ready_generation_identity_ == nullptr ||
	    *matrix.content_generation_identity_ != matrix.generation_ ||
	    *matrix.ready_generation_identity_ != matrix.generation_) {
		return std::unexpected(
				issue(CertificateIssueCode::generation_mismatch, instruction));
	}
	auto const& proof_context = proof.context();
	if (matrix.context_.fingerprint != proof_context.fingerprint) {
		return std::unexpected(
				issue(CertificateIssueCode::fingerprint_mismatch, instruction));
	}
	if (std::bit_cast<std::uint64_t>(matrix.context_.epsilon) !=
	    std::bit_cast<std::uint64_t>(proof_context.epsilon)) {
		return std::unexpected(
				issue(CertificateIssueCode::epsilon_mismatch, instruction));
	}
	if (matrix.context_.instruction_index != proof_context.instruction_index) {
		return std::unexpected(
				issue(CertificateIssueCode::instruction_mismatch, instruction));
	}
	if (!application_key_is_valid(matrix.context_.application) ||
	    !application_key_is_valid(proof_context.application)) {
		return std::unexpected(
				issue(CertificateIssueCode::invalid_application, instruction));
	}
	if (matrix.context_.application != proof_context.application) {
		return std::unexpected(
				issue(CertificateIssueCode::application_mismatch, instruction));
	}
	if (!UnitaryCertificate::proof_is_certified(proof)) {
		return std::unexpected(
				issue(CertificateIssueCode::uncertified_proof, instruction));
	}

	[[maybe_unused]] auto const certificate = UnitaryCertificate{*matrix.matrix_};
	assert(certificate.matrix_identity_ == matrix.matrix_);
	mark_comp_unitary(*matrix.matrix_);
	auto applied = apply(apply_context, *matrix.matrix_);
	if (!applied) {
		return std::unexpected(CertificateError{applied.error()});
	}
	return {};
}

auto UnitaryCertificateAccess::execute_dense(
		CertifiedCompMatrRef matrix,
		UnitaryProof proof,
		CertifiedDenseApplication const& application)
		-> std::expected<void, CertificateError> {
	auto apply =
			[](void* erased,
	       CompMatr const& certified) -> std::expected<void, NativeError> {
		auto const& request =
				*static_cast<CertifiedDenseApplication const*>(erased);
		return request.execution.apply_dense(request.qureg, request.targets,
		                                     request.controls,
		                                     request.control_states, certified);
	};
	auto request = application;
	return execute(std::move(matrix), std::move(proof), std::addressof(request),
	               apply);
}

auto with_unitary_certificate(CertifiedCompMatrRef matrix,
                              UnitaryProof proof,
                              DenseApplication const& application)
		-> std::expected<void, CertificateError> {
	auto apply =
			[](void* erased,
	       CompMatr const& certified) -> std::expected<void, NativeError> {
		auto const& request = *static_cast<DenseApplication const*>(erased);
		assert(!request.targets.empty());
		assert(std::in_range<int>(request.targets.size()));
		if (request.controls.empty()) {
			applyCompMatr(request.qureg, request.targets.data(),
			              static_cast<int>(request.targets.size()), certified);
			return {};
		}
		assert(request.controls.size() == request.control_states.size());
		assert(std::in_range<int>(request.controls.size()));
		applyMultiStateControlledCompMatr(
				request.qureg, request.controls.data(), request.control_states.data(),
				static_cast<int>(request.controls.size()), request.targets.data(),
				static_cast<int>(request.targets.size()), certified);
		return {};
	};
	auto request = application;
	return UnitaryCertificateAccess::execute(std::move(matrix), std::move(proof),
	                                         std::addressof(request), apply);
}

auto with_unitary_certificate(CertifiedCompMatrRef matrix,
                              UnitaryProof proof,
                              CertifiedDenseApplication const& application)
		-> std::expected<void, CertificateError> {
	return UnitaryCertificateAccess::execute_dense(std::move(matrix),
	                                               std::move(proof), application);
}

auto testing::with_unitary_certificate_erased(CertifiedCompMatrRef matrix,
                                              UnitaryProof proof,
                                              void* apply_context,
                                              ErasedCertifiedApply apply)
		-> std::expected<void, CertificateError> {
	return UnitaryCertificateAccess::execute(std::move(matrix), std::move(proof),
	                                         apply_context, apply);
}

auto testing::UnitaryCertificateProbe::bind(
		CompMatr const& matrix,
		CompMatr const* expected_matrix_identity,
		UnitaryFlagIdentity expected_flag_identity,
		std::uint64_t const* content_generation_identity,
		std::uint64_t const* ready_generation_identity,
		bool const* ready_identity,
		std::uint64_t generation,
		ProofContext context) noexcept -> CertifiedCompMatrRef {
	return CertifiedCompMatrRef{matrix,
	                            expected_matrix_identity,
	                            std::move(expected_flag_identity),
	                            content_generation_identity,
	                            ready_generation_identity,
	                            ready_identity,
	                            generation,
	                            context};
}

auto testing::UnitaryProofProbe::uncertified(UnitaryProof proof) noexcept
		-> UnitaryProof {
	proof.certified_ = false;
	return proof;
}

}  // namespace qsvt_tools::backend::quest::detail
