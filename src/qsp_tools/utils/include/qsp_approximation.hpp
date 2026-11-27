#pragma once

#include "detail/shared_owner_allocator.hpp"
#include "polynomial/core.hpp"
#include "remez.hpp"

#include <hpx/modules/async_combinators.hpp>
#include <hpx/modules/executors.hpp>
#include <memory>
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

/** Units of an exhausted approximation resource. */
enum class Resource : std::uint8_t { degree, logical_work, modeled_bytes };

/** Requested and available quantities have the units named by resource. */
struct ResourceExhaustion final {
	Resource resource{};
	std::size_t requested{};
	std::size_t available{};
};

/** Compact failure information; no unfinished iterate is a certificate. */
struct Failure final {
	FailureCode code{};
	std::optional<remez::RemezFailure> remez_cause;
	std::optional<remez::RemezTermination> termination;
	std::optional<std::size_t> requested_bytes;
	std::optional<std::size_t> available_bytes;
	std::optional<ResourceExhaustion> exhausted;
};

/** Domain of the real Chebyshev transformation, in the standard variable. */
enum class GlobalDomain : std::uint8_t { real_unit_interval };

/** Parity of coefficients in the standard Chebyshev variable. */
enum class ParityRequirement : std::uint8_t { unrestricted, even, odd };

/** Native scalar representation, independent of its name or object size. */
struct ScalarPrecision final {
	int radix{};
	int digits{};
	int min_exponent{};
	int max_exponent{};
	bool has_subnormals{};

	template <critical_point::interval_real Real>
	[[nodiscard]] static constexpr auto of() noexcept -> ScalarPrecision {
		return {std::numeric_limits<Real>::radix,
		        std::numeric_limits<Real>::digits,
		        std::numeric_limits<Real>::min_exponent,
		        std::numeric_limits<Real>::max_exponent,
		        std::numeric_limits<Real>::denorm_min() > Real{}};
	}
	friend constexpr auto operator==(ScalarPrecision const&,
	                                 ScalarPrecision const&) -> bool = default;
};

/** Explicit requirements for one construction in the degree-at-most-d space. */
template <critical_point::interval_real Real>
struct FixedDegreeOptions final {
	int degree{};
	critical_point::interval_t<Real> physical_domain{Real{-1}, Real{1}};
	/** Ordered disjoint physical intervals; empty selects physical_domain. */
	std::vector<critical_point::interval_t<Real>> fitting_set;
	Real normalization{Real{1}};
	Real strict_slack{};
	/** Required later admission gap; construction does not establish it. */
	Real required_contractivity_margin{};
	ParityRequirement parity{ParityRequirement::unrestricted};
	/** Modeled payload/owner; excludes allocator, control-block and workspace
	 * bytes. */
	std::size_t max_result_bytes{std::size_t{1} << 30U};
};

