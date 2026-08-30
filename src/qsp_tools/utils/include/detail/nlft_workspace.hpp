#pragma once

#include "config/eigen.hpp"

#include <hpx/modules/futures.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <compare>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <expected>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include <unsupported/Eigen/FFT>

#include "fft_lifecycle.hpp"
#include "function_info.hpp"
#include "polynomial/basis.hpp"

/** @cond INTERNAL */
namespace qsp_tools::nlft::details {

template <typename Scalar>
concept NlftFftScalar =
		complex_number<Scalar> && (std::same_as<real_t<Scalar>, float> ||
                               std::same_as<real_t<Scalar>, double> ||
                               std::same_as<real_t<Scalar>, long double>);

enum class NlftWorkspaceFailureKind : std::uint8_t {
	InvalidTransformLength,
	ResourceOverflow,
	ResourceLimit,
	AllocationFailure,
	BackendFailure,
};

struct NlftWorkspaceFailure final {
	NlftWorkspaceFailureKind kind{};
	std::size_t requested_bytes{};
	std::size_t available_bytes{};
	auto operator<=>(NlftWorkspaceFailure const&) const = default;
};

struct NlftLaneRequest final {
	std::size_t maximum_transform_length{};
	std::vector<std::size_t> required_transform_lengths;
};

struct NlftWorkspaceOptions final {
	std::size_t max_resident_bytes{std::numeric_limits<std::size_t>::max()};
};

/**
 * @brief Known graph memory evidence for admitted NLFT coefficient budgets and
 * reusable FFT lanes.
 *
 * `resident_coefficients_bytes` is the live conservative budget admitted for
 * graph-owned or graph-borrowed coefficient storage; it may exceed the number
 * of coefficients materialized by a serial leaf. Its high-water field retains
 * the corresponding peak evidence. Lane byte evidence is the exact capacity
 * of four fixed-capacity coefficient arrays. Their payload allocation is
 * exactly the admitted transform length, independent of a standard-library
 * vector's growth policy. Allocator metadata and spare capacity chosen by
 * standard containers created inside the graph remain outside known byte
 * accounting; an owned incoming vector's observable capacity is charged
 * explicitly. `backend_opaque_bytes` likewise remains outside known byte
 * accounting.
 * In particular, stock FFTW's private plan storage is not guessed from
 * implementation details. Fresh-process RSS remains a separate benchmark
 * observation.
 */
struct NlftWorkspaceTelemetry final {
	std::size_t resident_coefficients_bytes{};
	std::size_t resident_coefficients_high_water_bytes{};
	std::size_t leased_physical_bytes{};
	std::size_t cached_idle_bytes{};
	std::size_t known_resident_bytes{};
	std::size_t known_high_water_bytes{};
	std::size_t active_coefficient_leases{};
	std::size_t active_leases{};
	std::size_t cached_lanes{};
	std::size_t pending_requests{};
	std::size_t lane_constructions{};
	std::size_t cache_hits{};
	std::size_t idle_evictions{};
	std::size_t warmed_forward_plans{};
	std::size_t warmed_inverse_plans{};
	std::optional<std::size_t> backend_opaque_bytes;
	auto operator<=>(NlftWorkspaceTelemetry const&) const = default;
};

namespace nlft_workspace_implementation {

[[nodiscard]] constexpr auto checked_add(std::size_t lhs,
                                         std::size_t rhs) noexcept
		-> std::optional<std::size_t> {
	if (rhs > std::numeric_limits<std::size_t>::max() - lhs) {
		return std::nullopt;
	}
	return lhs + rhs;
}

[[nodiscard]] constexpr auto checked_lane_bytes(std::size_t length,
                                                std::size_t scalar_bytes)
		-> std::optional<std::size_t> {
	constexpr auto buffers_per_lane = std::size_t{4};
	if (length > std::numeric_limits<std::size_t>::max() / buffers_per_lane) {
		return std::nullopt;
	}
	auto const slots = buffers_per_lane * length;
	if (scalar_bytes != 0 &&
	    slots > std::numeric_limits<std::size_t>::max() / scalar_bytes) {
		return std::nullopt;
	}
	return slots * scalar_bytes;
}

[[nodiscard]] constexpr auto valid_transform_length(std::size_t length) noexcept
		-> bool {
	return length != 0 && std::has_single_bit(length) &&
	       length <= static_cast<std::size_t>(std::numeric_limits<int>::max());
}

[[nodiscard]] constexpr auto warmed_plan_count(std::size_t requested) noexcept
		-> std::size_t {
#if defined(EIGEN_FFTW_DEFAULT)
	return requested;
#else
	static_cast<void>(requested);
	return 0;
#endif
}

// Eigen's FFTW cache key distinguishes length, direction, in-place execution,
// and 16-byte alignment. Every exact lane buffer has the same in-place and
// alignment class, so one representative establishes both directional plans.
inline constexpr auto warmup_buffers_per_plan = std::size_t{1};

[[nodiscard]] inline auto classify_current_exception() noexcept
		-> NlftWorkspaceFailureKind {
	try {
		throw;
	} catch (std::bad_alloc const&) {
		return NlftWorkspaceFailureKind::AllocationFailure;
	} catch (std::length_error const&) {
		return NlftWorkspaceFailureKind::ResourceOverflow;
	} catch (...) {
		return NlftWorkspaceFailureKind::BackendFailure;
	}
}

template <typename Function>
decltype(auto) with_fft_lifecycle_lock(
		utils::floating_point::NativeFloatingEnvironment const& environment,
		Function&& function) {
#if defined(EIGEN_FFTW_DEFAULT)
	return utils::transform::fft_lifecycle::with_process_plan_lifecycle(
			environment, std::forward<Function>(function));
#else
	static_cast<void>(environment);
	return std::invoke(std::forward<Function>(function));
#endif
}

}  // namespace nlft_workspace_implementation

/**
 * @brief Graph-owned, byte-bounded pool of exclusive stock Eigen FFT lanes.
 *
 * A lane owns one `Eigen::FFT<Real>` engine and four stable complex buffers.
 * Admission is FIFO and future-based: a continuation waiting for a lane does
 * not block an HPX worker. Idle lanes form an LRU size-class cache and count
 * against the same known-resident cap as active lanes and admitted graph
 * coefficient budgets. A serial subtree requests one maximum-sized lane with
 * every transform length it will use and performs no nested acquisition.
 */
template <NlftFftScalar Scalar>
class NlftWorkspace final {
	using Real = real_t<Scalar>;
	using Fft = Eigen::FFT<Real>;
	using PlanningEnvironment = utils::floating_point::NativeFloatingEnvironment;

