#pragma once

#include "types.hpp"

#include <intervals/extended_arithmetic.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <expected>
#include <functional>
#include <limits>
#include <optional>
#include <ranges>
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
	ScalarHansenSengupta,
	VectorHansenSengupta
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

template <interval_real T>
using ContractorEvaluation = std::expected<interval_t<T>, CriticalPointError>;

template <interval_real T, std::size_t Dimension>
	requires(Dimension > 0)
using IntervalBox = std::array<interval_t<T>, Dimension>;

template <interval_real T, std::size_t Dimension>
	requires(Dimension > 0)
using PointVector = std::array<T, Dimension>;

template <interval_real T, std::size_t Dimension>
	requires(Dimension > 0)
using IntervalMatrix =
		std::array<std::array<interval_t<T>, Dimension>, Dimension>;

template <interval_real T, std::size_t Dimension>
	requires(Dimension > 0)
using PointMatrix = std::array<std::array<T, Dimension>, Dimension>;

template <interval_real T, std::size_t Dimension>
	requires(Dimension > 0)
using VectorContractorEvaluation =
		std::expected<IntervalBox<T, Dimension>, CriticalPointError>;

template <interval_real T, std::size_t Dimension>
	requires(Dimension > 0)
using JacobianContractorEvaluation =
		std::expected<IntervalMatrix<T, Dimension>, CriticalPointError>;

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

template <typename Function, typename T, std::size_t Dimension>
concept fallible_interval_vector_function =
		interval_real<T> && Dimension > 0 &&
		requires(Function const& function, IntervalBox<T, Dimension> const& value) {
			{
				std::invoke(function, value)
			} -> std::same_as<VectorContractorEvaluation<T, Dimension>>;
		};

template <typename Jacobian, typename T, std::size_t Dimension>
concept fallible_interval_jacobian =
		interval_real<T> && Dimension > 0 &&
		requires(Jacobian const& jacobian, IntervalBox<T, Dimension> const& value) {
			{
				std::invoke(jacobian, value)
			} -> std::same_as<JacobianContractorEvaluation<T, Dimension>>;
		};

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<Function, T> &&
	         fallible_interval_function<Derivative, T>
class ExtendedNewtonContractor;

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<Function, T> &&
	         fallible_interval_function<Derivative, T>
class ScalarHansenSenguptaContractor;

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<Function, T> &&
	         fallible_interval_function<Derivative, T>
class KrawczykContractor;

template <interval_real T,
          std::size_t Dimension,
          typename Function,
          typename Jacobian>
	requires(Dimension > 0) &&
	        fallible_interval_vector_function<Function, T, Dimension> &&
	        fallible_interval_jacobian<Jacobian, T, Dimension>
class VectorHansenSenguptaContractor;

class RootEvidence;

template <interval_real T>
class ContractorResult;

template <interval_real T, std::size_t Dimension>
	requires(Dimension > 0)
class VectorContractorResult;

namespace contractor_detail {
[[nodiscard]] auto make_root_evidence(
		std::optional<RootExistenceEvidence> existence,
		std::optional<RootUniquenessEvidence> uniqueness) -> RootEvidence;

template <interval_real T>
[[nodiscard]] auto make_contractor_result(qi::interval_union<T> images,
                                          ContractorOutcome outcome,
                                          ContractorProvenance contractor,
                                          RootEvidence evidence)
		-> ContractorResult<T>;

template <interval_real T, std::size_t Dimension>
	requires(Dimension > 0)
[[nodiscard]] auto make_vector_contractor_result(
		std::vector<IntervalBox<T, Dimension>> images,
		ContractorOutcome outcome,
		ContractorProvenance contractor,
		RootEvidence evidence) -> VectorContractorResult<T, Dimension>;
}  // namespace contractor_detail

namespace root_isolation_detail {
class RootIsolationFactory;
}  // namespace root_isolation_detail

/** @brief Orthogonal existence and uniqueness evidence for one branch. */
class RootEvidence {
 public:
	RootEvidence() = default;
	RootEvidence(RootEvidence const&) = default;
	RootEvidence(RootEvidence&&) noexcept = default;
	auto operator=(RootEvidence const&) -> RootEvidence& = default;
	auto operator=(RootEvidence&&) noexcept -> RootEvidence& = default;

	[[nodiscard]] auto existence() const noexcept
			-> std::optional<RootExistenceEvidence> {
		return existence_;
	}

	[[nodiscard]] auto uniqueness() const noexcept
			-> std::optional<RootUniquenessEvidence> {
		return uniqueness_;
	}

 private:
	/** @cond INTERNAL */
	friend auto contractor_detail::make_root_evidence(
			std::optional<RootExistenceEvidence>,
			std::optional<RootUniquenessEvidence>) -> RootEvidence;
	friend class root_isolation_detail::RootIsolationFactory;
	/** @endcond */

