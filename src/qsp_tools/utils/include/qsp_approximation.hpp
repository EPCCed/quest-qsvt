#pragma once

#include "remez.hpp"

#include <hpx/modules/async_combinators.hpp>
#include <hpx/modules/executors.hpp>
#include <memory>
#include <string>
#include <string_view>

namespace qsp_tools::approximation {

/** Failures of construction, distinct from later synthesis failures. */
enum class FailureCode : std::uint8_t {
	invalid_request,
	unsupported_request,
	resource_limit,
	resource_overflow,
	allocation_failure,
	construction_failure,
	nonconvergence,
	invalid_output
};

/** Compact failure information; no unfinished iterate is a certificate. */
struct Failure final {
	FailureCode code{};
	std::optional<remez::RemezFailure> remez_cause;
	std::optional<remez::RemezTermination> termination;
	std::optional<std::size_t> requested_bytes;
	std::optional<std::size_t> available_bytes;
};

/** Domain of the real Chebyshev transformation, in the standard variable. */
enum class GlobalDomain : std::uint8_t { real_unit_interval };

/** Explicit requirements for one construction in the degree-at-most-d space. */
template <critical_point::interval_real Real>
struct FixedDegreeOptions final {
	int degree{};
	critical_point::interval_t<Real> physical_domain{Real{-1}, Real{1}};
	Real normalization{Real{1}};
	Real strict_slack{};
	/** Required later admission gap; construction does not establish it. */
	Real required_contractivity_margin{};
	/** Compact result payload and owner, excluding construction workspace. */
	std::size_t max_result_bytes{std::size_t{1} << 30U};
};

/** Validated physical mapping and explicit output scaling for a fixed degree.
 */
template <critical_point::interval_real Real>
class FixedDegreeRequest final {
 public:
	[[nodiscard]] static auto create(FixedDegreeOptions<Real> options)
			-> std::expected<FixedDegreeRequest, Failure> {
		auto map = remez::RemezDomainMap<Real>::create(options.physical_domain);
		if (!map || options.degree < 0 ||
		    options.degree == std::numeric_limits<int>::max() ||
		    !std::isfinite(options.normalization) ||
		    !(options.normalization > Real{}) ||
		    !std::isfinite(options.strict_slack) || options.strict_slack < Real{} ||
		    !(options.strict_slack < Real{1}) ||
		    !std::isfinite(options.required_contractivity_margin) ||
		    options.required_contractivity_margin < Real{} ||
		    !(options.required_contractivity_margin < Real{1}) ||
		    options.max_result_bytes == 0) {
			return std::unexpected(Failure{.code = FailureCode::invalid_request});
		}
		auto const scale = (Real{1} - options.strict_slack) / options.normalization;
		if (!std::isfinite(scale) || !(scale > Real{})) {
			return std::unexpected(Failure{.code = FailureCode::invalid_request});
		}
		return FixedDegreeRequest{std::move(options), std::move(*map), scale};
	}

	[[nodiscard]] auto degree() const noexcept -> int { return options_.degree; }
	[[nodiscard]] auto domain_map() const noexcept
			-> remez::RemezDomainMap<Real> const& {
		return map_;
	}
	[[nodiscard]] auto output_scale() const noexcept -> Real { return scale_; }
	[[nodiscard]] auto options() const noexcept
			-> FixedDegreeOptions<Real> const& {
		return options_;
	}

