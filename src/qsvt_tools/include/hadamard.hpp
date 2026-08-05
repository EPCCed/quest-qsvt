#pragma once

#include <backend/quest_transforms.hpp>
#include <gqsvt.hpp>
#include <standard_qsvt.hpp>

#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace qsvt_tools::hadamard {

namespace testing {
struct PreparedOverlapTestAccess;
}

/** Normalized logical input and reference states. */
struct OverlapStates final {
	Eigen::VectorXcd psi;
	Eigen::VectorXcd phi;
};

/** Interferometer branch, result scaling, and optional normalization. */
struct OverlapOptions final {
	bool active_state{true};
	double scale{1.0};
	std::optional<double> solution_norm;
};

/** Absolute and retained-mass-conditional zero-outcome probability. */
struct QuadratureResult final {
	double zero_probability_absolute{};
	double zero_probability_conditional{};
};

/**
 * Unnormalised probability ledger and extracted complex overlap.
 *
 * `total_success_probability`, `active_probability_absolute`, and both
 * quadratures' absolute fields retain the measured mass after all requested
 * transform stages. Conditional quadratures divide only by the total retained
 * mass. `overlap` and `transformed_state_norm` include `OverlapOptions::scale`;
 * probabilities do not. The optional normalized overlap is present only when
 * a valid solution norm was requested.
 */
struct OverlapResult final {
	std::complex<double> overlap{};
	double overlap_modulus{};
	double transformed_state_norm{};
	double total_success_probability{};
	double active_probability_absolute{};
	QuadratureResult real{};
	QuadratureResult imaginary{};
	std::optional<std::complex<double>> normalized_overlap;
};

enum class HadamardErrorCode : std::uint8_t {
	invalid_state_dimension,
	state_not_normalized,
	invalid_scale,
	invalid_layout,
	circuit_construction_failed,
	resource_preparation_failed,
	execution_failed,
	probability_read_failed,
};

struct HadamardError final {
	HadamardErrorCode code{};
	std::string detail;
	std::variant<std::monostate,
	             backend::quest::PrepareError,
	             backend::quest::ExecutionError,
	             backend::quest::QuestTransformError>
			cause;
};

[[nodiscard]] auto to_string(HadamardErrorCode) noexcept -> std::string_view;

struct PreparedOverlapStats final {
	std::size_t prepared_programs{};
	std::size_t observation_count{};
	std::uint32_t required_qubits{};
	backend::quest::PreparedCircuitStats coherent_program{};
	backend::quest::PreparedCircuitStats real_readout_program{};
	backend::quest::PreparedCircuitStats imaginary_readout_program{};
	std::optional<backend::quest::PreparedTransformStats> staged_transform;
	std::optional<backend::quest::ExecutionStats> last_coherent_execution;
	std::optional<backend::quest::ExecutionStats> last_real_readout_execution;
	std::optional<backend::quest::ExecutionStats>
			last_imaginary_readout_execution;
};

/**
 * Move-only prepared Hadamard workflow borrowing one active QuEST environment.
 *
 * Preparation, observation, movement, and destruction must be externally
 * synchronized with every other QuEST-backed operation and with changes to
 * QuEST's process-global configuration. Destroy the object before finalizing
 * the borrowed environment.
 */
class PreparedOverlap final {
 public:
	~PreparedOverlap();
	PreparedOverlap(PreparedOverlap&&) noexcept;
	auto operator=(PreparedOverlap&&) noexcept -> PreparedOverlap&;
	PreparedOverlap(PreparedOverlap const&) = delete;
	auto operator=(PreparedOverlap const&) -> PreparedOverlap& = delete;

	[[nodiscard]] auto observe() -> std::expected<OverlapResult, HadamardError>;
	[[nodiscard]] auto valid() const noexcept -> bool;
	[[nodiscard]] auto stats() const noexcept -> PreparedOverlapStats;

 private:
	struct Impl;
	explicit PreparedOverlap(std::unique_ptr<Impl>) noexcept;
	std::unique_ptr<Impl> impl_;

	friend auto prepare_overlap(backend::quest::QuESTExecutor const&,
	                            circuit::UnitaryCircuit const&,
	                            OverlapStates const&,
	                            OverlapOptions const&)
			-> std::expected<PreparedOverlap, HadamardError>;
	friend auto prepare_overlap(backend::quest::QuESTExecutor const&,
	                            QSVTTransform const&,
	                            OverlapStates const&,
	                            OverlapOptions const&)
			-> std::expected<PreparedOverlap, HadamardError>;
	friend auto prepare_overlap(backend::quest::QuESTExecutor const&,
	                            GQSVTTransform const&,
	                            OverlapStates const&,
	                            OverlapOptions const&)
			-> std::expected<PreparedOverlap, HadamardError>;
	friend struct testing::PreparedOverlapTestAccess;
};

[[nodiscard]] auto prepare_overlap(backend::quest::QuESTExecutor const&,
                                   circuit::UnitaryCircuit const&,
                                   OverlapStates const&,
                                   OverlapOptions const& = {})
		-> std::expected<PreparedOverlap, HadamardError>;

[[nodiscard]] auto prepare_overlap(backend::quest::QuESTExecutor const&,
                                   QSVTTransform const&,
                                   OverlapStates const&,
                                   OverlapOptions const& = {})
		-> std::expected<PreparedOverlap, HadamardError>;

[[nodiscard]] auto prepare_overlap(backend::quest::QuESTExecutor const&,
                                   GQSVTTransform const&,
                                   OverlapStates const&,
                                   OverlapOptions const& = {})
		-> std::expected<PreparedOverlap, HadamardError>;

/** Prepare and observe a unitary overlap once. */
[[nodiscard]] auto run_overlap(backend::quest::QuESTExecutor const&,
                               circuit::UnitaryCircuit const&,
                               OverlapStates const&,
                               OverlapOptions const& = {})
		-> std::expected<OverlapResult, HadamardError>;

/** Prepare and observe a standard-QSVT logical overlap once. */
[[nodiscard]] auto run_overlap(backend::quest::QuESTExecutor const&,
                               QSVTTransform const&,
                               OverlapStates const&,
                               OverlapOptions const& = {})
		-> std::expected<OverlapResult, HadamardError>;

/** Prepare and observe every generalized-QSVT overlap stage once. */
[[nodiscard]] auto run_overlap(backend::quest::QuESTExecutor const&,
                               GQSVTTransform const&,
                               OverlapStates const&,
                               OverlapOptions const& = {})
		-> std::expected<OverlapResult, HadamardError>;

}  // namespace qsvt_tools::hadamard