	class ExactBuffer final {
	 public:
		explicit ExactBuffer(std::size_t capacity)
				: storage_{std::make_unique_for_overwrite<Scalar[]>(capacity)},
					size_{capacity},
					capacity_{capacity} {}

		ExactBuffer(ExactBuffer const&) = delete;
		auto operator=(ExactBuffer const&) -> ExactBuffer& = delete;
		ExactBuffer(ExactBuffer&&) noexcept = default;
		auto operator=(ExactBuffer&&) noexcept -> ExactBuffer& = default;

		auto resize(std::size_t size) -> void {
			if (size > capacity_) {
				throw std::length_error{"NLFT exact buffer resize exceeds capacity"};
			}
			size_ = size;
		}

		[[nodiscard]] auto size() const noexcept -> std::size_t { return size_; }
		[[nodiscard]] auto capacity() const noexcept -> std::size_t {
			return capacity_;
		}
		[[nodiscard]] auto data() noexcept -> Scalar* { return storage_.get(); }
		[[nodiscard]] auto data() const noexcept -> Scalar const* {
			return storage_.get();
		}
		[[nodiscard]] auto begin() noexcept -> Scalar* { return data(); }
		[[nodiscard]] auto begin() const noexcept -> Scalar const* {
			return data();
		}
		[[nodiscard]] auto end() noexcept -> Scalar* { return data() + size_; }
		[[nodiscard]] auto end() const noexcept -> Scalar const* {
			return data() + size_;
		}
		[[nodiscard]] auto operator[](std::size_t index) noexcept -> Scalar& {
			return storage_[index];
		}
		[[nodiscard]] auto operator[](std::size_t index) const noexcept
				-> Scalar const& {
			return storage_[index];
		}

	 private:
		std::unique_ptr<Scalar[]> storage_;
		std::size_t size_{};
		std::size_t capacity_{};
	};

	using Buffer = ExactBuffer;
	using Buffers = std::array<Buffer, 4>;

	class Lane final {
	 public:
		Lane(Lane const&) = delete;
		auto operator=(Lane const&) -> Lane& = delete;
		Lane(Lane&&) = delete;
		auto operator=(Lane&&) -> Lane& = delete;

		~Lane() {
			if (fft_ != nullptr) {
				nlft_workspace_implementation::with_fft_lifecycle_lock(
						planning_environment_,
						[this]() noexcept { delete std::exchange(fft_, nullptr); });
			}
		}

