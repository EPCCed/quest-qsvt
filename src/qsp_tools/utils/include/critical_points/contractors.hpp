#pragma once

#include "types.hpp"

#include <intervals/extended_arithmetic.hpp>

#include <cmath>
#include <concepts>
#include <expected>
#include <functional>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace qsp_tools::critical_point {

/** @brief Result classification for a pure root-preserving contractor. */
enum struct ContractorOutcome : std::uint8_t {
	Rejected,
	Contracted,
	Split,
	Unchanged,
	CertifiedUnique
};

/** @brief Algorithm that produced a contractor image. */
enum struct ContractorProvenance : std::uint8_t {
	ExtendedNewton,
	Krawczyk,
	ScalarHansenSengupta
};

/** @brief Independent certified reasons that at least one root exists. */
enum struct RootExistenceEvidence : std::uint8_t {
	EndpointSignChange,
	ExactEndpointRoot,
	ExactPointRoot,
	StrictContractorInclusion
};

/** @brief Independent certified reasons that at most one root exists. */
enum struct RootUniquenessEvidence : std::uint8_t {
	DerivativeExcludesZero,
	StrictContractorInclusion
};

/** @brief Orthogonal existence and uniqueness evidence for one branch. */
class RootEvidence {
 public:
	RootEvidence() = default;

	RootEvidence(std::optional<RootExistenceEvidence> existence,
	             std::optional<RootUniquenessEvidence> uniqueness)
			: existence_{existence}, uniqueness_{uniqueness} {}

	[[nodiscard]] auto existence() const noexcept
			-> std::optional<RootExistenceEvidence> {
		return existence_;
	}

	[[nodiscard]] auto uniqueness() const noexcept
			-> std::optional<RootUniquenessEvidence> {
		return uniqueness_;
	}

 private:
	std::optional<RootExistenceEvidence> existence_;
	std::optional<RootUniquenessEvidence> uniqueness_;
};

/** @brief Immutable normalized image and evidence returned by a contractor. */
template <interval_real T>
class ContractorResult {
 public:
	ContractorResult(qi::interval_union<T> images,
	                 ContractorOutcome outcome,
	                 ContractorProvenance contractor,
	                 RootEvidence evidence)
			: images_{std::move(images)},
				outcome_{outcome},
				contractor_{contractor},
				evidence_{std::move(evidence)} {}

	[[nodiscard]] auto images() const noexcept -> qi::interval_union<T> const& {
		return images_;
	}

	[[nodiscard]] auto outcome() const noexcept -> ContractorOutcome {
		return outcome_;
	}

	[[nodiscard]] auto contractor() const noexcept -> ContractorProvenance {
		return contractor_;
	}

	[[nodiscard]] auto evidence() const noexcept -> RootEvidence const& {
		return evidence_;
	}

 private:
	qi::interval_union<T> images_;
	ContractorOutcome outcome_;
	ContractorProvenance contractor_;
	RootEvidence evidence_;
};

template <interval_real T>
using ContractorEvaluation = std::expected<interval_t<T>, CriticalPointError>;

/**
 * @brief Fallible interval enclosure callback accepted by scalar contractors.
 *
 * @pre Function values enclose one scalar function on every input interval.
 * Function and derivative callbacks supplied to a contractor must enclose the
 * same continuously differentiable function and its derivative, respectively.
 * This semantic relationship cannot be expressed by the C++ concept; violating
 * it invalidates contractor evidence.
 */
template <typename Function, typename T>
concept fallible_interval_function =
		interval_real<T> &&
		requires(Function const& function, interval_t<T> const& value) {
			{ std::invoke(function, value) } -> std::same_as<ContractorEvaluation<T>>;
		};

/**
 * @brief Common call surface for pure scalar root contractors.
 *
 * Models of this call surface provide certified evidence only when their
 * enclosed function/derivative callbacks satisfy the mathematical precondition
 * documented by @ref fallible_interval_function.
 */
template <typename Contractor, typename T>
concept ScalarRootContractor =
		interval_real<T> && requires(Contractor const& contractor,
                                 interval_t<T> const& parent,
                                 T center) {
			{
				std::invoke(contractor, parent, center)
			} -> std::same_as<std::expected<ContractorResult<T>, CriticalPointError>>;
		};