 private:
	FixedDegreeRequest(FixedDegreeOptions<Real> options,
	                   remez::RemezDomainMap<Real> map,
	                   Real scale)
			: options_{std::move(options)}, map_{std::move(map)}, scale_{scale} {}
	FixedDegreeOptions<Real> options_;
	remez::RemezDomainMap<Real> map_;
	Real scale_{};
};

/** An observation on a finite set, never a uniform bound. */
template <critical_point::interval_real Real>
struct SampledMaximum final {
	Real value{};
	std::size_t samples{};
};

/** An established supremum fitting-error bound on the recorded fitting set. */
template <critical_point::interval_real Real>
struct UniformUpperBound final {
	Real value{};
};

/** Distance from optimality in the chosen approximation space, not accuracy. */
template <critical_point::interval_real Real>
struct MinimaxGap final {
	Real upper_bound{};
};

/** Errors compare the stored polynomial with output_scale * function. */
template <critical_point::interval_real Real>
struct FittingError final {
	std::optional<SampledMaximum<Real>> sampled_maximum;
	std::optional<UniformUpperBound<Real>> uniform_upper_bound;
	std::optional<MinimaxGap<Real>> minimax_gap;
};

/** Optimizer stopping tolerances, independent of fitting accuracy and margin.
 */
template <critical_point::interval_real Real>
struct OptimizerStopping final {
	Real absolute{};
	Real relative{};
};

/** @cond INTERNAL */
namespace detail {
template <critical_point::interval_real Real>
struct Storage final {
	FixedDegreeRequest<Real> request;
	std::string method;
	std::optional<remez::RemezPolynomial<Real>> polynomial;
	FittingError<Real> error;
	std::optional<OptimizerStopping<Real>> stopping;
	std::size_t bytes{};
};

template <typename Function, critical_point::interval_real Real>
struct ScaledTarget final {
	Function const& function;
	Real scale;
	template <typename Scalar>
		requires requires(Function const& f, Scalar const& value) {
			Scalar{std::invoke(f, value)};
		}
	[[nodiscard]] auto operator()(Scalar const& value) const -> Scalar {
		return Scalar{Scalar{std::invoke(function, value)} * Scalar{scale}};
	}
};

struct ResultAccess;
}  // namespace detail
/** @endcond */

/** Immutable real Chebyshev output with separately scoped approximation
 * evidence. */
template <critical_point::interval_real Real>
class ChebyshevApproximation final {
 public:
	[[nodiscard]] auto coefficients() const noexcept
			-> Eigen::VectorX<Real> const& {
		return storage_->polynomial->coefficients();
	}
	[[nodiscard]] auto evaluate(Real physical_argument) const -> Real {
		return storage_->polynomial->evaluate(physical_argument);
	}
	[[nodiscard]] auto request() const noexcept
			-> FixedDegreeRequest<Real> const& {
		return storage_->request;
	}
	[[nodiscard]] auto domain_map() const noexcept
			-> remez::RemezDomainMap<Real> const& {
		return request().domain_map();
	}
	[[nodiscard]] auto fitting_set() const noexcept
			-> std::span<critical_point::interval_t<Real> const> {
		return {&domain_map().domain(), std::size_t{1}};
	}
	[[nodiscard]] auto global_domain() const noexcept -> GlobalDomain {
		return GlobalDomain::real_unit_interval;
	}
	[[nodiscard]] auto requested_degree() const noexcept -> int {
		return request().degree();
	}
	[[nodiscard]] auto output_scale() const noexcept -> Real {
		return request().output_scale();
	}
	[[nodiscard]] auto method() const noexcept -> std::string_view {
		return storage_->method;
	}
	[[nodiscard]] static constexpr auto precision_digits() noexcept -> int {
		return std::numeric_limits<Real>::digits;
	}
	[[nodiscard]] auto error() const noexcept -> FittingError<Real> const& {
		return storage_->error;
	}
	[[nodiscard]] auto optimizer_stopping() const noexcept
			-> std::optional<OptimizerStopping<Real>> const& {
		return storage_->stopping;
	}
	/** Deterministic retained payload/owner accounting, not measured RSS. */
	[[nodiscard]] auto modeled_storage_bytes() const noexcept -> std::size_t {
		return storage_->bytes;
	}

 private:
	friend struct detail::ResultAccess;
	explicit ChebyshevApproximation(
			std::shared_ptr<detail::Storage<Real> const> storage)
			: storage_{std::move(storage)} {}
	std::shared_ptr<detail::Storage<Real> const> storage_;
};

/** @cond INTERNAL */
namespace detail {
struct ResultAccess final {
	template <critical_point::interval_real Real>
	[[nodiscard]] static auto seal(std::shared_ptr<Storage<Real>> storage)
			-> ChebyshevApproximation<Real> {
		return ChebyshevApproximation<Real>{std::move(storage)};
	}
};
}  // namespace detail
/** @endcond */

/** Explicit adapter for the existing certified Remez constructor. */
template <critical_point::interval_real Real>
struct CertifiedRemez final {
	static constexpr std::string_view name = "certified_remez";
	remez::RemezConfig<Real> config{};

