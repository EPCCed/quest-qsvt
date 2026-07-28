#pragma once

#include <backend/quest/detail/native_api.hpp>
#include <backend/quest/detail/transform_native.hpp>

#include <quest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace qsvt_tools::backend::quest::detail::testing {

struct FakeCompMatrix final {
	std::size_t id{};
	auto operator==(FakeCompMatrix const&) const -> bool = default;
};

struct FakeDiagMatrix final {
	std::size_t id{};
	auto operator==(FakeDiagMatrix const&) const -> bool = default;
};

struct NativeAttemptRecord final {
	NativeOperation operation{};
	NativeResourceKind resource{};
	std::size_t id{};
	std::size_t ordinal{};
	auto operator==(NativeAttemptRecord const&) const -> bool = default;
};

struct NativeDestroyRecord final {
	NativeResourceKind resource{};
	std::size_t id{};
	auto operator==(NativeDestroyRecord const&) const -> bool = default;
};

struct NativeResourceCounts final {
	std::size_t successful_creates{};
	std::size_t destroys{};
	std::size_t live{};
	auto operator==(NativeResourceCounts const&) const -> bool = default;
};

class FailingNativeApi final {
 public:
	using CompMatrix = FakeCompMatrix;
	using DiagMatrix = FakeDiagMatrix;

	explicit FailingNativeApi(
			std::optional<std::size_t> failure_ordinal = std::nullopt) noexcept
			: failure_ordinal_{failure_ordinal} {}
	~FailingNativeApi() = default;
	FailingNativeApi(FailingNativeApi const&) = delete;
	auto operator=(FailingNativeApi const&) -> FailingNativeApi& = delete;
	FailingNativeApi(FailingNativeApi&&) = delete;
	auto operator=(FailingNativeApi&&) -> FailingNativeApi& = delete;

	[[nodiscard]] auto environment_active() const noexcept -> bool {
		return environment_active_;
	}

	void set_environment_active(bool active) noexcept {
		environment_active_ = active;
	}

	[[nodiscard]] auto create_comp_matrix(std::uint32_t qubits)
			-> std::expected<CompMatrix, NativeError> {
		auto const id = next_comp_id_;
		if (auto failure =
		        attempt(NativeOperation::create, NativeResourceKind::dense, id)) {
			return std::unexpected(*failure);
		}
		auto const dimension = checked_dimension(qubits);
		comp_values_.emplace_back(checked_product(dimension, dimension), qcomp{});
		comp_invalidations_.push_back(0U);
		comp_live_.push_back(true);
		++next_comp_id_;
		++comp_counts_.successful_creates;
		++comp_counts_.live;
		return CompMatrix{.id = id};
	}

	[[nodiscard]] auto write_comp(CompMatrix& matrix,
	                              std::size_t row,
	                              std::size_t column,
	                              qcomp value)
			-> std::expected<void, NativeError> {
		if (auto failure = attempt(NativeOperation::write,
		                           NativeResourceKind::dense, matrix.id)) {
			return std::unexpected(*failure);
		}
		auto& values = comp_values_.at(matrix.id - 1U);
		auto const dimension = integer_sqrt(values.size());
		values.at(row * dimension + column) = value;
		return {};
	}

	[[nodiscard]] auto sync_comp(CompMatrix& matrix)
			-> std::expected<void, NativeError> {
		if (auto failure = attempt(NativeOperation::sync, NativeResourceKind::dense,
		                           matrix.id)) {
			return std::unexpected(*failure);
		}
		return {};
	}

	[[nodiscard]] auto comp_unitary_flag_identity(
			CompMatrix const&) const noexcept -> UnitaryFlagIdentity {
		return UnitaryFlagIdentityProbe::capture(nullptr);
	}

	void invalidate_comp_unitary(CompMatrix& matrix) noexcept {
		if (matrix.id == 0U || matrix.id > comp_invalidations_.size()) {
			std::terminate();
		}
		++comp_invalidations_[matrix.id - 1U];
	}