/** Validated physical mapping and explicit output scaling for a fixed degree.
 * Mapping and scaling use nearest rounding and restore the caller's mode.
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
		    options.max_result_bytes == 0 ||
		    (options.parity != ParityRequirement::unrestricted &&
		     options.parity != ParityRequirement::even &&
		     options.parity != ParityRequirement::odd)) {
			return std::unexpected(Failure{.code = FailureCode::invalid_request});
		}
		auto scale = remez::detail::with_nearest_rounding(
				[&]() -> std::expected<Real, remez::RemezFailure> {
					// Materialize before restoration: GCC can otherwise sink this
					// scalar arithmetic past the indirect rounding-mode setter.
					volatile Real rounded =
							(Real{1} - options.strict_slack) / options.normalization;
					return static_cast<Real>(rounded);
				});
		if (!scale) {
			return std::unexpected(Failure{.code = FailureCode::construction_failure,
			                               .remez_cause = scale.error()});
		}
		if (!std::isfinite(*scale) || !(*scale > Real{})) {
			return std::unexpected(Failure{.code = FailureCode::invalid_request});
		}
		try {
			if (options.fitting_set.empty()) {
				options.fitting_set.push_back(options.physical_domain);
			}
			auto const contained =
					std::ranges::all_of(options.fitting_set, [&](auto const& interval) {
						return !interval.is_empty() &&
						       std::isfinite(interval.lower_unchecked()) &&
						       std::isfinite(interval.upper_unchecked()) &&
						       options.physical_domain.contains(
											 interval.lower_unchecked()) &&
						       options.physical_domain.contains(interval.upper_unchecked());
					});
			auto const overlap = std::ranges::adjacent_find(
					options.fitting_set, [](auto const& left, auto const& right) {
						return !(left.upper_unchecked() < right.lower_unchecked());
					});
			if (!contained || overlap != options.fitting_set.end()) {
				return std::unexpected(Failure{.code = FailureCode::invalid_request});
			}
			return FixedDegreeRequest{std::move(options), std::move(*map), *scale};
		} catch (std::bad_alloc const&) {
			return std::unexpected(Failure{.code = FailureCode::allocation_failure});
		} catch (std::length_error const&) {
			return std::unexpected(Failure{.code = FailureCode::allocation_failure});
		}
	}

	[[nodiscard]] auto degree() const noexcept -> int { return options_.degree; }
	[[nodiscard]] auto domain_map() const noexcept
			-> remez::RemezDomainMap<Real> const& {
		return map_;
	}
	[[nodiscard]] auto output_scale() const noexcept -> Real { return scale_; }
	[[nodiscard]] auto fitting_set() const noexcept
			-> std::span<critical_point::interval_t<Real> const> {
		return options_.fitting_set;
	}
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

/**
 * Numerical constructor output in increasing Chebyshev order, with degree+1
 * coefficients. Observations refer to the supplied scaled target on its fitting
 * set; this type cannot supply a uniform proof or minimax certificate.
 */
template <critical_point::interval_real Real>
struct NumericalConstruction final {
	Eigen::VectorX<Real> coefficients;
	std::optional<SampledMaximum<Real>> sampled_maximum;
	std::optional<OptimizerStopping<Real>> optimizer_stopping;
	/** Unmet producer contract accompanying a complete polynomial. This is
	 * not an optimizer diagnostic or absence of a minimax proof. */
	std::optional<Failure> completion_failure;
};