namespace contractor_detail {

template <interval_real T>
using result_type = std::expected<ContractorResult<T>, CriticalPointError>;

template <interval_real T, typename Function>
	requires fallible_interval_function<Function, T>
[[nodiscard]] auto checked_evaluate(Function const& function,
                                    interval_t<T> const& value)
		-> ContractorEvaluation<T> {
	return std::invoke(function, value).and_then([](auto image) {
		if (image.is_empty() || !std::isfinite(image.lower_unchecked()) ||
		    !std::isfinite(image.upper_unchecked())) {
			return ContractorEvaluation<T>{
					std::unexpected(CriticalPointError::CallbackFailure)};
		}
		return ContractorEvaluation<T>{image};
	});
}

template <interval_real T>
[[nodiscard]] constexpr auto exact_zero(interval_t<T> const& image) -> bool {
	return !image.is_empty() && image.lower_unchecked() == T{} &&
	       image.upper_unchecked() == T{};
}

template <interval_real T>
[[nodiscard]] constexpr auto strict_negative(interval_t<T> const& image)
		-> bool {
	return image.upper_unchecked() < T{};
}

template <interval_real T>
[[nodiscard]] constexpr auto strict_positive(interval_t<T> const& image)
		-> bool {
	return T{} < image.lower_unchecked();
}

template <interval_real T, typename Function>
	requires fallible_interval_function<Function, T>
[[nodiscard]] auto initial_evidence(Function const& function,
                                    interval_t<T> const& parent,
                                    T center,
                                    interval_t<T> const& center_image,
                                    interval_t<T> const& derivative_image)
		-> std::expected<RootEvidence, CriticalPointError> {
	auto const left_point = interval_t<T>::point(parent.lower_unchecked());
	auto const right_point = interval_t<T>::point(parent.upper_unchecked());
	return checked_evaluate<T>(function, left_point)
	    .and_then([&](auto const& left_image) {
				return checked_evaluate<T>(function, right_point)
		        .transform([&](auto const& right_image) {
							auto existence = std::optional<RootExistenceEvidence>{};
							if (exact_zero(left_image) || exact_zero(right_image)) {
								existence = RootExistenceEvidence::ExactEndpointRoot;
							} else if (exact_zero(center_image)) {
								existence = center == parent.lower_unchecked() ||
				                            center == parent.upper_unchecked()
				                        ? RootExistenceEvidence::ExactEndpointRoot
				                        : RootExistenceEvidence::ExactPointRoot;
							} else if ((strict_negative(left_image) &&
			                    strict_positive(right_image)) ||
			                   (strict_positive(left_image) &&
			                    strict_negative(right_image))) {
								existence = RootExistenceEvidence::EndpointSignChange;
							}

							auto uniqueness = std::optional<RootUniquenessEvidence>{};
							if (!qi::zero_in(derivative_image)) {
								uniqueness = RootUniquenessEvidence::DerivativeExcludesZero;
							}
							return RootEvidence{existence, uniqueness};
						});
			});
}

template <interval_real T>
[[nodiscard]] auto unchanged(interval_t<T> const& parent,
                             ContractorProvenance provenance,
                             RootEvidence evidence = {}) -> result_type<T> {
	return ContractorResult<T>{
			{parent}, ContractorOutcome::Unchanged, provenance, std::move(evidence)};
}

template <interval_real T>
[[nodiscard]] auto rejected(ContractorProvenance provenance) -> result_type<T> {
	return ContractorResult<T>{{}, ContractorOutcome::Rejected, provenance, {}};
}

template <interval_real T>
[[nodiscard]] auto strictly_inside(qi::interval_union<T> const& image,
                                   interval_t<T> const& parent) -> bool {
	if (image.size() != 1) {
		return false;
	}
	auto const& component = *image.begin();
	return parent.lower_unchecked() < component.lower_unchecked() &&
	       component.upper_unchecked() < parent.upper_unchecked();
}

template <interval_real T>
[[nodiscard]] auto finalize(interval_t<T> const& parent,
                            qi::interval_union<T> const& raw_image,
                            qi::interval_union<T> images,
                            ContractorProvenance provenance,
                            RootEvidence evidence,
                            bool strict_inclusion_allowed = true)
		-> result_type<T> {
	if (images.empty()) {
		if (evidence.existence()) {
			return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
		}
		return rejected<T>(provenance);
	}

	auto const strict_inclusion =
			strict_inclusion_allowed && strictly_inside(raw_image, parent);
	auto existence = evidence.existence();
	auto uniqueness = evidence.uniqueness();
	if (strict_inclusion) {
		if (!existence) {
			existence = RootExistenceEvidence::StrictContractorInclusion;
		}
		uniqueness = RootUniquenessEvidence::StrictContractorInclusion;
	}

	auto outcome = ContractorOutcome::Contracted;
	if (existence && uniqueness) {
		outcome = ContractorOutcome::CertifiedUnique;
	} else if (images.size() > 1) {
		outcome = ContractorOutcome::Split;
	} else if (qi::same_interval(*images.begin(), parent)) {
		outcome = ContractorOutcome::Unchanged;
	}
	return ContractorResult<T>{std::move(images), outcome, provenance,
	                           RootEvidence{existence, uniqueness}};
}

template <interval_real T>
[[nodiscard]] auto valid_domain(interval_t<T> const& parent, T center) -> bool {
	return std::isfinite(parent.lower_unchecked()) &&
	       std::isfinite(parent.upper_unchecked()) && std::isfinite(center) &&
	       parent.contains(center);
}

template <interval_real T>
[[nodiscard]] auto usable_preconditioner(T value) -> bool {
	// This deliberately conservative absolute guard turns representationally
	// near-zero scalar inverses into no-progress rather than arithmetic claims.
	return std::isfinite(value) &&
	       std::abs(value) > std::sqrt(std::numeric_limits<T>::epsilon());
}

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<Function, T> &&
           fallible_interval_function<Derivative, T>
[[nodiscard]] auto extended_newton_image(interval_t<T> const& parent,
                                         T center,
                                         Function const& function,
                                         Derivative const& derivative,
                                         ContractorProvenance provenance)
		-> result_type<T> {
	if (parent.is_empty()) {
		return rejected<T>(provenance);
	}
	if (!valid_domain(parent, center)) {
		return std::unexpected(CriticalPointError::InvalidDomain);
	}

	auto rounding = qi::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(CriticalPointError::DirectedRoundingFailure);
	}