	void destroy_comp(CompMatrix& matrix) noexcept {
		destroy(matrix.id, NativeResourceKind::dense, comp_live_, comp_counts_);
	}

	[[nodiscard]] auto apply_basis_projector(Qureg qureg,
	                                         std::span<int> qubits,
	                                         std::span<int> states)
			-> std::expected<void, NativeError> {
		if (auto failure =
		        attempt(NativeOperation::apply, NativeResourceKind::none, 0U)) {
			return std::unexpected(*failure);
		}
		if (qureg.cpuAmps != nullptr && !qubits.empty()) {
			leftapplyMultiQubitProjector(qureg, qubits.data(), states.data(),
			                             static_cast<int>(qubits.size()));
		}
		++application_effects_;
		return {};
	}

	[[nodiscard]] auto left_apply_comp(Qureg,
	                                   std::span<int>,
	                                   CompMatrix const& matrix)
			-> std::expected<void, NativeError> {
		if (auto failure = attempt(NativeOperation::apply,
		                           NativeResourceKind::dense, matrix.id)) {
			return std::unexpected(*failure);
		}
		++application_effects_;
		return {};
	}

	[[nodiscard]] auto left_apply_diag(Qureg,
	                                   std::span<int>,
	                                   DiagMatrix const& matrix)
			-> std::expected<void, NativeError> {
		if (auto failure = attempt(NativeOperation::apply,
		                           NativeResourceKind::diagonal, matrix.id)) {
			return std::unexpected(*failure);
		}
		++application_effects_;
		return {};
	}

	[[nodiscard]] auto total_probability(Qureg)
			-> std::expected<double, NativeError> {
		if (auto failure = attempt(NativeOperation::probability,
		                           NativeResourceKind::none, 0U)) {
			return std::unexpected(*failure);
		}
		return total_probability_;
	}

	[[nodiscard]] auto scale_statevector(Qureg, double factor)
			-> std::expected<void, NativeError> {
		if (auto failure =
		        attempt(NativeOperation::scale, NativeResourceKind::none, 0U)) {
			return std::unexpected(*failure);
		}
		last_scale_factor_ = factor;
		++application_effects_;
		return {};
	}

	[[nodiscard]] auto create_statevector(std::uint32_t qubits)
			-> std::expected<Qureg, NativeError> {
		auto const id = statevector_counts_.successful_creates + 1U;
		if (auto failure =
		        attempt(NativeOperation::create, NativeResourceKind::none, id)) {
			return std::unexpected(*failure);
		}
		++statevector_counts_.successful_creates;
		++statevector_counts_.live;
		return createQureg(static_cast<int>(qubits));
	}

	void destroy_statevector(Qureg& qureg) noexcept {
		if (statevector_counts_.live == 0U) {
			std::terminate();
		}
		destroyQureg(qureg);
		++statevector_counts_.destroys;
		--statevector_counts_.live;
	}

	[[nodiscard]] auto initialize_zero(Qureg qureg)
			-> std::expected<void, NativeError> {
		if (auto failure =
		        attempt(NativeOperation::apply, NativeResourceKind::none, 0U)) {
			return std::unexpected(*failure);
		}
		initZeroState(qureg);
		++application_effects_;
		return {};
	}

	[[nodiscard]] auto clone_statevector(Qureg destination, Qureg source)
			-> std::expected<void, NativeError> {
		if (auto failure =
		        attempt(NativeOperation::apply, NativeResourceKind::none, 0U)) {
			return std::unexpected(*failure);
		}
		setQuregToClone(destination, source);
		++application_effects_;
		return {};
	}

