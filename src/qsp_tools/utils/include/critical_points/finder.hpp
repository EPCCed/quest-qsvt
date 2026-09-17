#pragma once

#include "root_isolation.hpp"

#include "interval_derivative.hpp"

#include <algorithm>
#include <concepts>
#include <expected>
#include <ranges>
#include <type_traits>
#include <utility>
#include <vector>

namespace qsp_tools::critical_point {

/** @brief Mathematical proof supporting a critical-point classification. */
enum struct ClassificationProofKind : std::uint8_t {
	CompleteStationaryNeighborhood,
	ExactStationaryMonotonicity,
	StrictThirdDerivativeMonotonicity
};

template <interval_real T, typename Derivatives>
	requires shared_interval_derivative_bundle_for<Derivatives, T, 1, 2>
class CriticalPointFinder;

namespace critical_finder_detail {
/** @cond INTERNAL */
class CriticalPointFactory;
/** @endcond */
}  // namespace critical_finder_detail

/** @brief Closed one-sided neighborhoods and interval images used to classify.
 */
template <interval_real T>
class OneSidedClassificationEvidence {
 public:
	OneSidedClassificationEvidence(OneSidedClassificationEvidence const&) =
			default;
	OneSidedClassificationEvidence(OneSidedClassificationEvidence&&) noexcept =
			default;
	auto operator=(OneSidedClassificationEvidence const&)
			-> OneSidedClassificationEvidence& = default;
	auto operator=(OneSidedClassificationEvidence&&) noexcept
			-> OneSidedClassificationEvidence& = default;

	[[nodiscard]] auto left_neighborhood() const noexcept
			-> interval_t<T> const& {
		return left_neighborhood_;
	}

	[[nodiscard]] auto right_neighborhood() const noexcept
			-> interval_t<T> const& {
		return right_neighborhood_;
	}

	[[nodiscard]] auto left_first_derivative() const noexcept
			-> interval_t<T> const& {
		return left_first_derivative_;
	}

	[[nodiscard]] auto right_first_derivative() const noexcept
			-> interval_t<T> const& {
		return right_first_derivative_;
	}

	[[nodiscard]] auto left_second_derivative() const noexcept
			-> interval_t<T> const& {
		return left_second_derivative_;
	}

	[[nodiscard]] auto right_second_derivative() const noexcept
			-> interval_t<T> const& {
		return right_second_derivative_;
	}

	[[nodiscard]] auto left_representative() const noexcept
			-> interval_t<T> const& {
		return left_representative_;
	}

	[[nodiscard]] auto right_representative() const noexcept
			-> interval_t<T> const& {
		return right_representative_;
	}

	[[nodiscard]] auto left_representative_first_derivative() const noexcept
			-> interval_t<T> const& {
		return left_representative_first_;
	}

	[[nodiscard]] auto right_representative_first_derivative() const noexcept
			-> interval_t<T> const& {
		return right_representative_first_;
	}

	[[nodiscard]] auto left_representative_second_derivative() const noexcept
			-> interval_t<T> const& {
		return left_representative_second_;
	}

	[[nodiscard]] auto right_representative_second_derivative() const noexcept
			-> interval_t<T> const& {
		return right_representative_second_;
	}

	[[nodiscard]] auto stationary_first_derivative() const noexcept
			-> interval_t<T> const& {
		return stationary_first_derivative_;
	}

	[[nodiscard]] auto stationary_second_derivative() const noexcept
			-> interval_t<T> const& {
		return stationary_second_derivative_;
	}

	[[nodiscard]] auto left_third_derivative() const noexcept
			-> std::optional<interval_t<T>> const& {
		return left_third_derivative_;
	}

	[[nodiscard]] auto right_third_derivative() const noexcept
			-> std::optional<interval_t<T>> const& {
		return right_third_derivative_;
	}

	[[nodiscard]] auto proof_kind() const noexcept
			-> std::optional<ClassificationProofKind> const& {
		return proof_kind_;
	}

