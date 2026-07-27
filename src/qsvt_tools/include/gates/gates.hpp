#pragma once

#include <circuit/ir_family.hpp>
#include <circuit/payloads.hpp>
#include <circuit/values.hpp>

#include <array>
#include <Eigen/Core>
#include <span>
#include <utility>
#include <vector>

namespace qsvt_tools::gates {

class GQSVTRotation final {
 public:
	GQSVTRotation(circuit::Qubit target,
	              circuit::Radians theta,
	              circuit::Radians phi,
	              circuit::Radians lambda = circuit::Radians{0.0})
			: targets_{target}, theta_(theta), phi_(phi), lambda_(lambda) {}

	[[nodiscard]] auto targets() const noexcept
			-> std::span<circuit::Qubit const, 1> {
		return targets_;
	}
	[[nodiscard]] auto theta() const noexcept -> circuit::Radians {
		return theta_;
	}
	[[nodiscard]] auto phi() const noexcept -> circuit::Radians { return phi_; }
	[[nodiscard]] auto lambda() const noexcept -> circuit::Radians {
		return lambda_;
	}

 private:
	std::array<circuit::Qubit, 1> targets_;
	circuit::Radians theta_;
	circuit::Radians phi_;
	circuit::Radians lambda_;
};

#define QSVT_DECLARE_SINGLE_TARGET_GATE(Name)                  \
	class Name final {                                           \
	 public:                                                     \
		explicit Name(circuit::Qubit target) : targets_{target} {} \
		[[nodiscard]] auto targets() const noexcept                \
				-> std::span<circuit::Qubit const, 1> {                \
			return targets_;                                         \
		}                                                          \
                                                               \
	 private:                                                    \
		std::array<circuit::Qubit, 1> targets_;                    \
	}

QSVT_DECLARE_SINGLE_TARGET_GATE(PauliX);
QSVT_DECLARE_SINGLE_TARGET_GATE(PauliY);
QSVT_DECLARE_SINGLE_TARGET_GATE(PauliZ);
QSVT_DECLARE_SINGLE_TARGET_GATE(Hadamard);
QSVT_DECLARE_SINGLE_TARGET_GATE(Phase);
QSVT_DECLARE_SINGLE_TARGET_GATE(TGate);

#undef QSVT_DECLARE_SINGLE_TARGET_GATE

#define QSVT_DECLARE_ROTATION_GATE(Name)                            \
	class Name final {                                                \
	 public:                                                          \
		Name(circuit::Qubit target, circuit::Radians angle)             \
				: targets_{target}, angle_(angle) {}                        \
		[[nodiscard]] auto targets() const noexcept                     \
				-> std::span<circuit::Qubit const, 1> {                     \
			return targets_;                                              \
		}                                                               \
		[[nodiscard]] auto angle() const noexcept -> circuit::Radians { \
			return angle_;                                                \
		}                                                               \
                                                                    \
	 private:                                                         \
		std::array<circuit::Qubit, 1> targets_;                         \
		circuit::Radians angle_;                                        \
	}

QSVT_DECLARE_ROTATION_GATE(RotateX);
QSVT_DECLARE_ROTATION_GATE(RotateY);
QSVT_DECLARE_ROTATION_GATE(RotateZ);

#undef QSVT_DECLARE_ROTATION_GATE

class AxisRotation final {
 public:
	AxisRotation(circuit::Qubit target,
	             circuit::Radians angle,
	             Eigen::Vector3d axis)
			: targets_{target}, angle_(angle), axis_(std::move(axis)) {}

	[[nodiscard]] auto targets() const noexcept
			-> std::span<circuit::Qubit const, 1> {
		return targets_;
	}
	[[nodiscard]] auto angle() const noexcept -> circuit::Radians {
		return angle_;
	}
	[[nodiscard]] auto axis() const noexcept -> Eigen::Vector3d const& {
		return axis_;
	}

 private:
	std::array<circuit::Qubit, 1> targets_;
	circuit::Radians angle_;
	Eigen::Vector3d axis_;
};

#define QSVT_DECLARE_TWO_TARGET_GATE(Name)            \
	class Name final {                                  \
	 public:                                            \
		Name(circuit::Qubit first, circuit::Qubit second) \
				: targets_{first, second} {}                  \
		[[nodiscard]] auto targets() const noexcept       \
				-> std::span<circuit::Qubit const, 2> {       \
			return targets_;                                \
		}                                                 \
                                                      \
	 private:                                           \
		std::array<circuit::Qubit, 2> targets_;           \
	}

QSVT_DECLARE_TWO_TARGET_GATE(Swap);
QSVT_DECLARE_TWO_TARGET_GATE(SqrtSwap);

#undef QSVT_DECLARE_TWO_TARGET_GATE

class MultiQubitPhaseFlip final {
 public:
	explicit MultiQubitPhaseFlip(std::vector<circuit::Qubit> targets)
			: targets_(std::move(targets)) {}
	[[nodiscard]] auto targets() const noexcept
			-> std::span<circuit::Qubit const> {
		return targets_;
	}