	[[nodiscard]] auto weighted_sum_statevectors(Qureg destination,
	                                             std::span<qcomp> coefficients,
	                                             std::span<Qureg> components)
			-> std::expected<void, NativeError> {
		if (auto failure =
		        attempt(NativeOperation::apply, NativeResourceKind::none, 0U)) {
			return std::unexpected(*failure);
		}
		setQuregToWeightedSum(destination, coefficients.data(), components.data(),
		                      static_cast<int>(components.size()));
		++application_effects_;
		return {};
	}

	[[nodiscard]] auto qubit_outcome_probability(Qureg qureg,
	                                             int qubit,
	                                             int outcome)
			-> std::expected<double, NativeError> {
		if (auto failure = attempt(NativeOperation::probability,
		                           NativeResourceKind::none, 0U)) {
			return std::unexpected(*failure);
		}
		return static_cast<double>(calcProbOfQubitOutcome(qureg, qubit, outcome));
	}

	void set_total_probability(double value) noexcept {
		total_probability_ = value;
	}

	void set_failure_ordinal(
			std::optional<std::size_t> failure_ordinal) noexcept {
		failure_ordinal_ = failure_ordinal;
	}

	[[nodiscard]] auto next_attempt_ordinal() const noexcept -> std::size_t {
		return next_attempt_;
	}

	[[nodiscard]] auto statevector_counts() const noexcept
			-> NativeResourceCounts {
		return statevector_counts_;
	}

	[[nodiscard]] auto application_effects() const noexcept -> std::size_t {
		return application_effects_;
	}

	[[nodiscard]] auto last_scale_factor() const noexcept
			-> std::optional<double> {
		return last_scale_factor_;
	}

	[[nodiscard]] auto create_diag_matrix(std::uint32_t qubits)
			-> std::expected<DiagMatrix, NativeError> {
		auto const id = next_diag_id_;
		if (auto failure = attempt(NativeOperation::create,
		                           NativeResourceKind::diagonal, id)) {
			return std::unexpected(*failure);
		}
		auto const dimension = checked_dimension(qubits);
		diag_values_.emplace_back(dimension, qcomp{});
		diag_live_.push_back(true);
		++next_diag_id_;
		++diag_counts_.successful_creates;
		++diag_counts_.live;
		return DiagMatrix{.id = id};
	}

	[[nodiscard]] auto write_diag(DiagMatrix& matrix,
	                              std::size_t index,
	                              qcomp value)
			-> std::expected<void, NativeError> {
		if (auto failure = attempt(NativeOperation::write,
		                           NativeResourceKind::diagonal, matrix.id)) {
			return std::unexpected(*failure);
		}
		diag_values_.at(matrix.id - 1U).at(index) = value;
		return {};
	}

	[[nodiscard]] auto sync_diag(DiagMatrix& matrix)
			-> std::expected<void, NativeError> {
		if (auto failure = attempt(NativeOperation::sync,
		                           NativeResourceKind::diagonal, matrix.id)) {
			return std::unexpected(*failure);
		}
		return {};
	}

	void destroy_diag(DiagMatrix& matrix) noexcept {
		destroy(matrix.id, NativeResourceKind::diagonal, diag_live_, diag_counts_);
	}

	[[nodiscard]] auto attempt_records() const noexcept
			-> std::span<NativeAttemptRecord const> {
		return attempt_records_;
	}

	[[nodiscard]] auto destroy_records() const noexcept
			-> std::span<NativeDestroyRecord const> {
		return {destroy_records_.data(), destroy_record_count_};
	}

	[[nodiscard]] auto counts(NativeResourceKind resource) const noexcept
			-> NativeResourceCounts {
		switch (resource) {
			case NativeResourceKind::dense:
				return comp_counts_;
			case NativeResourceKind::diagonal:
				return diag_counts_;
			case NativeResourceKind::none:
				return {};
		}
		return {};
	}

	[[nodiscard]] auto destroy_trace_overflowed() const noexcept -> bool {
		return destroy_trace_overflowed_;
	}

	[[nodiscard]] auto comp_values(CompMatrix matrix) const
			-> std::span<qcomp const> {
		return comp_values_.at(matrix.id - 1U);
	}

