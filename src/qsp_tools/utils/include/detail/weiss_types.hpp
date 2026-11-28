#pragma once

#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <utility>

#include <intervals.hpp>

#include "function_info.hpp"
#include "polynomial/core.hpp"
#include "polynomial/disc_norm.hpp"
#include "qsp_execution_policy.hpp"

namespace qsp_tools::weiss {

/** @brief Typed failures reported by Weiss interpolation and completion. */
enum class Error : std::uint8_t {
	InvalidConfiguration,
	InvalidInterpolationInput,
	NonFiniteInput,
	NonAnalyticPolynomial,
	InvalidPolynomial,
	SupNormFailure,
	InsufficientContractivityMargin,
	DirectedRoundingFailure,
	OutwardArithmeticFailure,
	GridLimit,
	WorkspaceLimit,
	WorkLimit,
	ResourceOverflow,
	AllocationFailure,
	NumericalInstability,
	NotConverged,
};

/** @brief Resource units for a stopped completion attempt. */
enum class CompletionResourceKind : std::uint8_t {
	grid_size,
	logical_work,
	workspace_bytes,
	iterations,
};

/** @brief Requested and available resource counts in the named units. */
struct CompletionResource final {
	CompletionResourceKind kind{};
	std::size_t requested{};
	std::size_t available{};
};

/** @brief Compact stopping facts; no unfinished factor or iteration history. */
template <std::floating_point Real>
struct CompletionProgress final {
	/** Last established residual; absent until its reduction completes. */
	std::optional<Real> residual_upper_bound{};
	/** Completed iteration count associated with the residual; exact constant is
	 * zero. */
	std::optional<std::size_t> completed_iteration{};
	/** Grid associated with the residual; exact constant is zero. */
	std::optional<std::size_t> completed_grid_size{};
	/** Admitted logical work, including work whose execution may not finish. */
	std::size_t charged_logical_work{};
	/** Last computed workspace model, including a rejected reservation. */
	std::optional<std::size_t> modeled_workspace_bytes{};
	/** Peak admitted workspace model, not measured resident memory. */
	std::size_t peak_admitted_workspace_bytes{};
	std::optional<CompletionResource> resource{};
};

/** @brief Why a successful Weiss completion stopped. */
enum class Termination : std::uint8_t {
	ExactConstant,
	CertifiedResidual,
};

/**
 * @brief Deterministic resource limits for norm admission and factorization.
 *
 * Grid, workspace, and work are independent per-stage caps: certified norm
 * admission and Weiss spectral factorization each receive the full configured
 * limit. They are not aggregate budgets shared across the two stages.
 */
struct Options {
	/** Maximum number of Weiss spectral-factorization attempts. */
	std::size_t max_iterations = 10;
	/** Emit progress logs through spdlog when true. */
	bool verbose = false;
	std::size_t max_grid_size = std::size_t{1} << 20U;
	/**
	 * Maximum deterministic explicit-buffer workspace. The model excludes
	 * allocator metadata and backend-private FFT scratch and is not an RSS cap.
	 */
	std::size_t max_workspace_bytes = std::size_t{1} << 30U;
	/** Maximum per-stage deterministic logical arithmetic work. */
	std::size_t max_work = std::size_t{1} << 33U;
	/** Explicit dispatch of independent Weiss blocks; arithmetic is unchanged. */
	execution::BlockExecution block_execution{};
};

namespace details {
/** @cond INTERNAL */
class CompletionReportFactory;
/** @endcond */
}  // namespace details

/** @brief Immutable completed factor together with its admission evidence. */
template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
class CompletionReport final {
 public:
	using scalar_type = Scalar;
	using real_type = real_t<Scalar>;
	using polynomial_type =
			polynomial::Polynomial<Scalar, polynomial::Basis::Laurent>;

	class Admission final {
		friend class CompletionReport;

		Admission(polynomial::SupNormEnclosure<real_type> norm_enclosure,
		          real_type gap_lower_bound)
				: norm_enclosure_{std::move(norm_enclosure)},
					gap_lower_bound_{gap_lower_bound} {}

	 public:
		Admission(Admission const&) = default;
		Admission(Admission&&) noexcept = default;
		auto operator=(Admission const&) -> Admission& = delete;
		auto operator=(Admission&&) noexcept -> Admission& = delete;

		[[nodiscard]] auto norm_enclosure() const noexcept
				-> polynomial::SupNormEnclosure<real_type> const& {
			return norm_enclosure_;
		}
		[[nodiscard]] auto gap_lower_bound() const noexcept -> real_type {
			return gap_lower_bound_;
		}

