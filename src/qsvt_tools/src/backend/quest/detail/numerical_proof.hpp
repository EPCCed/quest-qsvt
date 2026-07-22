#pragma once

#include "application_identity.hpp"
#include "structured_scratch.hpp"

#include <circuit/numeric_environment.hpp>
#include <gates/traits.hpp>

#include <quest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>

namespace qsvt_tools::backend::quest::detail {

struct NumericalProofAccess;
namespace testing {
struct UnitaryProofProbe;
}  // namespace testing

enum class PreparedValueIssue : std::uint8_t {
	invalid_axis,
};

struct PreparedCompMatr1 final {
	CompMatr1 matrix{};
};

struct PreparedCompMatr2 final {
	CompMatr2 matrix{};
};

struct PreparedDiagMatr1 final {
	DiagMatr1 matrix{};
};

enum class ProofIssueCode : std::uint8_t {
	invalid_input,
	nonfinite_result,
	proof_model_range,
	size_overflow,
	tolerance_exceeded,
};

enum class ProofField : std::uint8_t {
	epsilon,
	dimension,
	dense_dot_operations,
	isometry_dot_operations,
	projector_dot_operations,
	axis_norm,
	coefficient,
	arithmetic,
};

struct ProofIssue final {
	ProofIssueCode code{};
	ProofField field{};
	auto operator==(ProofIssue const&) const -> bool = default;
};

struct ProofContext final {
	circuit::NumericEnvironmentFingerprint fingerprint{};
	double epsilon{};
	std::size_t instruction_index{};
	ApplicationIdentity application{};
};

class UnitaryProof final {
 public:
	UnitaryProof(UnitaryProof const&) noexcept = default;
	UnitaryProof(UnitaryProof&&) noexcept = default;
	auto operator=(UnitaryProof const&) noexcept -> UnitaryProof& = default;
	auto operator=(UnitaryProof&&) noexcept -> UnitaryProof& = default;
	~UnitaryProof() = default;

	[[nodiscard]] auto required_epsilon() const noexcept -> double {
		return required_epsilon_;
	}
	[[nodiscard]] auto context() const noexcept -> ProofContext const& {
		return context_;
	}

 private:
	explicit UnitaryProof(double required_epsilon,
	                      ProofContext context,
	                      bool certified = true) noexcept
			: required_epsilon_{required_epsilon},
				context_{context},
				certified_{certified} {}

	double required_epsilon_{};
	ProofContext context_{};
	bool certified_{};

	friend auto prove_dense(circuit::UnitaryNumerics const&,
	                        gates::Orientation,
	                        ProofContext const&)
			-> std::expected<UnitaryProof, ProofIssue>;
	friend auto prove_diagonal(circuit::DiagonalNumerics const&,
	                           ProofContext const&)
			-> std::expected<UnitaryProof, ProofIssue>;
	friend auto prove_inline(PreparedCompMatr1 const&, ProofContext const&)
			-> std::expected<UnitaryProof, ProofIssue>;
	friend auto prove_inline(PreparedCompMatr2 const&, ProofContext const&)
			-> std::expected<UnitaryProof, ProofIssue>;
	friend auto prove_inline(PreparedDiagMatr1 const&, ProofContext const&)
			-> std::expected<UnitaryProof, ProofIssue>;
	friend auto prove_axis_rotation(PreparedCompMatr1 const&,
	                                std::array<double, 3> const&,
	                                ProofContext const&)
			-> std::expected<UnitaryProof, ProofIssue>;
	friend auto prove_isometry_projector(circuit::IsometryNumerics const&,
	                                     ProjectorCoefficients const&,
	                                     ProofContext const&)
			-> std::expected<UnitaryProof, ProofIssue>;
	friend auto prove_dense_projector(circuit::ProjectorNumerics const&,
	                                  ProjectorView,
	                                  ProjectorCoefficients const&,
	                                  ProofContext const&)
			-> std::expected<UnitaryProof, ProofIssue>;
	friend struct testing::UnitaryProofProbe;
	friend struct NumericalProofAccess;
	friend class UnitaryCertificate;
};

[[nodiscard]] auto prove_dense(circuit::UnitaryNumerics const&,
                               gates::Orientation,
                               ProofContext const&)
		-> std::expected<UnitaryProof, ProofIssue>;
[[nodiscard]] auto prove_diagonal(circuit::DiagonalNumerics const&,
                                  ProofContext const&)
		-> std::expected<UnitaryProof, ProofIssue>;
[[nodiscard]] auto prove_inline(PreparedCompMatr1 const&, ProofContext const&)
		-> std::expected<UnitaryProof, ProofIssue>;
[[nodiscard]] auto prove_inline(PreparedCompMatr2 const&, ProofContext const&)
		-> std::expected<UnitaryProof, ProofIssue>;
[[nodiscard]] auto prove_inline(PreparedDiagMatr1 const&, ProofContext const&)
		-> std::expected<UnitaryProof, ProofIssue>;
[[nodiscard]] auto prove_axis_rotation(PreparedCompMatr1 const&,
                                       std::array<double, 3> const&,
                                       ProofContext const&)
		-> std::expected<UnitaryProof, ProofIssue>;
[[nodiscard]] auto prove_isometry_projector(circuit::IsometryNumerics const&,
                                            ProjectorCoefficients const&,
                                            ProofContext const&)
		-> std::expected<UnitaryProof, ProofIssue>;
[[nodiscard]] auto prove_dense_projector(circuit::ProjectorNumerics const&,
                                         ProjectorView,
                                         ProjectorCoefficients const&,
                                         ProofContext const&)
		-> std::expected<UnitaryProof, ProofIssue>;

namespace testing {

struct ProjectorProofTerms final {
	double diagonal_subtraction{};
	double without_diagonal_subtraction{};
	double required_epsilon{};
};

struct UnitaryProofProbe final {
	[[nodiscard]] static auto uncertified(UnitaryProof proof) noexcept
			-> UnitaryProof;
};

[[nodiscard]] auto projector_proof_terms(std::size_t dimension,
                                         double antihermitian,
                                         double idempotence,
                                         double max_entry,
                                         double max_row_norm,
                                         ProjectorCoefficients const&)
		-> std::expected<ProjectorProofTerms, ProofIssue>;

}  // namespace testing

[[nodiscard]] auto prepare_hadamard() noexcept -> PreparedCompMatr1;
[[nodiscard]] auto prepare_t(gates::Orientation) noexcept -> PreparedDiagMatr1;
[[nodiscard]] auto prepare_rotate_x(double, gates::Orientation) noexcept
		-> PreparedCompMatr1;
[[nodiscard]] auto prepare_rotate_y(double, gates::Orientation) noexcept
		-> PreparedCompMatr1;
[[nodiscard]] auto prepare_rotate_z(double, gates::Orientation) noexcept
		-> PreparedDiagMatr1;
[[nodiscard]] auto prepare_axis_rotation(double,
                                         std::array<double, 3> const&,
                                         gates::Orientation) noexcept
		-> std::expected<PreparedCompMatr1, PreparedValueIssue>;
[[nodiscard]] auto prepare_sqrt_swap(gates::Orientation) noexcept
		-> PreparedCompMatr2;
[[nodiscard]] auto prepare_gqsvt_rotation(double,
                                          double,
                                          double,
                                          gates::Orientation) noexcept
		-> PreparedCompMatr1;
[[nodiscard]] auto prepare_structural_shift(double, gates::Orientation) noexcept
		-> PreparedDiagMatr1;

}  // namespace qsvt_tools::backend::quest::detail