	return checked_evaluate<T>(function, parent)
	    .and_then([&](auto const& parent_image) -> result_type<T> {
				if (!qi::zero_in(parent_image)) {
					return rejected<T>(provenance);
				}
				auto const center_interval = interval_t<T>::point(center);
				return checked_evaluate<T>(function, center_interval)
		        .and_then([&](auto const& center_image) -> result_type<T> {
							return checked_evaluate<T>(derivative, parent)
			            .and_then([&](auto const& derivative_image)
			                          -> result_type<T> {
										return initial_evidence<T>(function, parent, center,
				                                       center_image, derivative_image)
				                .and_then([&](auto evidence) -> result_type<T> {
													auto const quotient = qi::extended_divide(
															center_image, derivative_image);
													if (quotient.has_evidence(
																	qi::ExtendedDomainEvidence::
																			IndeterminateZeroOverZero) ||
					                    quotient.values().empty()) {
														return unchanged<T>(parent, provenance,
						                                    std::move(evidence));
													}

													auto raw_components = std::vector<interval_t<T>>{};
													raw_components.reserve(quotient.values().size());
													for (auto const& component : quotient.values()) {
														raw_components.push_back(center_interval -
						                                         component);
													}
													auto const raw_image =
															qi::interval_union<T>{std::move(raw_components)};
													return finalize<T>(parent, raw_image,
					                                   raw_image.intersection(parent),
					                                   provenance, std::move(evidence));
												});
									});
						});
			});
}

}  // namespace contractor_detail

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<Function, T> &&
           fallible_interval_function<Derivative, T>
class ExtendedNewtonContractor {
 public:
	ExtendedNewtonContractor(Function function, Derivative derivative)
			: function_{std::move(function)}, derivative_{std::move(derivative)} {}

	[[nodiscard]] auto operator()(interval_t<T> const& parent, T center) const
			-> contractor_detail::result_type<T> {
		return contractor_detail::extended_newton_image<T>(
				parent, center, function_, derivative_,
				ContractorProvenance::ExtendedNewton);
	}