	[[nodiscard]] auto comp_invalidations(CompMatrix matrix) const
			-> std::size_t {
		return comp_invalidations_.at(matrix.id - 1U);
	}

	[[nodiscard]] auto diag_values(DiagMatrix matrix) const
			-> std::span<qcomp const> {
		return diag_values_.at(matrix.id - 1U);
	}

 private:
	inline static constexpr std::size_t destroy_capacity = 256U;
	inline static constexpr auto size_bits =
			static_cast<std::uint32_t>(std::numeric_limits<std::size_t>::digits);

	[[nodiscard]] static auto checked_dimension(std::uint32_t qubits) noexcept
			-> std::size_t {
		if (qubits >= size_bits) {
			std::terminate();
		}
		return std::size_t{1} << qubits;
	}

	[[nodiscard]] static auto checked_product(std::size_t left,
	                                          std::size_t right) noexcept
			-> std::size_t {
		if (left != 0U && right > std::numeric_limits<std::size_t>::max() / left) {
			std::terminate();
		}
		return left * right;
	}

	[[nodiscard]] static auto integer_sqrt(std::size_t square) noexcept
			-> std::size_t {
		auto root = std::size_t{};
		while (root * root < square) {
			++root;
		}
		return root;
	}

	[[nodiscard]] auto attempt(NativeOperation operation,
	                           NativeResourceKind resource,
	                           std::size_t id) -> std::optional<NativeError> {
		auto const ordinal = next_attempt_++;
		attempt_records_.push_back(NativeAttemptRecord{
				.operation = operation,
				.resource = resource,
				.id = id,
				.ordinal = ordinal,
		});
		if (failure_ordinal_ == ordinal) {
			return NativeError{
					.code = NativeErrorCode::operation_failed,
					.operation = operation,
					.resource = resource,
					.attempt_ordinal = ordinal,
			};
		}
		return std::nullopt;
	}

	void destroy(std::size_t id,
	             NativeResourceKind resource,
	             std::vector<bool>& live,
	             NativeResourceCounts& counts) noexcept {
		if (id == 0U || id > live.size() || counts.live == 0U || !live[id - 1U]) {
			std::terminate();
		}
		if (destroy_record_count_ < destroy_records_.size()) {
			destroy_records_[destroy_record_count_++] = NativeDestroyRecord{
					.resource = resource,
					.id = id,
			};
		} else {
			destroy_trace_overflowed_ = true;
		}
		live[id - 1U] = false;
		++counts.destroys;
		--counts.live;
	}

	bool environment_active_{true};
	std::optional<std::size_t> failure_ordinal_;
	std::size_t next_attempt_{};
	std::size_t next_comp_id_{1U};
	std::size_t next_diag_id_{1U};
	std::vector<NativeAttemptRecord> attempt_records_;
	std::array<NativeDestroyRecord, destroy_capacity> destroy_records_{};
	std::size_t destroy_record_count_{};
	bool destroy_trace_overflowed_{};
	NativeResourceCounts comp_counts_{};
	NativeResourceCounts diag_counts_{};
	NativeResourceCounts statevector_counts_{};
	std::vector<std::vector<qcomp>> comp_values_;
	std::vector<std::size_t> comp_invalidations_;
	std::vector<std::vector<qcomp>> diag_values_;
	std::vector<bool> comp_live_;
	std::vector<bool> diag_live_;
	double total_probability_{1.0};
	std::size_t application_effects_{};
	std::optional<double> last_scale_factor_;
};

static_assert(NativeCompMatrApi<FailingNativeApi>);
static_assert(NativeDiagMatrApi<FailingNativeApi>);
static_assert(NativeStatevectorApi<FailingNativeApi>);
static_assert(TransformNativeApi<FailingNativeApi>);

}  // namespace qsvt_tools::backend::quest::detail::testing