 private:
	std::vector<circuit::Qubit> targets_;
};

class MultiQubitPhaseShift final {
 public:
	MultiQubitPhaseShift(std::vector<circuit::Qubit> targets,
	                     circuit::Radians angle)
			: targets_(std::move(targets)), angle_(angle) {}
	[[nodiscard]] auto targets() const noexcept
			-> std::span<circuit::Qubit const> {
		return targets_;
	}
	[[nodiscard]] auto angle() const noexcept -> circuit::Radians {
		return angle_;
	}

 private:
	std::vector<circuit::Qubit> targets_;
	circuit::Radians angle_;
};

class PhaseGadget final {
 public:
	PhaseGadget(std::vector<circuit::Qubit> targets, circuit::Radians angle)
			: targets_(std::move(targets)), angle_(angle) {}
	[[nodiscard]] auto targets() const noexcept
			-> std::span<circuit::Qubit const> {
		return targets_;
	}
	[[nodiscard]] auto angle() const noexcept -> circuit::Radians {
		return angle_;
	}

 private:
	std::vector<circuit::Qubit> targets_;
	circuit::Radians angle_;
};

class PauliString final {
 public:
	PauliString(std::vector<circuit::Qubit> targets, circuit::PauliHandle pauli)
			: targets_(std::move(targets)), pauli_(std::move(pauli)) {}
	[[nodiscard]] auto targets() const noexcept
			-> std::span<circuit::Qubit const> {
		return targets_;
	}
	[[nodiscard]] auto pauli() const noexcept -> circuit::PauliHandle const& {
		return pauli_;
	}

 private:
	std::vector<circuit::Qubit> targets_;
	circuit::PauliHandle pauli_;
};

class PauliGadget final {
 public:
	PauliGadget(std::vector<circuit::Qubit> targets,
	            circuit::PauliHandle pauli,
	            circuit::Radians angle)
			: targets_(std::move(targets)), pauli_(std::move(pauli)), angle_(angle) {}
	[[nodiscard]] auto targets() const noexcept
			-> std::span<circuit::Qubit const> {
		return targets_;
	}
	[[nodiscard]] auto pauli() const noexcept -> circuit::PauliHandle const& {
		return pauli_;
	}
	[[nodiscard]] auto angle() const noexcept -> circuit::Radians {
		return angle_;
	}

 private:
	std::vector<circuit::Qubit> targets_;
	circuit::PauliHandle pauli_;
	circuit::Radians angle_;
};

class DiagonalUnitary final {
 public:
	DiagonalUnitary(std::vector<circuit::Qubit> targets,
	                circuit::DiagonalHandle diagonal)
			: targets_(std::move(targets)), diagonal_(std::move(diagonal)) {}
	[[nodiscard]] auto targets() const noexcept
			-> std::span<circuit::Qubit const> {
		return targets_;
	}
	[[nodiscard]] auto diagonal() const noexcept
			-> circuit::DiagonalHandle const& {
		return diagonal_;
	}

 private:
	std::vector<circuit::Qubit> targets_;
	circuit::DiagonalHandle diagonal_;
};

class DenseUnitary final {
 public:
	DenseUnitary(std::vector<circuit::Qubit> targets,
	             circuit::UnitaryHandle unitary)
			: targets_(std::move(targets)), unitary_(std::move(unitary)) {}
	[[nodiscard]] auto targets() const noexcept
			-> std::span<circuit::Qubit const> {
		return targets_;
	}
	[[nodiscard]] auto unitary() const noexcept -> circuit::UnitaryHandle const& {
		return unitary_;
	}

 private:
	std::vector<circuit::Qubit> targets_;
	circuit::UnitaryHandle unitary_;
};

class ProjectorPhase final {
 public:
	ProjectorPhase(std::vector<circuit::Qubit> targets,
	               circuit::ProjectorHandle projector,
	               circuit::Radians phase)
			: targets_(std::move(targets)),
				projector_(std::move(projector)),
				phase_(phase) {}
	[[nodiscard]] auto targets() const noexcept
			-> std::span<circuit::Qubit const> {
		return targets_;
	}
	[[nodiscard]] auto projector() const noexcept
			-> circuit::ProjectorHandle const& {
		return projector_;
	}
	[[nodiscard]] auto phase() const noexcept -> circuit::Radians {
		return phase_;
	}

 private:
	std::vector<circuit::Qubit> targets_;
	circuit::ProjectorHandle projector_;
	circuit::Radians phase_;
};

class ProjectorReflection final {
 public:
	ProjectorReflection(std::vector<circuit::Qubit> targets,
	                    circuit::ProjectorHandle projector)
			: targets_(std::move(targets)), projector_(std::move(projector)) {}
	[[nodiscard]] auto targets() const noexcept
			-> std::span<circuit::Qubit const> {
		return targets_;
	}
	[[nodiscard]] auto projector() const noexcept
			-> circuit::ProjectorHandle const& {
		return projector_;
	}

 private:
	std::vector<circuit::Qubit> targets_;
	circuit::ProjectorHandle projector_;
};

}  // namespace qsvt_tools::gates