	[[nodiscard]] auto stationary_uniqueness_domain() const noexcept
			-> std::optional<interval_t<T>> const& {
		return stationary_uniqueness_domain_;
	}

	[[nodiscard]] auto classification_proof_complete() const noexcept -> bool {
		return proof_kind_.has_value();
	}

 private:
	/** @cond INTERNAL */
	friend class critical_finder_detail::CriticalPointFactory;
	/** @endcond */

	OneSidedClassificationEvidence(
			interval_t<T> left_neighborhood,
			interval_t<T> right_neighborhood,
			interval_t<T> left_first_derivative,
			interval_t<T> right_first_derivative,
			interval_t<T> left_second_derivative,
			interval_t<T> right_second_derivative,
			interval_t<T> left_representative,
			interval_t<T> right_representative,
			interval_t<T> left_representative_first,
			interval_t<T> right_representative_first,
			interval_t<T> left_representative_second,
			interval_t<T> right_representative_second,
			interval_t<T> stationary_first_derivative,
			interval_t<T> stationary_second_derivative,
			std::optional<interval_t<T>> left_third_derivative,
			std::optional<interval_t<T>> right_third_derivative,
			std::optional<ClassificationProofKind> proof_kind,
			std::optional<interval_t<T>> stationary_uniqueness_domain)
			: left_neighborhood_{left_neighborhood},
				right_neighborhood_{right_neighborhood},
				left_first_derivative_{left_first_derivative},
				right_first_derivative_{right_first_derivative},
				left_second_derivative_{left_second_derivative},
				right_second_derivative_{right_second_derivative},
				left_representative_{left_representative},
				right_representative_{right_representative},
				left_representative_first_{left_representative_first},
				right_representative_first_{right_representative_first},
				left_representative_second_{left_representative_second},
				right_representative_second_{right_representative_second},
				stationary_first_derivative_{stationary_first_derivative},
				stationary_second_derivative_{stationary_second_derivative},
				left_third_derivative_{left_third_derivative},
				right_third_derivative_{right_third_derivative},
				proof_kind_{proof_kind},
				stationary_uniqueness_domain_{stationary_uniqueness_domain} {}

	interval_t<T> left_neighborhood_;
	interval_t<T> right_neighborhood_;
	interval_t<T> left_first_derivative_;
	interval_t<T> right_first_derivative_;
	interval_t<T> left_second_derivative_;
	interval_t<T> right_second_derivative_;
	interval_t<T> left_representative_;
	interval_t<T> right_representative_;
	interval_t<T> left_representative_first_;
	interval_t<T> right_representative_first_;
	interval_t<T> left_representative_second_;
	interval_t<T> right_representative_second_;
	interval_t<T> stationary_first_derivative_;
	interval_t<T> stationary_second_derivative_;
	std::optional<interval_t<T>> left_third_derivative_;
	std::optional<interval_t<T>> right_third_derivative_;
	std::optional<ClassificationProofKind> proof_kind_;
	std::optional<interval_t<T>> stationary_uniqueness_domain_;
};

/** @brief Stationary enclosure with evidence-bearing one-sided classification.
 */
template <interval_real T>
class CriticalPoint {
 public:
	CriticalPoint(CriticalPoint const&) = default;
	CriticalPoint(CriticalPoint&&) noexcept = default;
	auto operator=(CriticalPoint const&) -> CriticalPoint& = default;
	auto operator=(CriticalPoint&&) noexcept -> CriticalPoint& = default;

	[[nodiscard]] auto location() const noexcept -> interval_t<T> const& {
		return location_;
	}

	[[nodiscard]] auto type() const noexcept -> CriticalPointType {
		return type_;
	}

	[[nodiscard]] auto classification_evidence() const noexcept
			-> OneSidedClassificationEvidence<T> const& {
		return classification_evidence_;
	}