		[[nodiscard]] static auto create(PlanningEnvironment planning_environment,
		                                 std::size_t maximum,
		                                 std::vector<std::size_t> const& required)
				-> std::expected<std::unique_ptr<Lane>, NlftWorkspaceFailure> {
			try {
				auto lane = std::unique_ptr<Lane>{
						new Lane{std::move(planning_environment), maximum}};
				auto initialized = lane->initialize(required);
				if (!initialized) {
					return std::unexpected(initialized.error());
				}
				return lane;
			} catch (...) {
				return std::unexpected(NlftWorkspaceFailure{
						.kind =
								nlft_workspace_implementation::classify_current_exception()});
			}
		}

		[[nodiscard]] auto prepare(std::vector<std::size_t> const& required)
				-> std::expected<std::size_t, NlftWorkspaceFailure> {
			auto missing = std::vector<std::size_t>{};
			auto combined = std::vector<std::size_t>{};
			try {
				missing.reserve(required.size());
				std::ranges::set_difference(required, prepared_,
				                            std::back_inserter(missing));
				if (missing.empty()) {
					return std::size_t{};
				}
				combined.reserve(required.size() + prepared_.size());
				std::ranges::set_union(required, prepared_,
				                       std::back_inserter(combined));
				if constexpr (nlft_workspace_implementation::warmed_plan_count(1U) !=
				              0U) {
					nlft_workspace_implementation::with_fft_lifecycle_lock(
							planning_environment_, [&] { warm(*fft_, missing); });
				}
				prepared_ = std::move(combined);
				return nlft_workspace_implementation::warmed_plan_count(missing.size());
			} catch (...) {
				reset_buffer_sizes();
				return std::unexpected(NlftWorkspaceFailure{
						.kind =
								nlft_workspace_implementation::classify_current_exception()});
			}
		}

		[[nodiscard]] auto fft() noexcept -> Fft& { return *fft_; }
		[[nodiscard]] auto buffers() noexcept -> Buffers& { return buffers_; }
		[[nodiscard]] auto buffers() const noexcept -> Buffers const& {
			return buffers_;
		}
		[[nodiscard]] auto maximum_transform_length() const noexcept
				-> std::size_t {
			return maximum_;
		}
		[[nodiscard]] auto prepared(std::size_t length) const noexcept -> bool {
			return std::ranges::binary_search(prepared_, length);
		}
		[[nodiscard]] auto resize_buffers(std::size_t length)
				-> std::expected<void, polynomial::PolynomialError> {
			if (length == 0 || length > maximum_ || !prepared(length)) {
				return std::unexpected(polynomial::PolynomialError::InvalidArgument);
			}
			try {
				std::ranges::for_each(
						buffers_, [length](auto& buffer) { buffer.resize(length); });
				return {};
			} catch (std::bad_alloc const&) {
				return std::unexpected(polynomial::PolynomialError::AllocationFailure);
			} catch (...) {
				return std::unexpected(polynomial::PolynomialError::ResourceOverflow);
			}
		}

		[[nodiscard]] auto known_bytes() const noexcept -> std::size_t {
			return known_bytes_;
		}

	 private:
		explicit Lane(PlanningEnvironment planning_environment, std::size_t maximum)
				: planning_environment_{std::move(planning_environment)},
					maximum_{maximum},
					known_bytes_{*nlft_workspace_implementation::checked_lane_bytes(
							maximum,
							sizeof(Scalar))},
					buffers_{Buffer{maximum}, Buffer{maximum}, Buffer{maximum},
		               Buffer{maximum}} {}

		[[nodiscard]] auto initialize(std::vector<std::size_t> const& required)
				-> std::expected<void, NlftWorkspaceFailure> {
			try {
				nlft_workspace_implementation::with_fft_lifecycle_lock(
						planning_environment_, [&] {
							auto candidate = std::make_unique<Fft>();
							candidate->SetFlag(Fft::Unscaled);
							if constexpr (nlft_workspace_implementation::warmed_plan_count(
																1U) != 0U) {
								warm(*candidate, required);
							}
							fft_ = candidate.release();
						});
				prepared_ = required;
				return {};
			} catch (...) {
				reset_buffer_sizes();
				return std::unexpected(NlftWorkspaceFailure{
						.kind =
								nlft_workspace_implementation::classify_current_exception()});
			}
		}

		auto warm(Fft& fft, std::vector<std::size_t> const& lengths) -> void {
			auto const warmup_buffers = std::span{buffers_}.first(
					nlft_workspace_implementation::warmup_buffers_per_plan);
			std::ranges::for_each(lengths, [&](auto const length) {
				std::ranges::for_each(warmup_buffers, [&](auto& buffer) {
					buffer.resize(length);
					std::ranges::fill(buffer, Scalar{});
					fft.fwd(buffer.data(), buffer.data(),
					        static_cast<Eigen::Index>(length));
					fft.inv(buffer.data(), buffer.data(),
					        static_cast<Eigen::Index>(length));
				});
			});
			reset_buffer_sizes();
		}