/** @cond INTERNAL */
namespace detail {
template <critical_point::interval_real Real>
struct Storage final {
	FixedDegreeRequest<Real> request;
	std::string_view method;
	std::optional<polynomial::Polynomial<Real, polynomial::Basis::Chebyshev>>
			polynomial;
	FittingError<Real> error;
	std::optional<OptimizerStopping<Real>> stopping;
	std::optional<remez::RemezTermination> termination;
	std::optional<remez::RemezProofKind> proof_kind;
	std::optional<Failure> completion_failure;
	std::size_t bytes{};
};

template <typename Function, critical_point::interval_real Real>
struct ScaledTarget final {
	Function const& function;
	Real scale;
	[[nodiscard]] auto operator()(Real value) const -> Real
		requires requires(Function const& f, Real point) {
			{ std::invoke(f, point) } -> std::convertible_to<Real>;
		}
	{
		return static_cast<Real>(std::invoke(function, value)) * scale;
	}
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
	using real_type = Real;
	using polynomial_type =
			polynomial::Polynomial<Real, polynomial::Basis::Chebyshev>;
	/** The supported polynomial acts on the standard variable, not physical x. */
	[[nodiscard]] auto polynomial() const noexcept -> polynomial_type const& {
		return *storage_->polynomial;
	}
	[[nodiscard]] auto coefficients() const noexcept
			-> Eigen::VectorX<Real> const& {
		return polynomial().coeffs();
	}
	[[nodiscard]] auto evaluate(Real physical_argument) const -> Real {
		return chebyshev::evaluate_chebyshev(
				coefficients(), domain_map().standard_argument(physical_argument));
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
		return request().fitting_set();
	}
	[[nodiscard]] auto parity_requirement() const noexcept -> ParityRequirement {
		return request().options().parity;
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
	/** Construction and storage use this native precision without conversion. */
	[[nodiscard]] static constexpr auto producing_precision() noexcept
			-> ScalarPrecision {
		return ScalarPrecision::of<Real>();
	}
	[[nodiscard]] static constexpr auto stored_precision() noexcept
			-> ScalarPrecision {
		return ScalarPrecision::of<Real>();
	}
	[[nodiscard]] auto error() const noexcept -> FittingError<Real> const& {
		return storage_->error;
	}
	[[nodiscard]] auto optimizer_stopping() const noexcept
			-> std::optional<OptimizerStopping<Real>> const& {
		return storage_->stopping;
	}
	/** Producer failure retained with its completed polynomial; explicit
	 * resubmission still uses ordinary synthesis admission. */
	[[nodiscard]] auto completion_failure() const noexcept
			-> std::optional<Failure> const& {
		return storage_->completion_failure;
	}
	/** The constructor's stopping outcome, independent of fitting accuracy. */
	[[nodiscard]] auto optimizer_termination() const noexcept
			-> std::optional<remez::RemezTermination> const& {
		return storage_->termination;
	}
	/** Minimax proof, when produced; absence does not erase a fitting bound. */
	[[nodiscard]] auto minimax_proof_kind() const noexcept
			-> std::optional<remez::RemezProofKind> const& {
		return storage_->proof_kind;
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
	using real_type = Real;
	static constexpr std::string_view name = "certified_remez";
	remez::RemezConfig<Real> config{};

	/** Test the fitting/parity contract without copying or evaluating input. */
	[[nodiscard]] static auto supports(
			FixedDegreeRequest<Real> const& request) noexcept -> bool {
		auto const fitting = request.fitting_set();
		auto const& domain = request.domain_map().domain();
		return request.options().parity == ParityRequirement::unrestricted &&
		       fitting.size() == 1 &&
		       fitting.front().lower_unchecked() == domain.lower_unchecked() &&
		       fitting.front().upper_unchecked() == domain.upper_unchecked();
	}

	/** Produce a complete report without requiring optimizer convergence. */
	template <typename Executor, typename Function>
		requires hpx::traits::is_two_way_executor_v<Executor> &&
		         remez::CertifyingRemezFunction<Function, Real>
	[[nodiscard]] auto construct_candidate(
			Executor const& executor,
			Function const& function,
			FixedDegreeRequest<Real> const& request) const
			-> std::expected<remez::RemezReport<Real>, Failure> {
		if (!supports(request)) {
			return std::unexpected(Failure{.code = FailureCode::unsupported_request});
		}
		auto report =
				hpx::dataflow(executor, [&] {
					return remez::remez_approximation<Real>(function, request.degree(),
					                                        request.domain_map(), config);
				}).get();
		if (!report) {
			return std::unexpected(Failure{.code = FailureCode::construction_failure,
			                               .remez_cause = report.error()});
		}
		return std::move(*report);
	}

	template <typename Executor, typename Function>
		requires hpx::traits::is_two_way_executor_v<Executor> &&
		         remez::CertifyingRemezFunction<Function, Real>
	[[nodiscard]] auto operator()(Executor const& executor,
	                              Function const& function,
	                              FixedDegreeRequest<Real> const& request) const
			-> std::expected<remez::RemezReport<Real>, Failure> {
		auto report = construct_candidate(executor, function, request);
		if (!report) {
			return std::unexpected(std::move(report.error()));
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
	if (method.empty()) {
		return std::unexpected(Failure{.code = FailureCode::invalid_request});
	}
	auto const coefficient_bytes = remez::detail::checked_size_product(
			static_cast<std::size_t>(request.degree()) + 1U, sizeof(Real));
	auto const fitting_bytes = remez::detail::checked_size_product(
			request.fitting_set().size(), sizeof(critical_point::interval_t<Real>));
	auto const fixed_bytes =
			fitting_bytes ? remez::detail::checked_size_sum(
													sizeof(detail::Storage<Real>), *fitting_bytes)
			              : std::nullopt;
	auto const bytes =
			coefficient_bytes && fixed_bytes
	        ? remez::detail::checked_size_sum(*coefficient_bytes, *fixed_bytes)
	        : std::nullopt;
	if (!bytes) {
		return std::unexpected(Failure{.code = FailureCode::resource_overflow});
	}
	return *bytes;
}

/** Point evaluation is sufficient for the common numerical boundary. */
template <typename Function, typename Real>
concept PointFunction = critical_point::interval_real<Real> &&
                        requires(Function const& function, Real point) {
													{
														std::invoke(function, point)
													} -> std::convertible_to<Real>;
												};

/**
 * A concrete constructor with a constexpr static name and an expected numerical
 * or Remez report. It receives a concrete executor and the already scaled
 * target.
 */
template <typename Algorithm,
          typename Executor,
          typename Function,
          typename Real>
concept FixedDegreeConstructor =
		PointFunction<Function, Real> &&
		requires(Algorithm const& algorithm,
		         Executor const& executor,
		         detail::ScaledTarget<Function, Real> const& target,
		         FixedDegreeRequest<Real> const& request) {
			typename std::integral_constant<std::size_t,
			                                std::string_view{Algorithm::name}.size()>;
			requires std::same_as<
									 decltype(algorithm(executor, target, request)),
									 std::expected<NumericalConstruction<Real>, Failure>> ||
									 std::same_as<
											 decltype(algorithm(executor, target, request)),
											 std::expected<remez::RemezReport<Real>, Failure>>;
		};

/** @cond INTERNAL */
namespace detail {
// Both fixed construction and search reserve the same immutable owner before
// production. Consuming a complete report never allocates a failure snapshot.
template <bool RequireConvergence,
          bool RetainCompletedFailure = false,
          typename Executor,
          typename Algorithm,
          critical_point::interval_real Real,
          typename Function,
          typename Allocator = qsp_tools::detail::SharedOwnerAllocator>
	requires FixedDegreeConstructor<Algorithm,
	                                Executor,
	                                std::remove_cvref_t<Function>,
	                                Real>
[[nodiscard]] auto construct_approximation(
		Executor executor,
		Algorithm const& algorithm,
		Function&& function,
		FixedDegreeRequest<Real> const& request,
		Allocator const& allocate = {})
		-> std::expected<ChebyshevApproximation<Real>, Failure> {
	constexpr std::string_view method{Algorithm::name};
	auto bytes = result_storage_bytes(request, method);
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
		auto storage = allocate.template operator()<detail::Storage<Real>>(
				detail::Storage<Real>{
						.request = request, .method = method, .bytes = *bytes});
		auto target = detail::ScaledTarget<std::remove_cvref_t<Function>, Real>{
				function, request.output_scale()};
		auto report = [&] {
			// Composition can preserve a complete report that the strict public
			// operator rejects. Caller-defined constructors need only operator().
			constexpr auto retain_candidate = RetainCompletedFailure && requires {
				{ algorithm.construct_candidate(executor, target, request) } ->
				    std::same_as<decltype(algorithm(executor, target, request))>;
			};
			if constexpr (RequireConvergence && !retain_candidate) {
				return algorithm(executor, target, request);
			} else {
				return algorithm.construct_candidate(executor, target, request);
			}
		}();
		if (!report) {
			return std::unexpected(std::move(report.error()));
		}
		auto coefficients = Eigen::VectorX<Real>{};
		if constexpr (std::same_as<typename decltype(report)::value_type,
		                           remez::RemezReport<Real>>) {
			if constexpr (RequireConvergence) {
				if (report->termination() != remez::RemezTermination::Certified) {
					auto failure = Failure{.code = FailureCode::nonconvergence,
					                       .termination = report->termination()};
					if constexpr (!RetainCompletedFailure)
						return std::unexpected(std::move(failure));
					else
						storage->completion_failure = std::move(failure);
				}
			}
			auto const& map = report->polynomial().domain_map();
			if (map.center() != request.domain_map().center() ||
			    map.scale() != request.domain_map().scale() ||
			    request.fitting_set().size() != 1 ||
			    request.fitting_set().front().lower_unchecked() !=
			        map.domain().lower_unchecked() ||
			    request.fitting_set().front().upper_unchecked() !=
			        map.domain().upper_unchecked()) {
				return std::unexpected(Failure{.code = FailureCode::invalid_output});
			}
			storage->error.uniform_upper_bound =
					UniformUpperBound<Real>{report->upper_bound()};
			storage->error.minimax_gap = MinimaxGap<Real>{report->gap()};
			storage->stopping =
					OptimizerStopping<Real>{report->config().absolute_tolerance(),
					                        report->config().relative_tolerance()};
			storage->termination = report->termination();
			storage->proof_kind = report->proof_kind();
			coefficients = std::move(*report).into_polynomial().into_coefficients();
		} else {
			storage->error.sampled_maximum = report->sampled_maximum;
			storage->stopping = report->optimizer_stopping;
			storage->completion_failure = std::move(report->completion_failure);
			coefficients = std::move(report->coefficients);
		}
		auto const& sampled = storage->error.sampled_maximum;
		auto const& stopping = storage->stopping;
		if ((sampled && (!std::isfinite(sampled->value) ||
		                 sampled->value < Real{} || sampled->samples == 0)) ||
		    (stopping &&
		     (!std::isfinite(stopping->absolute) || stopping->absolute < Real{} ||
		      !std::isfinite(stopping->relative) || stopping->relative < Real{})) ||
		    coefficients.size() !=
		        static_cast<Eigen::Index>(request.degree()) + 1 ||
		    !coefficients.allFinite()) {
			return std::unexpected(Failure{.code = FailureCode::invalid_output});
		}
		auto const parity = request.options().parity;
		if (parity != ParityRequirement::unrestricted &&
		    !std::ranges::all_of(
						std::views::iota(Eigen::Index{}, coefficients.size()),
						[&](auto index) {
							return ((index % 2 == 0) ==
							        (parity == ParityRequirement::even)) ||
							       coefficients[index] == Real{};
						})) {
			return std::unexpected(Failure{.code = FailureCode::invalid_output});
		}
		if constexpr (RequireConvergence && !RetainCompletedFailure) {
			if (storage->completion_failure)
				return std::unexpected(std::move(*storage->completion_failure));
		}
		storage->polynomial.emplace(std::move(coefficients), 0);
		return detail::ResultAccess::seal(std::move(storage));
	} catch (std::bad_alloc const&) {
		return std::unexpected(Failure{.code = FailureCode::allocation_failure});
	} catch (std::length_error const&) {
		return std::unexpected(Failure{.code = FailureCode::allocation_failure});
	} catch (...) {
		return std::unexpected(Failure{.code = FailureCode::construction_failure});
	}
}
}  // namespace detail
/** @endcond */

/** Construct at the requested degree without promising application accuracy. */
template <typename Executor,
          typename Algorithm,
          critical_point::interval_real Real,
          typename Function>
	requires FixedDegreeConstructor<Algorithm,
	                                Executor,
	                                std::remove_cvref_t<Function>,
	                                Real>
[[nodiscard]] auto approximate(Executor executor,
                               Algorithm const& algorithm,
                               Function&& function,
                               FixedDegreeRequest<Real> const& request)
		-> std::expected<ChebyshevApproximation<Real>, Failure> {
	return detail::construct_approximation<true>(std::move(executor), algorithm,
	                                             std::forward<Function>(function),
	                                             request);
}

}  // namespace qsp_tools::approximation