	RootEvidence(std::optional<RootExistenceEvidence> existence,
	             std::optional<RootUniquenessEvidence> uniqueness)
			: existence_{existence}, uniqueness_{uniqueness} {}
	std::optional<RootExistenceEvidence> existence_;
	std::optional<RootUniquenessEvidence> uniqueness_;
};

/** @brief Immutable normalized image and evidence returned by a contractor. */
template <interval_real T>
class ContractorResult {
 public:
	using domain_type = interval_t<T>;
	using center_type = T;
	using image_collection_type = qi::interval_union<T>;

	ContractorResult(ContractorResult const&) = default;
	ContractorResult(ContractorResult&&) noexcept = default;
	auto operator=(ContractorResult const&) -> ContractorResult& = default;
	auto operator=(ContractorResult&&) noexcept -> ContractorResult& = default;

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
	/** @cond INTERNAL */
	template <interval_real U>
	friend auto contractor_detail::make_contractor_result(qi::interval_union<U>,
	                                                      ContractorOutcome,
	                                                      ContractorProvenance,
	                                                      RootEvidence)
			-> ContractorResult<U>;
	/** @endcond */

	ContractorResult(qi::interval_union<T> images,
	                 ContractorOutcome outcome,
	                 ContractorProvenance contractor,
	                 RootEvidence evidence)
			: images_{std::move(images)},
				outcome_{outcome},
				contractor_{contractor},
				evidence_{std::move(evidence)} {}
	qi::interval_union<T> images_;
	ContractorOutcome outcome_;
	ContractorProvenance contractor_;
	RootEvidence evidence_;
};

/** @brief Immutable result of one fixed-dimension vector contractor pass. */
template <interval_real T, std::size_t Dimension>
	requires(Dimension > 0)
class VectorContractorResult {
 public:
	using domain_type = IntervalBox<T, Dimension>;
	using center_type = PointVector<T, Dimension>;
	using image_collection_type = std::vector<domain_type>;

	VectorContractorResult(VectorContractorResult const&) = default;
	VectorContractorResult(VectorContractorResult&&) noexcept = default;
	auto operator=(VectorContractorResult const&)
			-> VectorContractorResult& = default;
	auto operator=(VectorContractorResult&&) noexcept
			-> VectorContractorResult& = default;