		auto reset_buffer_sizes() noexcept -> void {
			std::ranges::for_each(buffers_,
			                      [this](auto& buffer) { buffer.resize(maximum_); });
		}

		PlanningEnvironment planning_environment_;
		std::size_t maximum_{};
		std::size_t known_bytes_{};
		Buffers buffers_;
		Fft* fft_{};
		std::vector<std::size_t> prepared_;
	};

	struct State;
	struct Request;

 public:
	class LaneLease final {
	 public:
		LaneLease(LaneLease const&) = delete;
		auto operator=(LaneLease const&) -> LaneLease& = delete;
		LaneLease(LaneLease&& other) noexcept
				: state_{std::move(other.state_)}, lane_{std::move(other.lane_)} {}
		auto operator=(LaneLease&& other) noexcept -> LaneLease& {
			if (this != &other) {
				release();
				state_ = std::move(other.state_);
				lane_ = std::move(other.lane_);
			}
			return *this;
		}
		~LaneLease() { release(); }

		[[nodiscard]] auto fft() noexcept -> Fft& { return lane_->fft(); }
		[[nodiscard]] auto buffers() noexcept -> Buffers& {
			return lane_->buffers();
		}
		[[nodiscard]] auto buffers() const noexcept -> Buffers const& {
			return lane_->buffers();
		}
		[[nodiscard]] auto maximum_transform_length() const noexcept
				-> std::size_t {
			return lane_->maximum_transform_length();
		}
		[[nodiscard]] auto prepared(std::size_t length) const noexcept -> bool {
			return lane_->prepared(length);
		}
		[[nodiscard]] auto resize_buffers(std::size_t length)
				-> std::expected<void, polynomial::PolynomialError> {
			return lane_->resize_buffers(length);
		}

	 private:
		friend struct State;
		LaneLease(std::shared_ptr<State> state, std::unique_ptr<Lane> lane) noexcept
				: state_{std::move(state)}, lane_{std::move(lane)} {}
		auto release() noexcept -> void;

		std::shared_ptr<State> state_;
		std::unique_ptr<Lane> lane_;
	};

	/**
	 * @brief Exclusive accounting lease for live graph coefficient storage.
	 *
	 * Coefficient admission is synchronous: a graph continuation either obtains
	 * the requested bytes immediately or receives typed resource evidence. This
	 * prevents a continuation from suspending while it owns an FFT lane.
	 */
	class CoefficientLease final {
	 public:
		CoefficientLease(CoefficientLease const&) = delete;
		auto operator=(CoefficientLease const&) -> CoefficientLease& = delete;
		CoefficientLease(CoefficientLease&& other) noexcept
				: state_{std::move(other.state_)},
					bytes_{std::exchange(other.bytes_, 0)} {}
		auto operator=(CoefficientLease&& other) noexcept -> CoefficientLease& {
			if (this != &other) {
				release();
				state_ = std::move(other.state_);
				bytes_ = std::exchange(other.bytes_, 0);
			}
			return *this;
		}
		~CoefficientLease() { release(); }

		[[nodiscard]] auto bytes() const noexcept -> std::size_t { return bytes_; }
		auto shrink_to(std::size_t bytes) noexcept -> void;

	 private:
		friend struct State;
		CoefficientLease(std::shared_ptr<State> state, std::size_t bytes) noexcept
				: state_{std::move(state)}, bytes_{bytes} {}
		auto release() noexcept -> void;

		std::shared_ptr<State> state_;
		std::size_t bytes_{};
	};

	using Admission = std::expected<LaneLease, NlftWorkspaceFailure>;
	using CoefficientAdmission =
			std::expected<CoefficientLease, NlftWorkspaceFailure>;

	[[nodiscard]] static auto create(NlftWorkspaceOptions options,
	                                 PlanningEnvironment planning_environment)
			-> std::expected<NlftWorkspace, NlftWorkspaceFailure> {
		try {
			return NlftWorkspace{std::make_shared<State>(
					std::move(options), std::move(planning_environment))};
		} catch (...) {
			return std::unexpected(NlftWorkspaceFailure{
					.kind = nlft_workspace_implementation::classify_current_exception()});
		}
	}

	[[nodiscard]] static auto create(NlftWorkspaceOptions options)
			-> std::expected<NlftWorkspace, NlftWorkspaceFailure> {
		auto planning_environment = PlanningEnvironment::capture();
		if (!planning_environment) {
			return std::unexpected(NlftWorkspaceFailure{
					.kind = NlftWorkspaceFailureKind::BackendFailure});
		}
		return create(std::move(options), std::move(*planning_environment));
	}