	 private:
		polynomial::SupNormEnclosure<real_type> norm_enclosure_;
		real_type gap_lower_bound_{};
	};

	class Residual final {
		friend class CompletionReport;

		explicit Residual(real_type upper_bound) : upper_bound_{upper_bound} {}

	 public:
		Residual(Residual const&) = default;
		Residual(Residual&&) noexcept = default;
		auto operator=(Residual const&) -> Residual& = delete;
		auto operator=(Residual&&) noexcept -> Residual& = delete;

		[[nodiscard]] auto upper_bound() const noexcept -> real_type {
			return upper_bound_;
		}

	 private:
		real_type upper_bound_{};
	};

	class Resources final {
		friend class CompletionReport;

		Resources(std::size_t iterations,
		          std::size_t final_grid_size,
		          std::size_t peak_grid_size,
		          std::size_t final_workspace_bytes,
		          std::size_t peak_workspace_bytes,
		          std::size_t work)
				: iterations_{iterations},
					final_grid_size_{final_grid_size},
					peak_grid_size_{peak_grid_size},
					final_workspace_bytes_{final_workspace_bytes},
					peak_workspace_bytes_{peak_workspace_bytes},
					work_{work} {}

	 public:
		Resources(Resources const&) = default;
		Resources(Resources&&) noexcept = default;
		auto operator=(Resources const&) -> Resources& = delete;
		auto operator=(Resources&&) noexcept -> Resources& = delete;

		[[nodiscard]] auto iterations() const noexcept -> std::size_t {
			return iterations_;
		}
		[[nodiscard]] auto final_grid_size() const noexcept -> std::size_t {
			return final_grid_size_;
		}
		[[nodiscard]] auto peak_grid_size() const noexcept -> std::size_t {
			return peak_grid_size_;
		}
		[[nodiscard]] auto final_workspace_bytes() const noexcept -> std::size_t {
			return final_workspace_bytes_;
		}
		[[nodiscard]] auto peak_workspace_bytes() const noexcept -> std::size_t {
			return peak_workspace_bytes_;
		}
		[[nodiscard]] auto work() const noexcept -> std::size_t { return work_; }

	 private:
		std::size_t iterations_{};
		std::size_t final_grid_size_{};
		std::size_t peak_grid_size_{};
		std::size_t final_workspace_bytes_{};
		std::size_t peak_workspace_bytes_{};
		std::size_t work_{};
	};

	CompletionReport(CompletionReport const&) = default;
	CompletionReport(CompletionReport&&) noexcept = default;
	auto operator=(CompletionReport const&) -> CompletionReport& = delete;
	auto operator=(CompletionReport&&) noexcept -> CompletionReport& = delete;
	~CompletionReport() = default;

	[[nodiscard]] auto factor() const noexcept -> polynomial_type const& {
		return factor_;
	}
	[[nodiscard]] auto admission() const noexcept -> Admission const& {
		return admission_;
	}
	[[nodiscard]] auto residual() const noexcept -> Residual const& {
		return residual_;
	}
	[[nodiscard]] auto resources() const noexcept -> Resources const& {
		return resources_;
	}
	[[nodiscard]] auto termination() const noexcept -> Termination {
		return termination_;
	}

 private:
	/** @cond INTERNAL */
	friend class details::CompletionReportFactory;
	/** @endcond */

	CompletionReport(polynomial_type factor,
	                 polynomial::SupNormEnclosure<real_type> norm_enclosure,
	                 real_type gap_lower_bound,
	                 real_type residual_upper_bound,
	                 Termination termination,
	                 std::size_t iterations,
	                 std::size_t final_grid_size,
	                 std::size_t peak_grid_size,
	                 std::size_t final_workspace_bytes,
	                 std::size_t peak_workspace_bytes,
	                 std::size_t work)
			: factor_{std::move(factor)},
				admission_{std::move(norm_enclosure), gap_lower_bound},
				residual_{residual_upper_bound},
				resources_{iterations,           final_grid_size,
				           peak_grid_size,       final_workspace_bytes,
				           peak_workspace_bytes, work},
				termination_{termination} {}

	polynomial_type factor_;
	Admission admission_;
	Residual residual_;
	Resources resources_;
	Termination termination_{};
};

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
using CompletionResult = std::expected<CompletionReport<Scalar>, Error>;

}  // namespace qsp_tools::weiss