	[[nodiscard]] auto images() const noexcept -> image_collection_type const& {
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
	/** @cond INTERNAL */
	template <interval_real U, std::size_t OtherDimension>
		requires(OtherDimension > 0)
	friend auto contractor_detail::make_vector_contractor_result(
			std::vector<IntervalBox<U, OtherDimension>>,
			ContractorOutcome,
			ContractorProvenance,
			RootEvidence) -> VectorContractorResult<U, OtherDimension>;
	/** @endcond */

	VectorContractorResult(image_collection_type images,
	                       ContractorOutcome outcome,
	                       ContractorProvenance contractor,
	                       RootEvidence evidence)
			: images_{std::move(images)},
				outcome_{outcome},
				contractor_{contractor},
				evidence_{std::move(evidence)} {}

	image_collection_type images_;
	ContractorOutcome outcome_;
	ContractorProvenance contractor_;
	RootEvidence evidence_;
};

namespace contractor_detail {

[[nodiscard]] inline auto make_root_evidence(
		std::optional<RootExistenceEvidence> existence,
		std::optional<RootUniquenessEvidence> uniqueness) -> RootEvidence {
	return RootEvidence{existence, uniqueness};
}

template <interval_real T>
[[nodiscard]] auto make_contractor_result(qi::interval_union<T> images,
                                          ContractorOutcome outcome,
                                          ContractorProvenance contractor,
                                          RootEvidence evidence)
		-> ContractorResult<T> {
	return ContractorResult<T>{std::move(images), outcome, contractor,
	                           std::move(evidence)};
}

template <interval_real T, std::size_t Dimension>
	requires(Dimension > 0)
[[nodiscard]] auto make_vector_contractor_result(
		std::vector<IntervalBox<T, Dimension>> images,
		ContractorOutcome outcome,
		ContractorProvenance contractor,
		RootEvidence evidence) -> VectorContractorResult<T, Dimension> {
	return VectorContractorResult<T, Dimension>{std::move(images), outcome,
	                                            contractor, std::move(evidence)};
}

}  // namespace contractor_detail

/** @brief Dimension-neutral evidence-bearing contractor result protocol. */
template <typename Result>
concept RootContractorResult = requires(Result const& result) {
	typename Result::domain_type;
	typename Result::center_type;
	typename Result::image_collection_type;
	{
		result.images()
	} -> std::same_as<typename Result::image_collection_type const&>;
	{ result.outcome() } -> std::same_as<ContractorOutcome>;
	{ result.contractor() } -> std::same_as<ContractorProvenance>;
	{ result.evidence() } -> std::same_as<RootEvidence const&>;
};

/** @brief Dimension-neutral pure contractor call protocol. */
template <typename Contractor>
concept RootContractor =
		requires(Contractor const& contractor,
		         typename Contractor::domain_type const& parent,
		         typename Contractor::center_type const& center) {
			typename Contractor::result_type;
			requires RootContractorResult<typename Contractor::result_type>;
			{
				std::invoke(contractor, parent, center)
			} -> std::same_as<
					std::expected<typename Contractor::result_type, CriticalPointError>>;
		};

/**
 * @brief Common call surface for pure scalar root contractors.
 *
 * Models of this call surface provide certified evidence only when their
 * enclosed function/derivative callbacks satisfy the mathematical precondition
 * documented by the `fallible_interval_function` concept.
 */
template <typename Contractor, typename T>
concept ScalarRootContractor =
		interval_real<T> && RootContractor<Contractor> &&
		std::same_as<typename Contractor::domain_type, interval_t<T>> &&
		std::same_as<typename Contractor::center_type, T> &&
		std::same_as<typename Contractor::result_type, ContractorResult<T>>;

template <typename Contractor, typename T, std::size_t Dimension>
concept VectorRootContractor =
		interval_real<T> && Dimension > 0 && RootContractor<Contractor>&& requires {
			requires std::same_as<typename Contractor::domain_type,
			                      IntervalBox<T, Dimension>>;
			requires std::same_as<typename Contractor::center_type,
			                      PointVector<T, Dimension>>;
			requires std::same_as<typename Contractor::result_type,
			                      VectorContractorResult<T, Dimension>>;
		};

namespace contractor_detail {

template <interval_real T>
using result_type = std::expected<ContractorResult<T>, CriticalPointError>;

inline constexpr auto checked_evaluate =
		[]<interval_real T, typename Function>(
				Function const& function,
				interval_t<T> const& value) -> ContractorEvaluation<T>
	requires fallible_interval_function<Function, T>
{
	return std::invoke(function, value).and_then([](auto image) {
		if (image.is_empty() || !std::isfinite(image.lower_unchecked()) ||
		    !std::isfinite(image.upper_unchecked())) {
			return ContractorEvaluation<T>{
					std::unexpected(CriticalPointError::CallbackFailure)};
		}
		return ContractorEvaluation<T>{image};
	});
};

inline constexpr auto exact_zero_image =
		[]<interval_real T>(interval_t<T> const& image) {
			return !image.is_empty() && image.lower_unchecked() == T{} &&
			       image.upper_unchecked() == T{};
		};

inline constexpr auto strict_negative_image =
		[]<interval_real T>(interval_t<T> const& image) {
			return image.upper_unchecked() < T{};
		};

inline constexpr auto strict_positive_image =
		[]<interval_real T>(interval_t<T> const& image) {
			return T{} < image.lower_unchecked();
		};

inline constexpr auto strictly_inside_image =
		[]<interval_real T>(qi::interval_union<T> const& image,
		                    interval_t<T> const& parent) {
			if (image.size() != 1) {
				return false;
			}
			auto const& component = *image.begin();
			return parent.lower_unchecked() < component.lower_unchecked() &&
			       component.upper_unchecked() < parent.upper_unchecked();
		};

inline constexpr auto valid_domain =
		[]<interval_real T>(interval_t<T> const& parent, T center) {
			return std::isfinite(parent.lower_unchecked()) &&
			       std::isfinite(parent.upper_unchecked()) && std::isfinite(center) &&
			       parent.contains(center);
		};

inline constexpr auto usable_preconditioner = []<interval_real T>(T value) {
	// This deliberately conservative absolute guard turns
	// representationally near-zero scalar inverses into no-progress rather
	// than arithmetic claims.
	return std::isfinite(value) &&
	       std::abs(value) > std::sqrt(std::numeric_limits<T>::epsilon());
};

inline constexpr auto make_evidence =
		[](std::optional<RootExistenceEvidence> existence,
		   std::optional<RootUniquenessEvidence> uniqueness) -> RootEvidence {
	return make_root_evidence(existence, uniqueness);
};

inline constexpr auto make_result =
		[]<interval_real T>(qi::interval_union<T> images,
		                    ContractorOutcome outcome,
		                    ContractorProvenance provenance,
		                    RootEvidence evidence) -> result_type<T> {
	return make_contractor_result<T>(std::move(images), outcome, provenance,
	                                 std::move(evidence));
};

inline constexpr auto initial_evidence =
		[]<interval_real T, typename Function>(
				Function const& function,
				interval_t<T> const& parent,
				T center,
				interval_t<T> const& center_image,
				interval_t<T> const& derivative_image)
		-> std::expected<RootEvidence, CriticalPointError>
	requires fallible_interval_function<Function, T>
{
	auto const left_point = interval_t<T>::point(parent.lower_unchecked());
	auto const right_point = interval_t<T>::point(parent.upper_unchecked());
	return checked_evaluate(function, left_point)
	    .and_then([&](auto const& left_image) {
				return checked_evaluate(function, right_point)
				    .transform([&](auto const& right_image) {
							auto existence = std::optional<RootExistenceEvidence>{};
							if (exact_zero_image(left_image) ||
							    exact_zero_image(right_image)) {
								existence = RootExistenceEvidence::ExactEndpointRoot;
							} else if (exact_zero_image(center_image)) {
								existence = center == parent.lower_unchecked() ||
								                    center == parent.upper_unchecked()
								                ? RootExistenceEvidence::ExactEndpointRoot
								                : RootExistenceEvidence::ExactPointRoot;
							} else if ((strict_negative_image(left_image) &&
							            strict_positive_image(right_image)) ||
							           (strict_positive_image(left_image) &&
							            strict_negative_image(right_image))) {
								existence = RootExistenceEvidence::EndpointSignChange;
							}

							auto uniqueness = std::optional<RootUniquenessEvidence>{};
							if (!qi::zero_in(derivative_image)) {
								uniqueness = RootUniquenessEvidence::DerivativeExcludesZero;
							}
							return make_evidence(existence, uniqueness);
						});
			});
};

inline constexpr auto unchanged =
		[]<interval_real T>(interval_t<T> const& parent,
		                    ContractorProvenance provenance,
		                    RootEvidence evidence = {}) -> result_type<T> {
	return make_result(qi::interval_union<T>{parent},
	                   ContractorOutcome::Unchanged, provenance,
	                   std::move(evidence));
};

inline constexpr auto rejected =
		[]<interval_real T>(ContractorProvenance provenance) -> result_type<T> {
	return make_result(qi::interval_union<T>{}, ContractorOutcome::Rejected,
	                   provenance, RootEvidence{});
};

inline constexpr auto finalize = []<interval_real T>(
																		 interval_t<T> const& parent,
																		 qi::interval_union<T> const& raw_image,
																		 qi::interval_union<T> images,
																		 ContractorProvenance provenance,
																		 RootEvidence evidence,
																		 bool strict_inclusion_allowed =
																				 true) -> result_type<T> {
	if (images.empty()) {
		if (evidence.existence()) {
			return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
		}
		return rejected.template operator()<T>(provenance);
	}

	auto const strict_inclusion =
			strict_inclusion_allowed && strictly_inside_image(raw_image, parent);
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
	return make_result(std::move(images), outcome, provenance,
	                   make_evidence(existence, uniqueness));
};

inline constexpr auto extended_newton_image =
		[]<interval_real T, typename Function, typename Derivative>(
				interval_t<T> const& parent,
				T center,
				Function const& function,
				Derivative const& derivative,
				ContractorProvenance provenance) -> result_type<T>
	requires fallible_interval_function<Function, T> &&
	         fallible_interval_function<Derivative, T>
{
	if (parent.is_empty()) {
		return rejected.template operator()<T>(provenance);
	}
	if (!valid_domain(parent, center)) {
		return std::unexpected(CriticalPointError::InvalidDomain);
	}

	auto rounding = qi::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(CriticalPointError::DirectedRoundingFailure);
	}