	[[nodiscard]] auto acquire(std::size_t transform_length) const
			-> hpx::future<Admission> {
		return acquire(
				NlftLaneRequest{.maximum_transform_length = transform_length,
		                    .required_transform_lengths = {transform_length}});
	}

	[[nodiscard]] auto acquire(NlftLaneRequest request) const
			-> hpx::future<Admission> {
		auto normalized = normalize(std::move(request));
		if (!normalized) {
			return hpx::make_ready_future(
					Admission{std::unexpected(normalized.error())});
		}
		if (normalized->known_bytes > state_->maximum_lane_bytes) {
			return hpx::make_ready_future(
					Admission{std::unexpected(NlftWorkspaceFailure{
							.kind = NlftWorkspaceFailureKind::ResourceLimit,
							.requested_bytes = normalized->known_bytes,
							.available_bytes = state_->maximum_lane_bytes})});
		}
		try {
			auto pending = std::make_shared<Request>(std::move(*normalized));
			auto result = pending->promise.get_future();
			State::submit(state_, std::move(pending));
			return result;
		} catch (...) {
			return hpx::make_ready_future(Admission{std::unexpected(
					NlftWorkspaceFailure{.kind = nlft_workspace_implementation::
			                             classify_current_exception()})});
		}
	}

	[[nodiscard]] auto reserve_coefficients(std::size_t bytes) const
			-> CoefficientAdmission {
		return State::reserve_coefficients(state_, bytes);
	}

	[[nodiscard]] auto telemetry() const noexcept -> NlftWorkspaceTelemetry {
		return state_->telemetry();
	}

	[[nodiscard]] auto capacity_bytes() const noexcept -> std::size_t {
		return state_->max_resident_bytes;
	}

 private:
	struct NormalizedRequest final {
		std::size_t maximum{};
		std::size_t known_bytes{};
		std::vector<std::size_t> required;
	};

	struct Request final {
		explicit Request(NormalizedRequest value) : request{std::move(value)} {}
		NormalizedRequest request;
		hpx::promise<Admission> promise;
	};

	struct State final {
		explicit State(NlftWorkspaceOptions options,
		               PlanningEnvironment planning_environment_value)
				: planning_environment{std::move(planning_environment_value)},
					max_resident_bytes{options.max_resident_bytes},
					maximum_lane_bytes{options.max_resident_bytes} {}

		State(State const&) = delete;
		auto operator=(State const&) -> State& = delete;

		[[nodiscard]] auto telemetry() const noexcept -> NlftWorkspaceTelemetry {
			auto lock = std::scoped_lock{mutex};
			auto const resident = resident_coefficients_bytes_unlocked();
			return {
					.resident_coefficients_bytes = resident,
					.resident_coefficients_high_water_bytes =
							coefficient_high_water_bytes,
					.leased_physical_bytes = active_bytes,
					.cached_idle_bytes = cached_bytes,
					.known_resident_bytes = known_resident_bytes_unlocked(),
					.known_high_water_bytes = high_water_bytes,
					.active_coefficient_leases = active_coefficient_leases,
					.active_leases = active_leases,
					.cached_lanes = cached.size(),
					.pending_requests = pending.size(),
					.lane_constructions = lane_constructions,
					.cache_hits = cache_hits,
					.idle_evictions = idle_evictions,
					.warmed_forward_plans = warmed_forward_plans,
					.warmed_inverse_plans = warmed_inverse_plans,
					.backend_opaque_bytes = std::nullopt,
			};
		}

		[[nodiscard]] auto resident_coefficients_bytes_unlocked() const noexcept
				-> std::size_t {
			return leased_coefficient_bytes;
		}

		[[nodiscard]] auto available_bytes_unlocked() const noexcept
				-> std::optional<std::size_t> {
			auto available = max_resident_bytes;
			for (auto const bytes : std::array{leased_coefficient_bytes, active_bytes,
			                                   cached_bytes, reserved_bytes}) {
				if (bytes > available) {
					return std::nullopt;
				}
				available -= bytes;
			}
			return available;
		}

		[[nodiscard]] auto known_resident_bytes_unlocked() const noexcept
				-> std::size_t {
			auto const available = available_bytes_unlocked();
			if (!available) {
				std::terminate();
			}
			return max_resident_bytes - *available;
		}