 private:
	/** @cond INTERNAL */
	friend class critical_finder_detail::CriticalPointFactory;
	/** @endcond */

	CriticalPoint(interval_t<T> location,
	              CriticalPointType type,
	              OneSidedClassificationEvidence<T> classification_evidence)
			: location_{location},
				type_{type},
				classification_evidence_{std::move(classification_evidence)} {}

	interval_t<T> location_;
	CriticalPointType type_;
	OneSidedClassificationEvidence<T> classification_evidence_;
};

/** @brief Critical classifications together with the complete isolation report.
 */
template <interval_real T>
class CriticalPointReport {
 public:
	CriticalPointReport(CriticalPointReport const&) = default;
	CriticalPointReport(CriticalPointReport&&) noexcept = default;
	auto operator=(CriticalPointReport const&) -> CriticalPointReport& = default;
	auto operator=(CriticalPointReport&&) noexcept
			-> CriticalPointReport& = default;

	[[nodiscard]] auto critical_points() const noexcept
			-> std::vector<CriticalPoint<T>> const& {
		return critical_points_;
	}

	[[nodiscard]] auto root_isolation() const noexcept
			-> RootIsolationReport<T> const& {
		return root_isolation_;
	}

	[[nodiscard]] auto unresolved_stationary_regions() const noexcept
			-> std::vector<UnresolvedRegion<T>> const& {
		return root_isolation_.unresolved_regions();
	}

	[[nodiscard]] auto exact_stationary_zero_regions() const noexcept
			-> std::vector<NonIsolatedZeroRegion<T>> const& {
		return root_isolation_.zero_regions();
	}

	[[nodiscard]] auto statistics() const noexcept -> IsolationStatistics const& {
		return root_isolation_.statistics();
	}

	[[nodiscard]] auto termination() const noexcept -> IsolationTermination {
		return root_isolation_.termination();
	}

 private:
	/** @cond INTERNAL */
	friend class critical_finder_detail::CriticalPointFactory;
	/** @endcond */

	CriticalPointReport(std::vector<CriticalPoint<T>> critical_points,
	                    RootIsolationReport<T> root_isolation)
			: critical_points_{std::move(critical_points)},
				root_isolation_{std::move(root_isolation)} {
		std::ranges::sort(critical_points_, [](auto const& lhs, auto const& rhs) {
			if (lhs.location().lower_unchecked() !=
			    rhs.location().lower_unchecked()) {
				return lhs.location().lower_unchecked() <
				       rhs.location().lower_unchecked();
			}
			return lhs.location().upper_unchecked() <
			       rhs.location().upper_unchecked();
		});
	}