	return checked_evaluate(function, parent)
	    .and_then([&](auto const& parent_image) -> result_type<T> {
				if (!qi::zero_in(parent_image)) {
					return rejected.template operator()<T>(provenance);
				}
				auto const center_interval = interval_t<T>::point(center);
				return checked_evaluate(function, center_interval)
				    .and_then([&](auto const& center_image) -> result_type<T> {
							return checked_evaluate(derivative, parent)
							    .and_then(
											[&](auto const& derivative_image) -> result_type<T> {
												return initial_evidence(function, parent, center,
												                        center_image, derivative_image)
												    .and_then([&](auto evidence) -> result_type<T> {
															auto const quotient = qi::extended_divide(
																	center_image, derivative_image);
															if (quotient.has_evidence(
																			qi::ExtendedDomainEvidence::
																					IndeterminateZeroOverZero) ||
															    quotient.values().empty()) {
																return unchanged(parent, provenance,
																                 std::move(evidence));
															}

															auto raw_components =
																	std::vector<interval_t<T>>{};
															raw_components.reserve(quotient.values().size());
															for (auto const& component : quotient.values()) {
																raw_components.push_back(center_interval -
																                         component);
															}
															auto const raw_image = qi::interval_union<T>{
																	std::move(raw_components)};
															return finalize(parent, raw_image,
															                raw_image.intersection(parent),
															                provenance, std::move(evidence));
														});
											});
						});
			});
};

inline constexpr auto krawczyk_image =
		[]<interval_real T, typename Function, typename Derivative>(
				interval_t<T> const& parent,
				T center,
				Function const& function,
				Derivative const& derivative,
				T preconditioner) -> result_type<T>
	requires fallible_interval_function<Function, T> &&
	         fallible_interval_function<Derivative, T>
{
	constexpr auto provenance = ContractorProvenance::Krawczyk;
	if (parent.is_empty()) {
		return rejected.template operator()<T>(provenance);
	}
	if (!valid_domain(parent, center)) {
		return std::unexpected(CriticalPointError::InvalidDomain);
	}
	if (!usable_preconditioner(preconditioner)) {
		return unchanged(parent, provenance);
	}

	auto rounding = qi::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(CriticalPointError::DirectedRoundingFailure);
	}