		[[nodiscard]] static auto reserve_coefficients(
				std::shared_ptr<State> const& state,
				std::size_t bytes) -> CoefficientAdmission {
			if (bytes == 0) {
				return CoefficientLease{{}, 0};
			}

			auto evicted = std::vector<std::unique_ptr<Lane>>{};
			try {
				{
					auto lock = std::scoped_lock{state->mutex};
					auto available = state->available_bytes_unlocked();
					if (!available) {
						return std::unexpected(NlftWorkspaceFailure{
								.kind = NlftWorkspaceFailureKind::ResourceOverflow});
					}
					auto const reclaimable = nlft_workspace_implementation::checked_add(
							*available, state->cached_bytes);
					if (!reclaimable) {
						return std::unexpected(NlftWorkspaceFailure{
								.kind = NlftWorkspaceFailureKind::ResourceOverflow});
					}
					if (bytes > *reclaimable) {
						return std::unexpected(NlftWorkspaceFailure{
								.kind = NlftWorkspaceFailureKind::ResourceLimit,
								.requested_bytes = bytes,
								.available_bytes = *reclaimable});
					}

					if (bytes > *available) {
						evicted.reserve(state->cached.size());
					}
					while (bytes > *available) {
						auto lane = std::move(state->cached.front());
						state->cached.pop_front();
						state->cached_bytes -= lane->known_bytes();
						available = nlft_workspace_implementation::checked_add(
								*available, lane->known_bytes());
						if (!available) {
							return std::unexpected(NlftWorkspaceFailure{
									.kind = NlftWorkspaceFailureKind::ResourceOverflow});
						}
						++state->idle_evictions;
						evicted.push_back(std::move(lane));
					}

					auto const updated_bytes = nlft_workspace_implementation::checked_add(
							state->leased_coefficient_bytes, bytes);
					auto const updated_leases =
							nlft_workspace_implementation::checked_add(
									state->active_coefficient_leases, 1);
					if (!updated_bytes || !updated_leases) {
						return std::unexpected(NlftWorkspaceFailure{
								.kind = NlftWorkspaceFailureKind::ResourceOverflow});
					}
					state->leased_coefficient_bytes = *updated_bytes;
					state->active_coefficient_leases = *updated_leases;
					state->coefficient_high_water_bytes =
							std::max(state->coefficient_high_water_bytes,
					             state->resident_coefficients_bytes_unlocked());
					state->high_water_bytes = std::max(
							state->high_water_bytes, state->known_resident_bytes_unlocked());
				}
				evicted.clear();
				return CoefficientLease{state, bytes};
			} catch (...) {
				return std::unexpected(NlftWorkspaceFailure{
						.kind =
								nlft_workspace_implementation::classify_current_exception()});
			}
		}

		static auto release_coefficients(std::shared_ptr<State> state,
		                                 std::size_t bytes) noexcept -> void {
			auto start = false;
			{
				auto lock = std::scoped_lock{state->mutex};
				state->leased_coefficient_bytes -= bytes;
				--state->active_coefficient_leases;
				if (!state->draining) {
					state->draining = true;
					start = true;
				}
			}
			if (start) {
				drain(state);
			}
		}

		static auto shrink_coefficients(std::shared_ptr<State> const& state,
		                                std::size_t bytes) noexcept -> void {
			if (bytes == 0) {
				return;
			}
			if (state == nullptr) {
				std::terminate();
			}
			auto start = false;
			{
				auto lock = std::scoped_lock{state->mutex};
				if (bytes > state->leased_coefficient_bytes) {
					std::terminate();
				}
				state->leased_coefficient_bytes -= bytes;
				if (!state->draining) {
					state->draining = true;
					start = true;
				}
			}
			if (start) {
				drain(state);
			}
		}

		static auto submit(std::shared_ptr<State> const& state,
		                   std::shared_ptr<Request> request) -> void {
			auto start = false;
			{
				auto lock = std::scoped_lock{state->mutex};
				state->pending.push_back(std::move(request));
				if (!state->draining) {
					state->draining = true;
					start = true;
				}
			}
			if (start) {
				drain(state);
			}
		}

		static auto release(std::shared_ptr<State> state,
		                    std::unique_ptr<Lane> lane) noexcept -> void {
			auto start = false;
			auto discarded = std::unique_ptr<Lane>{};
			{
				auto lock = std::scoped_lock{state->mutex};
				state->active_bytes -= lane->known_bytes();
				--state->active_leases;
				try {
					state->cached.push_back(std::move(lane));
					state->cached_bytes += state->cached.back()->known_bytes();
				} catch (...) {
					discarded = std::move(lane);
				}
				if (!state->draining) {
					state->draining = true;
					start = true;
				}
			}
			discarded.reset();
			if (start) {
				drain(state);
			}
		}

		struct Work final {
			std::shared_ptr<Request> request;
			std::unique_ptr<Lane> lane;
			std::vector<std::unique_ptr<Lane>> evicted;
			bool reused{};
		};

