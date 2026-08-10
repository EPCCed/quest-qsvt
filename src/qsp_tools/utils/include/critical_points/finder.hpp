#pragma once

#include "root_isolation.hpp"

#include "interval_derivative.hpp"

#include <algorithm>
#include <cmath>
#include <concepts>
#include <expected>
#include <functional>
#include <ranges>
#include <type_traits>
#include <utility>
#include <vector>

namespace qsp_tools::critical_point {

/** @brief Closed one-sided neighborhoods and interval images used to classify.
 */
template <interval_real T>
class OneSidedClassificationEvidence {
 public:
	OneSidedClassificationEvidence(interval_t<T> left_neighborhood,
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
	                               bool classification_proof_complete)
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
				classification_proof_complete_{classification_proof_complete} {}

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

	[[nodiscard]] auto classification_proof_complete() const noexcept -> bool {
		return classification_proof_complete_;
	}

 private:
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
	bool classification_proof_complete_{};
};

/** @brief Stationary enclosure with evidence-bearing one-sided classification.
 */
template <interval_real T>
class CriticalPoint {
 public:
	CriticalPoint(interval_t<T> location,
	              CriticalPointType type,
	              OneSidedClassificationEvidence<T> classification_evidence)
			: location_{location},
				type_{type},
				classification_evidence_{std::move(classification_evidence)} {}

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
	interval_t<T> location_;
	CriticalPointType type_;
	OneSidedClassificationEvidence<T> classification_evidence_;
};

/** @brief Critical classifications together with the complete isolation report.
 */
template <interval_real T>
class CriticalPointReport {
 public:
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
	std::vector<CriticalPoint<T>> critical_points_;
	RootIsolationReport<T> root_isolation_;
};

namespace critical_finder_detail {

template <typename Function, typename T>
concept adaptable_interval_function =
		requires(Function const& function, interval_t<T> const& value) {
			std::invoke(function, value);
		} &&
		(std::same_as<std::invoke_result_t<Function const&, interval_t<T> const&>,
                  ContractorEvaluation<T>> ||
     std::convertible_to<
				 std::invoke_result_t<Function const&, interval_t<T> const&>,
				 interval_t<T>>);

template <interval_real T, typename Function>
	requires adaptable_interval_function<Function, T>
[[nodiscard]] auto adapt_interval_function(Function function) {
	return [function = std::move(function)](
						 interval_t<T> const& value) -> ContractorEvaluation<T> {
		using result_type =
				std::invoke_result_t<Function const&, interval_t<T> const&>;
		if constexpr (std::same_as<result_type, ContractorEvaluation<T>>) {
			return std::invoke(function, value).and_then([](auto image) {
				if (image.is_empty() || !std::isfinite(image.lower_unchecked()) ||
				    !std::isfinite(image.upper_unchecked())) {
					return ContractorEvaluation<T>{
							std::unexpected(CriticalPointError::CallbackFailure)};
				}
				return ContractorEvaluation<T>{image};
			});
		} else {
			auto image = interval_t<T>{std::invoke(function, value)};
			if (image.is_empty() || !std::isfinite(image.lower_unchecked()) ||
			    !std::isfinite(image.upper_unchecked())) {
				return std::unexpected(CriticalPointError::CallbackFailure);
			}
			return image;
		}
	};
}

template <interval_real T>
[[nodiscard]] auto nonpositive(interval_t<T> const& image) -> bool {
	return image.upper_unchecked() <= T{};
}

template <interval_real T>
[[nodiscard]] auto nonnegative(interval_t<T> const& image) -> bool {
	return image.lower_unchecked() >= T{};
}

template <interval_real T>
[[nodiscard]] auto strict_negative(interval_t<T> const& image) -> bool {
	return image.upper_unchecked() < T{};
}

template <interval_real T>
[[nodiscard]] auto strict_positive(interval_t<T> const& image) -> bool {
	return image.lower_unchecked() > T{};
}

template <interval_real T>
[[nodiscard]] auto same_singleton(interval_t<T> const& lhs,
                                  interval_t<T> const& rhs) -> bool {
	return lhs.singleton() && rhs.singleton() && qi::same_interval(lhs, rhs);
}

template <interval_real T>
struct StationaryCandidate {
	interval_t<T> location;
	bool exact_point{};
};

template <interval_real T>
[[nodiscard]] auto collect_candidates(RootIsolationReport<T> const& isolation)
		-> std::vector<StationaryCandidate<T>> {
	auto candidates = std::vector<StationaryCandidate<T>>{};
	for (auto const& root : isolation.certified_roots()) {
		candidates.push_back({root.interval(), root.interval().singleton()});
	}
	for (auto const& region : isolation.unresolved_regions()) {
		auto const& existence_domain = region.evidence_domains().existence();
		if (!region.evidence().existence() || !existence_domain ||
		    !existence_domain->singleton()) {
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
			return lhs.location.lower_unchecked() < rhs.location.lower_unchecked();
		}
		return lhs.location.upper_unchecked() < rhs.location.upper_unchecked();
	});
	return candidates;
}

template <interval_real T>
[[nodiscard]] auto minimum_direction(
		OneSidedClassificationEvidence<T> const& evidence) -> bool {
	return nonpositive(evidence.left_first_derivative()) &&
	       nonnegative(evidence.right_first_derivative());
}

template <interval_real T>
[[nodiscard]] auto maximum_direction(
		OneSidedClassificationEvidence<T> const& evidence) -> bool {
	return nonnegative(evidence.left_first_derivative()) &&
	       nonpositive(evidence.right_first_derivative());
}

template <interval_real T>
[[nodiscard]] auto positive_inflection_proof(
		OneSidedClassificationEvidence<T> const& evidence) -> bool {
	return nonnegative(evidence.left_first_derivative()) &&
	       nonnegative(evidence.right_first_derivative()) &&
	       nonpositive(evidence.left_second_derivative()) &&
	       nonnegative(evidence.right_second_derivative()) &&
	       strict_positive(evidence.left_representative_first_derivative()) &&
	       strict_positive(evidence.right_representative_first_derivative()) &&
	       strict_negative(evidence.left_representative_second_derivative()) &&
	       strict_positive(evidence.right_representative_second_derivative());
}

template <interval_real T>
[[nodiscard]] auto negative_inflection_proof(
		OneSidedClassificationEvidence<T> const& evidence) -> bool {
	return nonpositive(evidence.left_first_derivative()) &&
	       nonpositive(evidence.right_first_derivative()) &&
	       nonnegative(evidence.left_second_derivative()) &&
	       nonpositive(evidence.right_second_derivative()) &&
	       strict_negative(evidence.left_representative_first_derivative()) &&
	       strict_negative(evidence.right_representative_first_derivative()) &&
	       strict_positive(evidence.left_representative_second_derivative()) &&
	       strict_negative(evidence.right_representative_second_derivative());
}

template <interval_real T>
[[nodiscard]] auto has_classification_proof(
		OneSidedClassificationEvidence<T> const& evidence,
		bool stationary_supported,
		bool zero_region_conflict) -> bool {
	if (!stationary_supported || zero_region_conflict) {
		return false;
	}
	auto const minimum = minimum_direction(evidence);
	auto const maximum = maximum_direction(evidence);
	return minimum != maximum || positive_inflection_proof(evidence) ||
	       negative_inflection_proof(evidence);
}

template <interval_real T>
[[nodiscard]] auto classify(OneSidedClassificationEvidence<T> const& evidence)
		-> CriticalPointType {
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
	if (positive_inflection_proof(evidence) ||
	    negative_inflection_proof(evidence)) {
		return CriticalPointType::StationaryInflection;
	}
	return CriticalPointType::Undetermined;
}

}  // namespace critical_finder_detail