	return checked_evaluate(function, parent)
	    .and_then([&](auto const& parent_image) -> result_type<T> {
				if (!qi::zero_in(parent_image)) {
					return rejected.template operator()<T>(provenance);
				}
				auto const center_interval = interval_t<T>::point(center);
				return checked_evaluate(function, center_interval)
				    .and_then([&](auto const& center_image) -> result_type<T> {
							return checked_evaluate(derivative, parent)
							    .and_then([&](auto const& derivative_image)
							                  -> result_type<T> {
										return initial_evidence(function, parent, center,
										                        center_image, derivative_image)
										    .and_then([&](auto evidence) -> result_type<T> {
													auto const raw_image =
															center_interval - preconditioner * center_image +
															(interval_t<T>::point(T{1}) -
															 preconditioner * derivative_image) *
																	(parent - center_interval);
													if (raw_image.is_empty()) {
														return std::unexpected(
																CriticalPointError::IntervalArithmeticFailure);
													}
													auto const raw_union =
															qi::interval_union<T>{raw_image};
													return finalize(parent, raw_union,
													                raw_union.intersection(parent),
													                provenance, std::move(evidence));
												});
									});
						});
			});
};

template <interval_real T, std::size_t Dimension>
[[nodiscard]] auto vector_result(std::vector<IntervalBox<T, Dimension>> images,
                                 ContractorOutcome outcome,
                                 RootEvidence evidence = {})
		-> std::expected<VectorContractorResult<T, Dimension>, CriticalPointError> {
	return make_vector_contractor_result<T, Dimension>(
			std::move(images), outcome, ContractorProvenance::VectorHansenSengupta,
			std::move(evidence));
}

template <interval_real T, std::size_t Dimension>
[[nodiscard]] auto same_box(IntervalBox<T, Dimension> const& left,
                            IntervalBox<T, Dimension> const& right) -> bool {
	return std::ranges::equal(left, right, [](auto const& lhs, auto const& rhs) {
		return qi::same_interval(lhs, rhs);
	});
}

template <interval_real T, std::size_t Dimension>
[[nodiscard]] auto box_less(IntervalBox<T, Dimension> const& left,
                            IntervalBox<T, Dimension> const& right) -> bool {
	for (auto index = std::size_t{}; index < Dimension; ++index) {
		if (left[index].lower_unchecked() != right[index].lower_unchecked()) {
			return left[index].lower_unchecked() < right[index].lower_unchecked();
		}
		if (left[index].upper_unchecked() != right[index].upper_unchecked()) {
			return left[index].upper_unchecked() < right[index].upper_unchecked();
		}
	}
	return false;
}

template <interval_real T, std::size_t Dimension>
[[nodiscard]] auto valid_box(IntervalBox<T, Dimension> const& box) -> bool {
	return std::ranges::all_of(box, [](auto const& component) {
		return !component.is_empty() &&
		       std::isfinite(component.lower_unchecked()) &&
		       std::isfinite(component.upper_unchecked());
	});
}

template <interval_real T, std::size_t Dimension>
[[nodiscard]] auto valid_matrix(IntervalMatrix<T, Dimension> const& matrix)
		-> bool {
	return std::ranges::all_of(matrix, [](auto const& row) {
		return std::ranges::all_of(row, [](auto const& component) {
			return !component.is_empty() &&
			       std::isfinite(component.lower_unchecked()) &&
			       std::isfinite(component.upper_unchecked());
		});
	});
}

template <interval_real T, std::size_t Dimension>
[[nodiscard]] auto finite_point_matrix(PointMatrix<T, Dimension> const& matrix)
		-> bool {
	return std::ranges::all_of(matrix, [](auto const& row) {
		return std::ranges::all_of(
				row, [](auto const value) { return std::isfinite(value); });
	});
}