	template <typename Executor, typename Function>
		requires hpx::traits::is_two_way_executor_v<Executor> &&
		         remez::CertifyingRemezFunction<Function, Real>
	[[nodiscard]] auto operator()(Executor const& executor,
	                              Function const& function,
	                              FixedDegreeRequest<Real> const& request) const
			-> std::expected<remez::RemezReport<Real>, Failure> {
		auto report =
				hpx::dataflow(executor, [&] {
					return remez::remez_approximation<Real>(function, request.degree(),
					                                        request.domain_map(), config);
				}).get();
		if (!report) {
			return std::unexpected(Failure{.code = FailureCode::construction_failure,
			                               .remez_cause = report.error()});
		}
		if (report->termination() != remez::RemezTermination::Certified) {
			return std::unexpected(Failure{.code = FailureCode::nonconvergence,
			                               .termination = report->termination()});
		}
		return std::move(*report);
	}
};

/** Compact result storage bound, established before invoking a constructor. */
template <critical_point::interval_real Real>
[[nodiscard]] auto result_storage_bytes(FixedDegreeRequest<Real> const& request,
                                        std::string_view method)
		-> std::expected<std::size_t, Failure> {
	auto const coefficient_bytes = remez::detail::checked_size_product(
			static_cast<std::size_t>(request.degree()) + 1U, sizeof(Real));
	auto const fixed_bytes = remez::detail::checked_size_sum(
			sizeof(detail::Storage<Real>), method.size());
	auto const bytes =
			coefficient_bytes && fixed_bytes
	        ? remez::detail::checked_size_sum(*coefficient_bytes, *fixed_bytes)
	        : std::nullopt;
	if (!bytes) {
		return std::unexpected(Failure{.code = FailureCode::resource_overflow});
	}
	return *bytes;
}

/** Construct at the requested degree without promising application accuracy. */
template <typename Executor,
          critical_point::interval_real Real,
          typename Function>
	requires remez::CertifyingRemezFunction<std::remove_cvref_t<Function>, Real>
[[nodiscard]] auto approximate(Executor executor,
                               CertifiedRemez<Real> const& algorithm,
                               Function&& function,
                               FixedDegreeRequest<Real> const& request)
		-> std::expected<ChebyshevApproximation<Real>, Failure> {
	auto bytes = result_storage_bytes(request, algorithm.name);
	if (!bytes) {
		return std::unexpected(bytes.error());
	}
	if (*bytes > request.options().max_result_bytes) {
		return std::unexpected(
				Failure{.code = FailureCode::resource_limit,
				        .requested_bytes = *bytes,
				        .available_bytes = request.options().max_result_bytes});
	}
	try {
		auto storage = std::make_shared<detail::Storage<Real>>(
				detail::Storage<Real>{.request = request,
				                      .method = std::string{algorithm.name},
				                      .bytes = *bytes});
		auto target = detail::ScaledTarget<std::remove_cvref_t<Function>, Real>{
				function, request.output_scale()};
		auto report = algorithm(executor, target, request);
		if (!report) {
			return std::unexpected(std::move(report.error()));
		}
		storage->error.uniform_upper_bound =
				UniformUpperBound<Real>{report->upper_bound()};
		storage->error.minimax_gap = MinimaxGap<Real>{report->gap()};
		storage->stopping =
				OptimizerStopping<Real>{report->config().absolute_tolerance(),
				                        report->config().relative_tolerance()};
		storage->polynomial.emplace(std::move(*report).into_polynomial());
		return detail::ResultAccess::seal(std::move(storage));
	} catch (std::bad_alloc const&) {
		return std::unexpected(Failure{.code = FailureCode::allocation_failure});
	} catch (std::length_error const&) {
		return std::unexpected(Failure{.code = FailureCode::allocation_failure});
	} catch (...) {
		return std::unexpected(Failure{.code = FailureCode::construction_failure});
	}
}

}  // namespace qsp_tools::approximation