 private:
	Function function_;
	Derivative derivative_;
};

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<Function, T> &&
           fallible_interval_function<Derivative, T>
class ScalarHansenSenguptaContractor {
 public:
	ScalarHansenSenguptaContractor(Function function, Derivative derivative)
			: function_{std::move(function)}, derivative_{std::move(derivative)} {}

	[[nodiscard]] auto operator()(interval_t<T> const& parent, T center) const
			-> contractor_detail::result_type<T> {
		return contractor_detail::extended_newton_image<T>(
				parent, center, function_, derivative_,
				ContractorProvenance::ScalarHansenSengupta);
	}

 private:
	Function function_;
	Derivative derivative_;
};

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<Function, T> &&
           fallible_interval_function<Derivative, T>
class KrawczykContractor {
 public:
	KrawczykContractor(Function function, Derivative derivative, T preconditioner)
			: function_{std::move(function)},
				derivative_{std::move(derivative)},
				preconditioner_{preconditioner} {}

	[[nodiscard]] auto operator()(interval_t<T> const& parent, T center) const
			-> contractor_detail::result_type<T> {
		using namespace contractor_detail;
		constexpr auto provenance = ContractorProvenance::Krawczyk;
		if (parent.is_empty()) {
			return rejected<T>(provenance);
		}
		if (!valid_domain(parent, center)) {
			return std::unexpected(CriticalPointError::InvalidDomain);
		}
		if (!usable_preconditioner(preconditioner_)) {
			return unchanged<T>(parent, provenance);
		}

		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(CriticalPointError::DirectedRoundingFailure);
		}

		return checked_evaluate<T>(function_, parent)
		    .and_then([&](auto const& parent_image) -> result_type<T> {
					if (!qi::zero_in(parent_image)) {
						return rejected<T>(provenance);
					}
					auto const center_interval = interval_t<T>::point(center);
					return checked_evaluate<T>(function_, center_interval)
			        .and_then([&](auto const& center_image) -> result_type<T> {
								return checked_evaluate<T>(derivative_, parent)
				            .and_then([&](auto const& derivative_image)
				                          -> result_type<T> {
											return initial_evidence<T>(function_, parent, center,
					                                       center_image, derivative_image)
					                .and_then([&](auto evidence) -> result_type<T> {
														auto const raw_image =
																center_interval -
																preconditioner_ * center_image +
																(interval_t<T>::point(T{1}) -
						                     preconditioner_ * derivative_image) *
																		(parent - center_interval);
														if (raw_image.is_empty()) {
															return std::unexpected(
																	CriticalPointError::
																			IntervalArithmeticFailure);
														}
														auto const raw_union =
																qi::interval_union<T>{raw_image};
														return finalize<T>(parent, raw_union,
						                                   raw_union.intersection(parent),
						                                   provenance, std::move(evidence));
													});
										});
							});
				});
	}

 private:
	Function function_;
	Derivative derivative_;
	T preconditioner_;
};

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<std::decay_t<Function>, T> &&
           fallible_interval_function<std::decay_t<Derivative>, T>
[[nodiscard]] auto make_extended_newton_contractor(Function&& function,
                                                   Derivative&& derivative) {
	return ExtendedNewtonContractor<T, std::decay_t<Function>,
	                                std::decay_t<Derivative>>{
			std::forward<Function>(function), std::forward<Derivative>(derivative)};
}

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<std::decay_t<Function>, T> &&
           fallible_interval_function<std::decay_t<Derivative>, T>
[[nodiscard]] auto make_scalar_hansen_sengupta_contractor(
		Function&& function,
		Derivative&& derivative) {
	return ScalarHansenSenguptaContractor<T, std::decay_t<Function>,
	                                      std::decay_t<Derivative>>{
			std::forward<Function>(function), std::forward<Derivative>(derivative)};
}

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<std::decay_t<Function>, T> &&
           fallible_interval_function<std::decay_t<Derivative>, T>
[[nodiscard]] auto make_krawczyk_contractor(Function&& function,
                                            Derivative&& derivative,
                                            T preconditioner) {
	return KrawczykContractor<T, std::decay_t<Function>,
	                          std::decay_t<Derivative>>{
			std::forward<Function>(function), std::forward<Derivative>(derivative),
			preconditioner};
}

}  // namespace qsp_tools::critical_point