/** @brief Configured pure critical-point search callable. */
template <interval_real T, typename FirstDerivative, typename SecondDerivative>
	requires fallible_interval_function<FirstDerivative, T> &&
           fallible_interval_function<SecondDerivative, T>
class CriticalPointFinder {
 public:
	CriticalPointFinder(FirstDerivative first_derivative,
	                    SecondDerivative second_derivative,
	                    RootIsolationConfig<T> config = {})
			: first_derivative_{std::move(first_derivative)},
				second_derivative_{std::move(second_derivative)},
				config_{std::move(config)} {}

	[[nodiscard]] auto operator()(interval_t<T> const& domain) const
			-> std::expected<CriticalPointReport<T>, CriticalPointError> {
		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(CriticalPointError::DirectedRoundingFailure);
		}
		auto isolation = isolate_roots<T>(domain, first_derivative_,
		                                  second_derivative_, config_);
		if (!isolation) {
			return std::unexpected(isolation.error());
		}
		auto const candidates =
				critical_finder_detail::collect_candidates(*isolation);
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
			auto left_first = std::invoke(first_derivative_, left);
			if (!left_first) {
				return std::unexpected(left_first.error());
			}
			auto right_first = std::invoke(first_derivative_, right);
			if (!right_first) {
				return std::unexpected(right_first.error());
			}
			auto left_second = std::invoke(second_derivative_, left);
			if (!left_second) {
				return std::unexpected(left_second.error());
			}
			auto right_second = std::invoke(second_derivative_, right);
			if (!right_second) {
				return std::unexpected(right_second.error());
			}
			auto const left_representative = interval_t<T>::point(qi::midpoint(left));
			auto const right_representative =
					interval_t<T>::point(qi::midpoint(right));
			auto left_representative_first =
					std::invoke(first_derivative_, left_representative);
			if (!left_representative_first) {
				return std::unexpected(left_representative_first.error());
			}
			auto right_representative_first =
					std::invoke(first_derivative_, right_representative);
			if (!right_representative_first) {
				return std::unexpected(right_representative_first.error());
			}
			auto left_representative_second =
					std::invoke(second_derivative_, left_representative);
			if (!left_representative_second) {
				return std::unexpected(left_representative_second.error());
			}
			auto right_representative_second =
					std::invoke(second_derivative_, right_representative);
			if (!right_representative_second) {
				return std::unexpected(right_representative_second.error());
			}
			auto make_evidence = [&](bool complete) {
				return OneSidedClassificationEvidence<T>{left,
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
				                                         complete};
			};
			auto provisional = make_evidence(false);
			auto const stationary_supported =
					candidate.exact_point ||
					isolation->termination() == IsolationTermination::Complete;
			auto const complete = critical_finder_detail::has_classification_proof(
					provisional, stationary_supported,
					!isolation->zero_regions().empty());
			auto evidence = make_evidence(complete);
			points.emplace_back(candidate.location,
			                    critical_finder_detail::classify(evidence),
			                    std::move(evidence));
		}
		return CriticalPointReport<T>{std::move(points), std::move(*isolation)};
	}

 private:
	FirstDerivative first_derivative_;
	SecondDerivative second_derivative_;
	RootIsolationConfig<T> config_;
};

