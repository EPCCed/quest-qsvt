#pragma once

#include "qsp_approximation.hpp"
#include "qsp_solver.hpp"

#include <cstddef>
#include <expected>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

namespace qsp_tools::solvers {

/** @cond INTERNAL */
namespace detail {
struct ApproximationRequestFactory;

template <PipelineReal Real>
[[nodiscard]] auto valid_approximation_phase_options(
		approximation::FixedDegreeRequest<Real> const& request,
		PipelineOptions<Real> const& options) -> bool {
	// The current completion tolerance also gates admission. Keep the requested
	// margin explicit and reject incompatible policy instead of changing either.
	return valid_phase_options(options) &&
	       options.completion_tolerance >=
	           request.options().required_contractivity_margin;
}
}  // namespace detail
/** @endcond */

/** Classic synthesis request sharing a completed immutable approximation. */
template <PipelineReal Real>
class ApproximationPhaseRequest final {
 public:
	using real_type = Real;
	using approximation_type = approximation::ChebyshevApproximation<Real>;
	using polynomial_type = typename approximation_type::polynomial_type;
	static constexpr auto route = PipelineRoute::phases;

	[[nodiscard]] auto polynomial() const noexcept -> polynomial_type const& {
		return approximation_.polynomial();
	}
	[[nodiscard]] auto source_approximation() const noexcept
			-> approximation_type const& {
		return approximation_;
	}
	[[nodiscard]] auto options() const noexcept -> PipelineOptions<Real> const& {
		return options_;
	}