template <interval_real T, std::size_t Dimension>
[[nodiscard]] auto certified_nonsingular(
		PointMatrix<T, Dimension> const& matrix) -> bool {
	auto work = IntervalMatrix<T, Dimension>{};
	for (auto row = std::size_t{}; row < Dimension; ++row) {
		for (auto column = std::size_t{}; column < Dimension; ++column) {
			work[row][column] = interval_t<T>::point(matrix[row][column]);
		}
	}
	for (auto column = std::size_t{}; column < Dimension; ++column) {
		auto pivot = column;
		while (pivot < Dimension && qi::zero_in(work[pivot][column])) {
			++pivot;
		}
		if (pivot == Dimension) {
			return false;
		}
		if (pivot != column) {
			std::swap(work[pivot], work[column]);
		}
		for (auto row = column + 1; row < Dimension; ++row) {
			auto const multiplier = work[row][column] / work[column][column];
			for (auto index = column; index < Dimension; ++index) {
				work[row][index] -= multiplier * work[column][index];
				if (work[row][index].is_empty() ||
				    !std::isfinite(work[row][index].lower_unchecked()) ||
				    !std::isfinite(work[row][index].upper_unchecked())) {
					return false;
				}
			}
		}
	}
	return true;
}

template <interval_real T,
          std::size_t Dimension,
          typename Function,
          typename Jacobian>