	std::vector<CriticalPoint<T>> critical_points_;
	RootIsolationReport<T> root_isolation_;
};

namespace critical_finder_detail {

[[nodiscard]] constexpr auto map_interval_derivative_error(
		IntervalDerivativeError error) -> CriticalPointError {
	switch (error) {
		case IntervalDerivativeError::DirectedRoundingFailure:
			return CriticalPointError::DirectedRoundingFailure;
		case IntervalDerivativeError::CallbackFailure:
		case IntervalDerivativeError::InvalidEnclosure:
		case IntervalDerivativeError::NonFiniteEnclosure:
			return CriticalPointError::CallbackFailure;
		case IntervalDerivativeError::ArithmeticInvariantFailure:
			return CriticalPointError::ArithmeticInvariantFailure;
	}
	return CriticalPointError::ArithmeticInvariantFailure;
}

}  // namespace critical_finder_detail

namespace critical_finder_detail {

/** @cond INTERNAL */
/** Checked invariant-preserving critical-point entrypoint. */
class CriticalPointFactory final {
 public:
	inline static constexpr auto find = []<interval_real T, typename Derivatives>(
																					interval_t<T> const& domain,
																					Derivatives const& derivatives,
																					RootIsolationConfig<T> const& config)
			-> std::expected<CriticalPointReport<T>, CriticalPointError>
		requires shared_interval_derivative_bundle_for<Derivatives, T, 1, 2>
	{
		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(CriticalPointError::DirectedRoundingFailure);
		}
		auto const evaluate_derivative =
				[&]<std::size_t Order>(
						interval_t<T> const& value) -> ContractorEvaluation<T> {
			return derivatives.template evaluate<Order>(value).transform_error(
					critical_finder_detail::map_interval_derivative_error);
		};
		auto const nonpositive = [](interval_t<T> const& image) {
			return image.upper_unchecked() <= T{};
		};
		auto const nonnegative = [](interval_t<T> const& image) {
			return image.lower_unchecked() >= T{};
		};
		auto const strict_negative = [](interval_t<T> const& image) {
			return image.upper_unchecked() < T{};
		};
		auto const strict_positive = [](interval_t<T> const& image) {
			return image.lower_unchecked() > T{};
		};
		auto const exact_zero = [](interval_t<T> const& image) {
			return image.singleton() && image.lower_unchecked() == T{};
		};
		auto const same_singleton = [](interval_t<T> const& lhs,
		                               interval_t<T> const& rhs) {
			return lhs.singleton() && rhs.singleton() && qi::same_interval(lhs, rhs);
		};
		struct StationaryCandidate final {
			interval_t<T> location;
			bool exact_point{};
		};
		auto const collect_candidates = [&](RootIsolationReport<T> const&
		                                        isolation) {
			auto candidates = std::vector<StationaryCandidate>{};
			auto const overlaps_zero_region = [&](interval_t<T> const& location) {
				return std::ranges::any_of(
						isolation.zero_regions(), [&](auto const& zero_region) {
							return zero_region.interval().overlaps(location);
						});
			};
			for (auto const& root : isolation.certified_roots()) {
				if (!overlaps_zero_region(root.interval())) {
					candidates.push_back({root.interval(), root.interval().singleton()});
				}
			}
			for (auto const& region : isolation.unresolved_regions()) {
				auto const& existence_domain = region.evidence_domains().existence();
				if (!region.evidence().existence() || !existence_domain ||
				    !existence_domain->singleton() ||
				    overlaps_zero_region(*existence_domain)) {
					continue;
				}
				if (std::ranges::none_of(candidates, [&](auto const& candidate) {
							return same_singleton(candidate.location, *existence_domain);
						})) {
					candidates.push_back({*existence_domain, true});
				}
			}
			std::ranges::sort(candidates, [](auto const& lhs, auto const& rhs) {
				if (lhs.location.lower_unchecked() != rhs.location.lower_unchecked()) {
					return lhs.location.lower_unchecked() <
					       rhs.location.lower_unchecked();
				}
				return lhs.location.upper_unchecked() < rhs.location.upper_unchecked();
			});
			return candidates;
		};
		auto const minimum_direction = [&](auto const& evidence) {
			return nonpositive(evidence.left_first_derivative()) &&
			       nonnegative(evidence.right_first_derivative());
		};
		auto const maximum_direction = [&](auto const& evidence) {
			return nonnegative(evidence.left_first_derivative()) &&
			       nonpositive(evidence.right_first_derivative());
		};
		auto const positive_inflection_proof = [&](auto const& evidence) {
			return nonnegative(evidence.left_first_derivative()) &&
			       nonnegative(evidence.right_first_derivative()) &&
			       nonpositive(evidence.left_second_derivative()) &&
			       nonnegative(evidence.right_second_derivative()) &&
			       strict_positive(evidence.left_representative_first_derivative()) &&
			       strict_positive(
								 evidence.right_representative_first_derivative()) &&
			       strict_negative(
								 evidence.left_representative_second_derivative()) &&
			       strict_positive(evidence.right_representative_second_derivative());
		};
		auto const negative_inflection_proof = [&](auto const& evidence) {
			return nonpositive(evidence.left_first_derivative()) &&
			       nonpositive(evidence.right_first_derivative()) &&
			       nonnegative(evidence.left_second_derivative()) &&
			       nonpositive(evidence.right_second_derivative()) &&
			       strict_negative(evidence.left_representative_first_derivative()) &&
			       strict_negative(
								 evidence.right_representative_first_derivative()) &&
			       strict_positive(
								 evidence.left_representative_second_derivative()) &&
			       strict_negative(evidence.right_representative_second_derivative());
		};
		enum struct ThirdDerivativeDirection : std::uint8_t {
			None,
			Positive,
			Negative
		};
		auto const third_derivative_direction = [&](auto const& evidence) {
			if (!exact_zero(evidence.stationary_first_derivative()) ||
			    !exact_zero(evidence.stationary_second_derivative()) ||
			    !evidence.left_third_derivative() ||
			    !evidence.right_third_derivative()) {
				return ThirdDerivativeDirection::None;
			}
			if (strict_positive(*evidence.left_third_derivative()) &&
			    strict_positive(*evidence.right_third_derivative())) {
				return ThirdDerivativeDirection::Positive;
			}
			if (strict_negative(*evidence.left_third_derivative()) &&
			    strict_negative(*evidence.right_third_derivative())) {
				return ThirdDerivativeDirection::Negative;
			}
			return ThirdDerivativeDirection::None;
		};
		auto const select_classification_proof =
				[&](OneSidedClassificationEvidence<T> const& evidence,
				    bool exact_stationary_point, bool stationary_neighborhood_complete,
				    bool strict_third_certificate, bool zero_region_conflict,
				    interval_t<T> const& classification_domain)
				-> std::pair<std::optional<ClassificationProofKind>,
				             std::optional<interval_t<T>>> {
			auto const minimum = minimum_direction(evidence);
			auto const maximum = maximum_direction(evidence);
			auto const complete_one_sided_proof =
					minimum != maximum || positive_inflection_proof(evidence) ||
					negative_inflection_proof(evidence);
			if (!zero_region_conflict) {
				if (strict_third_certificate) {
					return {ClassificationProofKind::StrictThirdDerivativeMonotonicity,
					        classification_domain};
				}
				if (stationary_neighborhood_complete && complete_one_sided_proof) {
					return {ClassificationProofKind::CompleteStationaryNeighborhood,
					        classification_domain};
				}
			}
			if (exact_stationary_point && minimum != maximum) {
				return {ClassificationProofKind::ExactStationaryMonotonicity,
				        std::nullopt};
			}
			return {};
		};
		auto const classify =
				[&](OneSidedClassificationEvidence<T> const& evidence) {
					if (!evidence.classification_proof_complete()) {
						return CriticalPointType::Undetermined;
					}
					auto const minimum = minimum_direction(evidence);
					auto const maximum = maximum_direction(evidence);
					if (minimum && !maximum) {
						return CriticalPointType::LocalMinimum;
					}
					if (maximum && !minimum) {
						return CriticalPointType::LocalMaximum;
					}
					if (evidence.proof_kind() ==
					        ClassificationProofKind::StrictThirdDerivativeMonotonicity &&
					    third_derivative_direction(evidence) !=
					        ThirdDerivativeDirection::None) {
						return CriticalPointType::StationaryInflection;
					}
					if (positive_inflection_proof(evidence) ||
					    negative_inflection_proof(evidence)) {
						return CriticalPointType::StationaryInflection;
					}
					return CriticalPointType::Undetermined;
				};
		auto first_derivative = [&derivatives](interval_t<T> const& value) {
			return derivatives.template evaluate<1>(value).transform_error(
					critical_finder_detail::map_interval_derivative_error);
		};
		auto second_derivative = [&derivatives](interval_t<T> const& value) {
			return derivatives.template evaluate<2>(value).transform_error(
					critical_finder_detail::map_interval_derivative_error);
		};
		auto isolation = root_isolation_detail::RootIsolationFactory::run(
				domain, first_derivative, second_derivative, config);
		if (!isolation) {
			return std::unexpected(isolation.error());
		}
		auto const candidates = collect_candidates(*isolation);
		auto points = std::vector<CriticalPoint<T>>{};
		points.reserve(candidates.size());
		for (std::size_t index = 0; index < candidates.size(); ++index) {
			auto const& candidate = candidates[index];
			auto const left_bound =
					index == 0 ? domain.lower_unchecked()
					           : qi::midpoint(interval_t<T>{
													 candidates[index - 1].location.upper_unchecked(),
													 candidate.location.lower_unchecked()});
			auto const right_bound =
					index + 1 == candidates.size()
			        ? domain.upper_unchecked()
			        : qi::midpoint(interval_t<T>{
										candidate.location.upper_unchecked(),
										candidates[index + 1].location.lower_unchecked()});
			auto const left =
					interval_t<T>{left_bound, candidate.location.lower_unchecked()};
			auto const right =
					interval_t<T>{candidate.location.upper_unchecked(), right_bound};
			auto left_first = first_derivative(left);
			if (!left_first) {
				return std::unexpected(left_first.error());
			}
			auto right_first = first_derivative(right);
			if (!right_first) {
				return std::unexpected(right_first.error());
			}
			auto left_second = second_derivative(left);
			if (!left_second) {
				return std::unexpected(left_second.error());
			}
			auto right_second = second_derivative(right);
			if (!right_second) {
				return std::unexpected(right_second.error());
			}
			auto const left_representative = interval_t<T>::point(qi::midpoint(left));
			auto const right_representative =
					interval_t<T>::point(qi::midpoint(right));
			auto left_representative_first = first_derivative(left_representative);
			if (!left_representative_first) {
				return std::unexpected(left_representative_first.error());
			}
			auto right_representative_first = first_derivative(right_representative);
			if (!right_representative_first) {
				return std::unexpected(right_representative_first.error());
			}
			auto left_representative_second = second_derivative(left_representative);
			if (!left_representative_second) {
				return std::unexpected(left_representative_second.error());
			}
			auto right_representative_second =
					second_derivative(right_representative);
			if (!right_representative_second) {
				return std::unexpected(right_representative_second.error());
			}
			auto stationary_first = first_derivative(candidate.location);
			if (!stationary_first) {
				return std::unexpected(stationary_first.error());
			}
			auto stationary_second = second_derivative(candidate.location);
			if (!stationary_second) {
				return std::unexpected(stationary_second.error());
			}
			auto const classification_domain =
					interval_t<T>{left.lower_unchecked(), right.upper_unchecked()};
			auto const candidate_is_strictly_interior =
					!classification_domain.is_empty() &&
					!classification_domain.singleton() &&
					candidate.location.singleton() &&
					classification_domain.lower_unchecked() <
							candidate.location.lower_unchecked() &&
					candidate.location.upper_unchecked() <
							classification_domain.upper_unchecked();
			auto left_third = std::optional<interval_t<T>>{};
			auto right_third = std::optional<interval_t<T>>{};
			if constexpr (shared_interval_derivative_bundle_for<Derivatives, T, 1, 2,
			                                                    3>) {
				if (candidate.exact_point && candidate_is_strictly_interior) {
					auto left_image = evaluate_derivative.template operator()<3>(left);
					if (!left_image) {
						return std::unexpected(left_image.error());
					}
					auto right_image = evaluate_derivative.template operator()<3>(right);
					if (!right_image) {
						return std::unexpected(right_image.error());
					}
					left_third = *left_image;
					right_third = *right_image;
				}
			}
			auto make_evidence =
					[&](std::optional<ClassificationProofKind> proof_kind,
					    std::optional<interval_t<T>> uniqueness_domain) {
						return OneSidedClassificationEvidence<T>{
								left,
								right,
								*left_first,
								*right_first,
								*left_second,
								*right_second,
								left_representative,
								right_representative,
								*left_representative_first,
								*right_representative_first,
								*left_representative_second,
								*right_representative_second,
								*stationary_first,
								*stationary_second,
								left_third,
								right_third,
								proof_kind,
								uniqueness_domain};
					};
			auto provisional = make_evidence(std::nullopt, std::nullopt);
			auto const stationary_neighborhood_complete = std::ranges::none_of(
					isolation->unresolved_regions(), [&](auto const& unresolved) {
						return unresolved.interval().overlaps(classification_domain);
					});
			constexpr auto shared_third_derivative =
					shared_interval_derivative_bundle_for<Derivatives, T, 1, 2, 3>;
			auto const strict_third_certificate =
					shared_third_derivative && candidate.exact_point &&
					candidate_is_strictly_interior &&
					third_derivative_direction(provisional) !=
							ThirdDerivativeDirection::None;
			auto const zero_region_conflict = std::ranges::any_of(
					isolation->zero_regions(), [&](auto const& zero_region) {
						return zero_region.interval().overlaps(classification_domain);
					});
			auto const [proof_kind, uniqueness_domain] = select_classification_proof(
					provisional, candidate.exact_point, stationary_neighborhood_complete,
					strict_third_certificate, zero_region_conflict,
					classification_domain);
			auto evidence = make_evidence(proof_kind, uniqueness_domain);
			points.push_back(CriticalPoint<T>{candidate.location, classify(evidence),
			                                  std::move(evidence)});
		}
		return CriticalPointReport<T>{std::move(points), std::move(*isolation)};
	};