 private:
	friend struct detail::ApproximationRequestFactory;
	ApproximationPhaseRequest(approximation_type source,
	                          PipelineOptions<Real> options)
			: approximation_{std::move(source)}, options_{std::move(options)} {}
	approximation_type approximation_;
	PipelineOptions<Real> options_;
};

/** @cond INTERNAL */
namespace detail {
struct ApproximationRequestFactory final {
	template <PipelineReal Real>
	[[nodiscard]] static auto create(
			approximation::ChebyshevApproximation<Real> source,
			PipelineOptions<Real> options) -> ApproximationPhaseRequest<Real> {
		return ApproximationPhaseRequest<Real>{std::move(source),
		                                       std::move(options)};
	}
};

template <PipelineReal Real>
struct PipelineBuilder<ApproximationPhaseRequest<Real>> final
    : PolynomialPipelineBuilder<ApproximationPhaseRequest<Real>,
                                PipelineRoute::phases> {};
}  // namespace detail
/** @endcond */

/**
 * Share the standard-variable polynomial with normal synthesis. Physical
 * mapping stays in source_approximation(); synthesis still establishes
 * contractivity.
 */
template <PipelineReal Real>
[[nodiscard]] auto make_approximation_phase_request(
		approximation::ChebyshevApproximation<Real> const& source,
		PipelineOptions<Real> options = {})
		-> std::expected<ApproximationPhaseRequest<Real>, PipelineFailure<Real>> {
	if (!detail::valid_approximation_phase_options(source.request(), options)) {
		return std::unexpected(detail::request_failure<Real>(
				PipelineRequestFailure::invalid_stage_policy,
				PipelineFailureCode::invalid_configuration));
	}
	return detail::ApproximationRequestFactory::create(source,
	                                                   std::move(options));
}

/** Independent synthesis policy and opt-in retention of compact approximation.
 */
template <PipelineReal Real>
struct ApproximationSynthesisOptions final {
	PipelineOptions<Real> pipeline{};
	bool retain_approximation_on_failure{false};
	/** Same modeled payload/owner scope as modeled_storage_bytes(), not RSS. */
	std::size_t max_retained_approximation_bytes{std::size_t{1} << 30U};
};

/** Approximation failures and original typed polynomial-pipeline failures. */
template <PipelineReal Real>
using ApproximationSynthesisFailure =
		std::variant<approximation::Failure, PipelineFailure<Real>>;

/**
 * Normal successful output contains both stages. On failure the approximation
 * is present only when its retention was requested, admitted and completed.
 * Polynomial synthesis certificates do not include function-fitting error.
 */
template <PipelineReal Real>
struct ApproximationSynthesisResult final {
	std::optional<approximation::ChebyshevApproximation<Real>> approximation;
	std::expected<PipelineReport<Real>, ApproximationSynthesisFailure<Real>>
			synthesis;
};

/** @cond INTERNAL */
namespace detail {
template <PipelineReal Real>
[[nodiscard]] auto admit_approximation_retention(
		std::size_t bytes,
		ApproximationSynthesisOptions<Real> const& options)
		-> std::expected<void, approximation::Failure> {
	if (options.retain_approximation_on_failure &&
	    bytes > options.max_retained_approximation_bytes) {
		return std::unexpected(approximation::Failure{
				.code = approximation::FailureCode::resource_limit,
				.requested_bytes = bytes,
				.available_bytes = options.max_retained_approximation_bytes});
	}
	return {};
}

template <PipelineReal Real, typename Failure>
[[nodiscard]] auto approximation_synthesis_failure(
		Failure failure,
		std::optional<approximation::ChebyshevApproximation<Real>> source =
				std::nullopt) -> ApproximationSynthesisResult<Real> {
	return {.approximation = std::move(source),
	        .synthesis = std::unexpected(
							ApproximationSynthesisFailure<Real>{std::move(failure)})};
}
}  // namespace detail
/** @endcond */

/** Synthesize classic phases without copying the approximation's source
 * coefficients. */
template <execution::QSPExecutor Executor, PipelineReal Real>
[[nodiscard]] auto run_approximation_qsp(
		Executor executor,
		approximation::ChebyshevApproximation<Real> const& source,
		ApproximationSynthesisOptions<Real> options = {})
		-> ApproximationSynthesisResult<Real> {
	auto admitted = detail::admit_approximation_retention(
			source.modeled_storage_bytes(), options);
	if (!admitted) {
		return detail::approximation_synthesis_failure<Real>(
				std::move(admitted.error()));
	}
	// Establish the failure-publication owner before submitting any pipeline
	// work.
	auto retained = options.retain_approximation_on_failure
	                    ? std::optional{source}
	                    : std::nullopt;
	auto request =
			make_approximation_phase_request(source, std::move(options.pipeline));
	if (!request) {
		return detail::approximation_synthesis_failure<Real>(
				std::move(request.error()), std::move(retained));
	}
	auto result = run_qsp(std::move(executor), std::move(*request));
	if (result) {
		retained = source;
	}
	return {.approximation = std::move(retained),
	        .synthesis = std::move(result).transform_error(
							[](PipelineFailure<Real>&& failure) {
								return ApproximationSynthesisFailure<Real>{std::move(failure)};
							})};
}

/**
 * Explicitly selected one-shot approximation followed by classic phase
 * synthesis. Retention capacity and stage policy are admitted before
 * approximation begins.
 */
template <execution::QSPExecutor Executor,
          typename Algorithm,
          PipelineReal Real,
          typename Function>
	requires approximation::FixedDegreeConstructor<Algorithm,
	                                               Executor,
	                                               std::remove_cvref_t<Function>,
	                                               Real>
[[nodiscard]] auto run_function_qsp(
		Executor executor,
		Algorithm const& algorithm,
		Function&& function,
		approximation::FixedDegreeRequest<Real> const& request,
		ApproximationSynthesisOptions<Real> options = {})
		-> ApproximationSynthesisResult<Real> {
	if (!detail::valid_approximation_phase_options(request, options.pipeline)) {
		return detail::approximation_synthesis_failure<Real>(
				detail::request_failure<Real>(
						PipelineRequestFailure::invalid_stage_policy,
						PipelineFailureCode::invalid_configuration));
	}
	auto bytes = approximation::result_storage_bytes(request, Algorithm::name);
	if (!bytes) {
		return detail::approximation_synthesis_failure<Real>(
				std::move(bytes.error()));
	}
	auto admitted = detail::admit_approximation_retention(*bytes, options);
	if (!admitted) {
		return detail::approximation_synthesis_failure<Real>(
				std::move(admitted.error()));
	}
	auto source = approximation::approximate(
			executor, algorithm, std::forward<Function>(function), request);
	if (!source) {
		return detail::approximation_synthesis_failure<Real>(
				std::move(source.error()));
	}
	return run_approximation_qsp(std::move(executor), *source,
	                             std::move(options));
}

}  // namespace qsp_tools::solvers