[[nodiscard]] auto vector_hansen_sengupta_image(
		IntervalBox<T, Dimension> const& parent,
		PointVector<T, Dimension> const& center,
		Function const& function,
		Jacobian const& jacobian,
		PointMatrix<T, Dimension> const& preconditioner)
		-> std::expected<VectorContractorResult<T, Dimension>, CriticalPointError>
	requires fallible_interval_vector_function<Function, T, Dimension> &&
	         fallible_interval_jacobian<Jacobian, T, Dimension>
{
	if (std::ranges::any_of(parent,
	                        [](auto const& value) { return value.is_empty(); })) {
		return vector_result<T, Dimension>({}, ContractorOutcome::Rejected);
	}
	for (auto index = std::size_t{}; index < Dimension; ++index) {
		if (!std::isfinite(center[index]) ||
		    !parent[index].contains(center[index])) {
			return std::unexpected(CriticalPointError::InvalidDomain);
		}
	}
	if (!valid_box(parent) || !finite_point_matrix(preconditioner)) {
		return std::unexpected(CriticalPointError::InvalidDomain);
	}

	auto rounding = qi::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(CriticalPointError::DirectedRoundingFailure);
	}
	if (!certified_nonsingular(preconditioner)) {
		return vector_result<T, Dimension>({parent}, ContractorOutcome::Unchanged);
	}

	auto parent_image = std::invoke(function, parent);
	if (!parent_image) {
		return std::unexpected(parent_image.error());
	}
	if (!valid_box(*parent_image)) {
		return std::unexpected(CriticalPointError::CallbackFailure);
	}
	if (std::ranges::any_of(*parent_image, [](auto const& value) {
				return !qi::zero_in(value);
			})) {
		return vector_result<T, Dimension>({}, ContractorOutcome::Rejected);
	}

	auto center_box = IntervalBox<T, Dimension>{};
	for (auto index = std::size_t{}; index < Dimension; ++index) {
		center_box[index] = interval_t<T>::point(center[index]);
	}
	auto center_image = std::invoke(function, center_box);
	auto jacobian_image = std::invoke(jacobian, parent);
	if (!center_image) {
		return std::unexpected(center_image.error());
	}
	if (!jacobian_image) {
		return std::unexpected(jacobian_image.error());
	}
	if (!valid_box(*center_image) || !valid_matrix(*jacobian_image)) {
		return std::unexpected(CriticalPointError::CallbackFailure);
	}

	auto transformed = IntervalMatrix<T, Dimension>{};
	auto right_hand_side = IntervalBox<T, Dimension>{};
	for (auto row = std::size_t{}; row < Dimension; ++row) {
		right_hand_side[row] = interval_t<T>::point(T{});
		for (auto column = std::size_t{}; column < Dimension; ++column) {
			transformed[row][column] = interval_t<T>::point(T{});
			for (auto inner = std::size_t{}; inner < Dimension; ++inner) {
				transformed[row][column] +=
						interval_t<T>::point(preconditioner[row][inner]) *
						(*jacobian_image)[inner][column];
			}
		}
		for (auto inner = std::size_t{}; inner < Dimension; ++inner) {
			right_hand_side[row] -= interval_t<T>::point(preconditioner[row][inner]) *
			                        (*center_image)[inner];
		}
	}
	if (!valid_box(right_hand_side) || !valid_matrix(transformed)) {
		return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
	}

	auto original_offset = IntervalBox<T, Dimension>{};
	for (auto index = std::size_t{}; index < Dimension; ++index) {
		original_offset[index] =
				parent[index] - interval_t<T>::point(center[index]);
	}
	auto offsets = std::vector<IntervalBox<T, Dimension>>{original_offset};
	for (auto row = std::size_t{}; row < Dimension; ++row) {
		auto next = std::vector<IntervalBox<T, Dimension>>{};
		for (auto const& candidate : offsets) {
			auto numerator = right_hand_side[row];
			for (auto column = std::size_t{}; column < Dimension; ++column) {
				if (column == row) {
					continue;
				}
				auto const& coordinate =
						column < row ? candidate[column] : original_offset[column];
				numerator -= transformed[row][column] * coordinate;
			}
			auto quotient = qi::extended_divide(numerator, transformed[row][row]);
			if (quotient.has_evidence(
							qi::ExtendedDomainEvidence::IndeterminateZeroOverZero) ||
			    quotient.values().empty()) {
				return vector_result<T, Dimension>({parent},
				                                   ContractorOutcome::Unchanged);
			}
			auto intersections = quotient.values().intersection(original_offset[row]);
			for (auto const& component : intersections) {
				auto child = candidate;
				child[row] = component;
				next.push_back(std::move(child));
			}
		}
		if (next.empty()) {
			return vector_result<T, Dimension>({}, ContractorOutcome::Rejected);
		}
		offsets = std::move(next);
	}

	auto images = std::vector<IntervalBox<T, Dimension>>{};
	images.reserve(offsets.size());
	for (auto offset : offsets) {
		for (auto index = std::size_t{}; index < Dimension; ++index) {
			offset[index] = qi::intersection(
					offset[index] + interval_t<T>::point(center[index]), parent[index]);
		}
		images.push_back(std::move(offset));
	}
	std::ranges::sort(images, box_less<T, Dimension>);
	images.erase(
			std::unique(images.begin(), images.end(), same_box<T, Dimension>),
			images.end());

	auto evidence = RootEvidence{};
	if (std::ranges::all_of(*center_image, exact_zero_image)) {
		evidence =
				make_evidence(RootExistenceEvidence::ExactPointRoot, std::nullopt);
	}
	auto const strict_inclusion =
			images.size() == 1 &&
			std::ranges::all_of(
					std::views::iota(std::size_t{}, Dimension), [&](auto index) {
						return parent[index].lower_unchecked() <
						           images.front()[index].lower_unchecked() &&
						       images.front()[index].upper_unchecked() <
						           parent[index].upper_unchecked();
					});
	if (strict_inclusion) {
		evidence = make_evidence(
				evidence.existence()
		        ? evidence.existence()
		        : std::optional{RootExistenceEvidence::StrictContractorInclusion},
				RootUniquenessEvidence::StrictContractorInclusion);
		return vector_result<T, Dimension>(std::move(images),
		                                   ContractorOutcome::CertifiedUnique,
		                                   std::move(evidence));
	}
	if (images.size() > 1) {
		return vector_result<T, Dimension>(
				std::move(images), ContractorOutcome::Split, std::move(evidence));
	}
	auto const outcome = same_box(images.front(), parent)
	                         ? ContractorOutcome::Unchanged
	                         : ContractorOutcome::Contracted;
	return vector_result<T, Dimension>(std::move(images), outcome,
	                                   std::move(evidence));
}

inline constexpr auto extended_newton =
		[]<interval_real T, typename Function, typename Derivative>(
				interval_t<T> const& parent,
				T center,
				Function const& function,
				Derivative const& derivative) -> result_type<T>
	requires fallible_interval_function<Function, T> &&
	         fallible_interval_function<Derivative, T>
{
	return extended_newton_image(parent, center, function, derivative,
	                             ContractorProvenance::ExtendedNewton);
};

inline constexpr auto scalar_hansen_sengupta =
		[]<interval_real T, typename Function, typename Derivative>(
				interval_t<T> const& parent,
				T center,
				Function const& function,
				Derivative const& derivative) -> result_type<T>
	requires fallible_interval_function<Function, T> &&
	         fallible_interval_function<Derivative, T>
{
	return extended_newton_image(parent, center, function, derivative,
	                             ContractorProvenance::ScalarHansenSengupta);
};

inline constexpr auto krawczyk =
		[]<interval_real T, typename Function, typename Derivative>(
				interval_t<T> const& parent,
				T center,
				Function const& function,
				Derivative const& derivative,
				T preconditioner) -> result_type<T>
	requires fallible_interval_function<Function, T> &&
	         fallible_interval_function<Derivative, T>
{
	return krawczyk_image(parent, center, function, derivative, preconditioner);
};