 private:
	CriticalPointFactory() = delete;
};
/** @endcond */

}  // namespace critical_finder_detail

/** @brief Configured pure critical-point search callable. */
template <interval_real T, typename Derivatives>
	requires shared_interval_derivative_bundle_for<Derivatives, T, 1, 2>
class CriticalPointFinder {
 public:
	CriticalPointFinder(Derivatives derivatives,
	                    RootIsolationConfig<T> config = {})
			: derivatives_{std::move(derivatives)}, config_{std::move(config)} {}

	[[nodiscard]] auto operator()(interval_t<T> const& domain) const
			-> std::expected<CriticalPointReport<T>, CriticalPointError> {
		return critical_finder_detail::CriticalPointFactory::find(
				domain, derivatives_, config_);
	}

 private:
	Derivatives derivatives_;
	RootIsolationConfig<T> config_;
};

/** @brief Build a configured finder from one shared derivative bundle. */
template <interval_real T, typename Derivatives>
	requires shared_interval_derivative_bundle_for<Derivatives, T, 1, 2>
[[nodiscard]] auto make_critical_point_finder(
		Derivatives derivatives,
		RootIsolationConfig<T> config = {}) {
	return CriticalPointFinder<T, Derivatives>{std::move(derivatives),
	                                           std::move(config)};
}

/**
 * @brief Generate a shared first-through-third bundle from a scalar function.
 *
 * Factory-owned bundles missing a mandatory order are rejected instead of being
 * interpreted as scalar functions.
 *
 * @pre All scalar, interval, and order-3 autodiff invocations of `function`
 * represent the same mathematical function.
 * @pre That mathematical function is sufficiently smooth through order 3.
 * Type-dependent semantic branching that changes the represented function
 * violates this contract.
 */
template <interval_real T, typename Function>
	requires(!interval_derivative_bundle_for<Function, T, 1, 2>) &&
	        (!shared_interval_derivative_bundle_for<Function, T>)
[[nodiscard]] auto make_critical_point_finder(
		Function function,
		RootIsolationConfig<T> config = {}) {
	auto derivatives = make_interval_derivatives<1, 2, 3>(std::move(function));
	return make_critical_point_finder<T>(std::move(derivatives),
	                                     std::move(config));
}

}  // namespace qsp_tools::critical_point