		[[nodiscard]] static auto next_work(std::shared_ptr<State> const& state)
				-> std::optional<Work> {
			auto lock = std::scoped_lock{state->mutex};
			if (state->pending.empty()) {
				state->draining = false;
				return std::nullopt;
			}

			auto request = state->pending.front();
			auto compatible = std::ranges::find_if(
					state->cached | std::views::reverse, [&](auto const& lane) {
						return lane->maximum_transform_length() == request->request.maximum;
					});
			if (compatible != (state->cached | std::views::reverse).end()) {
				auto base = compatible.base();
				--base;
				auto lane = std::move(*base);
				state->cached.erase(base);
				state->cached_bytes -= lane->known_bytes();
				state->reserved_bytes += lane->known_bytes();
				state->pending.pop_front();
				return Work{.request = request,
				            .lane = std::move(lane),
				            .evicted = {},
				            .reused = true};
			}

			auto available = state->available_bytes_unlocked();
			if (!available) {
				throw std::length_error{"NLFT workspace accounting overflow"};
			}
			auto const reclaimable = nlft_workspace_implementation::checked_add(
					*available, state->cached_bytes);
			if (!reclaimable) {
				throw std::length_error{"NLFT workspace accounting overflow"};
			}
			if (request->request.known_bytes > *reclaimable) {
				state->draining = false;
				return std::nullopt;
			}

			auto evicted = std::vector<std::unique_ptr<Lane>>{};
			if (request->request.known_bytes > *available) {
				evicted.reserve(state->cached.size());
			}
			while (request->request.known_bytes > *available) {
				auto lane = std::move(state->cached.front());
				state->cached.pop_front();
				state->cached_bytes -= lane->known_bytes();
				available = nlft_workspace_implementation::checked_add(
						*available, lane->known_bytes());
				if (!available) {
					throw std::length_error{"NLFT workspace accounting overflow"};
				}
				++state->idle_evictions;
				evicted.push_back(std::move(lane));
			}

			auto const reserved = nlft_workspace_implementation::checked_add(
					state->reserved_bytes, request->request.known_bytes);
			if (!reserved) {
				throw std::length_error{"NLFT workspace accounting overflow"};
			}
			state->reserved_bytes = *reserved;
			state->high_water_bytes = std::max(
					state->high_water_bytes, state->known_resident_bytes_unlocked());
			state->pending.pop_front();
			return Work{.request = request,
			            .lane = {},
			            .evicted = std::move(evicted),
			            .reused = false};
		}

		static auto drain(std::shared_ptr<State> const& state) noexcept -> void {
			for (;;) {
				auto work = std::optional<Work>{};
				try {
					work = next_work(state);
				} catch (...) {
					auto failed = std::shared_ptr<Request>{};
					{
						auto lock = std::scoped_lock{state->mutex};
						if (!state->pending.empty()) {
							failed = std::move(state->pending.front());
							state->pending.pop_front();
						}
					}
					if (failed != nullptr) {
						set_failure(failed, {.kind = nlft_workspace_implementation::
						                         classify_current_exception()});
					}
					// Keep draining: no release event is guaranteed after an
					// admission-side allocation failure, and later FIFO requests may
					// still be admissible.
					continue;
				}
				if (!work) {
					return;
				}
				// Retire incompatible idle storage before constructing its replacement;
				// otherwise real allocation could transiently exceed the admitted cap
				// even though the accounting reservation is already exact.
				work->evicted.clear();

				auto prepared_count = std::size_t{};
				auto lane_result =
						std::expected<std::unique_ptr<Lane>, NlftWorkspaceFailure>{
								std::unique_ptr<Lane>{}};
				if (work->lane != nullptr) {
					auto prepared = work->lane->prepare(work->request->request.required);
					if (prepared) {
						prepared_count = *prepared;
						lane_result = std::move(work->lane);
					} else {
						lane_result = std::unexpected(prepared.error());
					}
				} else {
					lane_result = Lane::create(state->planning_environment,
					                           work->request->request.maximum,
					                           work->request->request.required);
					prepared_count = nlft_workspace_implementation::warmed_plan_count(
							work->request->request.required.size());
				}

				if (!lane_result) {
					auto discarded = std::move(work->lane);
					{
						auto lock = std::scoped_lock{state->mutex};
						state->reserved_bytes -= work->request->request.known_bytes;
					}
					discarded.reset();
					set_failure(work->request, lane_result.error());
					continue;
				}

				{
					auto lock = std::scoped_lock{state->mutex};
					state->reserved_bytes -= (*lane_result)->known_bytes();
					state->active_bytes += (*lane_result)->known_bytes();
					++state->active_leases;
					state->warmed_forward_plans += prepared_count;
					state->warmed_inverse_plans += prepared_count;
					if (work->reused) {
						++state->cache_hits;
					} else {
						++state->lane_constructions;
					}
				}
				set_success(work->request, LaneLease{state, std::move(*lane_result)});
			}
		}