inline constexpr auto vector_hansen_sengupta =
		[]<interval_real T,
		   std::size_t Dimension,
		   typename Function,
		   typename Jacobian>(IntervalBox<T, Dimension> const& parent,
		                      PointVector<T, Dimension> const& center,
		                      Function const& function,
		                      Jacobian const& jacobian,
		                      PointMatrix<T, Dimension> const& preconditioner)
		-> std::expected<VectorContractorResult<T, Dimension>, CriticalPointError>
	requires fallible_interval_vector_function<Function, T, Dimension> &&
	         fallible_interval_jacobian<Jacobian, T, Dimension>
{
	return vector_hansen_sengupta_image(parent, center, function, jacobian,
	                                    preconditioner);
};

}  // namespace contractor_detail

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<Function, T> &&
	         fallible_interval_function<Derivative, T>
class ExtendedNewtonContractor {
 public:
	using domain_type = interval_t<T>;
	using center_type = T;
	using result_type = ContractorResult<T>;

	ExtendedNewtonContractor(Function function, Derivative derivative)
			: function_{std::move(function)}, derivative_{std::move(derivative)} {}

	[[nodiscard]] auto operator()(interval_t<T> const& parent, T center) const
			-> contractor_detail::result_type<T> {
		return contractor_detail::extended_newton(parent, center, function_,
		                                          derivative_);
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
	using domain_type = interval_t<T>;
	using center_type = T;
	using result_type = ContractorResult<T>;

	ScalarHansenSenguptaContractor(Function function, Derivative derivative)
			: function_{std::move(function)}, derivative_{std::move(derivative)} {}

	[[nodiscard]] auto operator()(interval_t<T> const& parent, T center) const
			-> contractor_detail::result_type<T> {
		return contractor_detail::scalar_hansen_sengupta(parent, center, function_,
		                                                 derivative_);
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
	using domain_type = interval_t<T>;
	using center_type = T;
	using result_type = ContractorResult<T>;

	KrawczykContractor(Function function, Derivative derivative, T preconditioner)
			: function_{std::move(function)},
				derivative_{std::move(derivative)},
				preconditioner_{preconditioner} {}

	[[nodiscard]] auto operator()(interval_t<T> const& parent, T center) const
			-> contractor_detail::result_type<T> {
		return contractor_detail::krawczyk(parent, center, function_, derivative_,
		                                   preconditioner_);
	}

 private:
	Function function_;
	Derivative derivative_;
	T preconditioner_;
};

/**
 * @brief Fixed-dimension Hansen--Sengupta contractor with sequential
 * Gauss--Seidel coordinate updates.
 *
 * @pre `function` and `jacobian` enclose one continuously differentiable
 * vector function and its Jacobian on every supplied box.
 */
template <interval_real T,
          std::size_t Dimension,
          typename Function,
          typename Jacobian>
	requires(Dimension > 0) &&
	        fallible_interval_vector_function<Function, T, Dimension> &&
	        fallible_interval_jacobian<Jacobian, T, Dimension>
class VectorHansenSenguptaContractor {
 public:
	using domain_type = IntervalBox<T, Dimension>;
	using center_type = PointVector<T, Dimension>;
	using result_type = VectorContractorResult<T, Dimension>;

	VectorHansenSenguptaContractor(Function function,
	                               Jacobian jacobian,
	                               PointMatrix<T, Dimension> preconditioner)
			: function_{std::move(function)},
				jacobian_{std::move(jacobian)},
				preconditioner_{std::move(preconditioner)} {}

	[[nodiscard]] auto operator()(domain_type const& parent,
	                              center_type const& center) const
			-> std::expected<result_type, CriticalPointError> {
		return contractor_detail::vector_hansen_sengupta(
				parent, center, function_, jacobian_, preconditioner_);
	}

 private:
	Function function_;
	Jacobian jacobian_;
	PointMatrix<T, Dimension> preconditioner_;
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

template <interval_real T,
          std::size_t Dimension,
          typename Function,
          typename Jacobian>
	requires(Dimension > 0) &&
	        fallible_interval_vector_function<std::decay_t<Function>,
	                                          T,
	                                          Dimension> &&
	        fallible_interval_jacobian<std::decay_t<Jacobian>, T, Dimension>
[[nodiscard]] auto make_vector_hansen_sengupta_contractor(
		Function&& function,
		Jacobian&& jacobian,
		PointMatrix<T, Dimension> preconditioner) {
	return VectorHansenSenguptaContractor<T, Dimension, std::decay_t<Function>,
	                                      std::decay_t<Jacobian>>{
			std::forward<Function>(function), std::forward<Jacobian>(jacobian),
			std::move(preconditioner)};
}

}  // namespace qsp_tools::critical_point