/** @brief Adapt explicit interval derivatives into a configured finder. */
template <interval_real T, typename FirstDerivative, typename SecondDerivative>
	requires critical_finder_detail::adaptable_interval_function<FirstDerivative,
                                                               T> &&
           critical_finder_detail::adaptable_interval_function<SecondDerivative,
                                                               T>
[[nodiscard]] auto make_critical_point_finder(
		FirstDerivative first_derivative,
		SecondDerivative second_derivative,
		RootIsolationConfig<T> config = {}) {
	auto adapted_first = critical_finder_detail::adapt_interval_function<T>(
			std::move(first_derivative));
	auto adapted_second = critical_finder_detail::adapt_interval_function<T>(
			std::move(second_derivative));
	return CriticalPointFinder<T, decltype(adapted_first),
	                           decltype(adapted_second)>{
			std::move(adapted_first), std::move(adapted_second), std::move(config)};
}

/** @brief Build fallible interval derivatives from a scalar autodiff function.
 */
template <interval_real T, typename Function>
[[nodiscard]] auto make_critical_point_finder(
		Function function,
		RootIsolationConfig<T> config = {}) {
	auto [first_derivative, second_derivative] =
			make_interval_derivatives(std::move(function));
	return make_critical_point_finder<T>(std::move(first_derivative),
	                                     std::move(second_derivative),
	                                     std::move(config));
}

}  // namespace qsp_tools::critical_point