		static auto set_success(std::shared_ptr<Request> const& request,
		                        LaneLease lease) noexcept -> void {
			try {
				request->promise.set_value(Admission{std::move(lease)});
			} catch (...) {
				try {
					request->promise.set_exception(std::current_exception());
				} catch (...) {
				}
			}
		}

		static auto set_failure(std::shared_ptr<Request> const& request,
		                        NlftWorkspaceFailure failure) noexcept -> void {
			try {
				request->promise.set_value(
						Admission{std::unexpected(std::move(failure))});
			} catch (...) {
				try {
					request->promise.set_exception(std::current_exception());
				} catch (...) {
				}
			}
		}

		PlanningEnvironment planning_environment;
		std::size_t max_resident_bytes{};
		std::size_t leased_coefficient_bytes{};
		std::size_t maximum_lane_bytes{};
		std::size_t coefficient_high_water_bytes{};
		std::size_t active_bytes{};
		std::size_t cached_bytes{};
		std::size_t reserved_bytes{};
		std::size_t high_water_bytes{};
		std::size_t active_coefficient_leases{};
		std::size_t active_leases{};
		std::size_t lane_constructions{};
		std::size_t cache_hits{};
		std::size_t idle_evictions{};
		std::size_t warmed_forward_plans{};
		std::size_t warmed_inverse_plans{};
		bool draining{};
		mutable std::mutex mutex;
		std::deque<std::unique_ptr<Lane>> cached;
		std::deque<std::shared_ptr<Request>> pending;
	};

	[[nodiscard]] static auto normalize(NlftLaneRequest request)
			-> std::expected<NormalizedRequest, NlftWorkspaceFailure> {
		if (!nlft_workspace_implementation::valid_transform_length(
						request.maximum_transform_length)) {
			return std::unexpected(NlftWorkspaceFailure{
					.kind = NlftWorkspaceFailureKind::InvalidTransformLength});
		}
		try {
			if (request.required_transform_lengths.empty()) {
				request.required_transform_lengths.push_back(
						request.maximum_transform_length);
			}
			if (!std::ranges::all_of(
							request.required_transform_lengths, [&](auto length) {
								return nlft_workspace_implementation::valid_transform_length(
													 length) &&
				               length <= request.maximum_transform_length;
							})) {
				return std::unexpected(NlftWorkspaceFailure{
						.kind = NlftWorkspaceFailureKind::InvalidTransformLength});
			}
			std::ranges::sort(request.required_transform_lengths);
			auto const unique =
					std::ranges::unique(request.required_transform_lengths);
			request.required_transform_lengths.erase(unique.begin(), unique.end());
		} catch (...) {
			return std::unexpected(NlftWorkspaceFailure{
					.kind = nlft_workspace_implementation::classify_current_exception()});
		}

		auto const known = nlft_workspace_implementation::checked_lane_bytes(
				request.maximum_transform_length, sizeof(Scalar));
		if (!known) {
			return std::unexpected(NlftWorkspaceFailure{
					.kind = NlftWorkspaceFailureKind::ResourceOverflow});
		}
		return NormalizedRequest{
				.maximum = request.maximum_transform_length,
				.known_bytes = *known,
				.required = std::move(request.required_transform_lengths)};
	}

	explicit NlftWorkspace(std::shared_ptr<State> state) noexcept
			: state_{std::move(state)} {}

	std::shared_ptr<State> state_;
};

template <NlftFftScalar Scalar>
auto NlftWorkspace<Scalar>::LaneLease::release() noexcept -> void {
	if (lane_ != nullptr) {
		auto state = std::exchange(state_, {});
		auto lane = std::move(lane_);
		State::release(std::move(state), std::move(lane));
	}
}

template <NlftFftScalar Scalar>
auto NlftWorkspace<Scalar>::CoefficientLease::release() noexcept -> void {
	if (state_ != nullptr) {
		auto state = std::exchange(state_, {});
		auto const bytes = std::exchange(bytes_, 0);
		State::release_coefficients(std::move(state), bytes);
	}
}

template <NlftFftScalar Scalar>
auto NlftWorkspace<Scalar>::CoefficientLease::shrink_to(
		std::size_t bytes) noexcept -> void {
	if (bytes > bytes_) {
		std::terminate();
	}
	if (bytes == bytes_) {
		return;
	}
	auto const released = bytes_ - bytes;
	bytes_ = bytes;
	State::shrink_coefficients(state_, released);
}

}  // namespace qsp_tools::nlft::details
/** @endcond */
