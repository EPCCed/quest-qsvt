#pragma once

#include "contractors.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

namespace qsp_tools::critical_point {

namespace root_isolation_detail {
/** @cond INTERNAL */
class RootIsolationFactory;
/** @endcond */
}  // namespace root_isolation_detail

/** @brief Overall state of an otherwise successful isolation search. */
enum struct IsolationTermination : std::uint8_t { Complete, Partial };

/** @brief Why a live root-preserving branch could not be resolved. */
enum struct UnresolvedReason : std::uint8_t {
	WorkBudget,
	DepthBudget,
	IterationBudget,
	QueueBudget,
	TargetWidthWithoutCertificate,
	PrecisionStall
};

/** @brief Unvalidated input accepted by RootIsolationConfig::create. */
template <interval_real T>
struct RootIsolationOptions {
	T target_width{static_cast<T>(1e-10)};
	std::size_t max_work_items{8192};
	std::size_t max_depth{50};
	std::size_t max_iterations{1000};
	std::size_t max_queue_size{8192};
};

/** @brief Immutable validated limits for a root-isolation search. */
template <interval_real T>
class RootIsolationConfig {
 public:
	RootIsolationConfig() = default;

	[[nodiscard]] static auto create(RootIsolationOptions<T> options)
			-> std::expected<RootIsolationConfig, CriticalPointError> {
		if (!(options.target_width > T{}) || !std::isfinite(options.target_width)) {
			return std::unexpected(CriticalPointError::InvalidConfiguration);
		}
		return RootIsolationConfig{options};
	}

	[[nodiscard]] auto target_width() const noexcept -> T {
		return options_.target_width;
	}

	[[nodiscard]] auto max_work_items() const noexcept -> std::size_t {
		return options_.max_work_items;
	}

	[[nodiscard]] auto max_depth() const noexcept -> std::size_t {
		return options_.max_depth;
	}

	[[nodiscard]] auto max_iterations() const noexcept -> std::size_t {
		return options_.max_iterations;
	}

	[[nodiscard]] auto max_queue_size() const noexcept -> std::size_t {
		return options_.max_queue_size;
	}

 private:
	explicit RootIsolationConfig(RootIsolationOptions<T> options)
			: options_{options} {}

	RootIsolationOptions<T> options_{};
};

/** @brief Domains on which each independent evidence axis was established. */
template <interval_real T>
class RootEvidenceDomains {
 public:
	RootEvidenceDomains() = default;
	RootEvidenceDomains(RootEvidenceDomains const&) = default;
	RootEvidenceDomains(RootEvidenceDomains&&) noexcept = default;
	auto operator=(RootEvidenceDomains const&) -> RootEvidenceDomains& = default;
	auto operator=(RootEvidenceDomains&&) noexcept
			-> RootEvidenceDomains& = default;

	[[nodiscard]] auto existence() const noexcept
			-> std::optional<interval_t<T>> const& {
		return existence_;
	}

	[[nodiscard]] auto uniqueness() const noexcept
			-> std::optional<interval_t<T>> const& {
		return uniqueness_;
	}

 private:
	/** @cond INTERNAL */
	friend class root_isolation_detail::RootIsolationFactory;
	/** @endcond */

	RootEvidenceDomains(std::optional<interval_t<T>> existence,
	                    std::optional<interval_t<T>> uniqueness)
			: existence_{existence}, uniqueness_{uniqueness} {}
	std::optional<interval_t<T>> existence_;
	std::optional<interval_t<T>> uniqueness_;
};

namespace root_evidence_detail {

[[nodiscard]] inline constexpr auto strength(RootExistenceEvidence evidence)
		-> std::uint8_t {
	switch (evidence) {
		case RootExistenceEvidence::ExactPointRoot:
			return 4;
		case RootExistenceEvidence::ExactEndpointRoot:
			return 3;
		case RootExistenceEvidence::StrictContractorInclusion:
			return 2;
		case RootExistenceEvidence::EndpointSignChange:
			return 1;
	}
	return 0;
}

[[nodiscard]] inline constexpr auto strength(RootUniquenessEvidence evidence)
		-> std::uint8_t {
	switch (evidence) {
		case RootUniquenessEvidence::StrictContractorInclusion:
			return 2;
		case RootUniquenessEvidence::DerivativeExcludesZero:
			return 1;
	}
	return 0;
}

template <interval_real T, typename Evidence>
[[nodiscard]] auto prefer_incoming(
		std::optional<Evidence> retained,
		std::optional<interval_t<T>> const& retained_domain,
		std::optional<Evidence> incoming,
		std::optional<interval_t<T>> const& incoming_domain) -> bool {
	if (!incoming) {
		return false;
	}
	if (!retained) {
		return true;
	}
	if (strength(*incoming) != strength(*retained)) {
		return strength(*incoming) > strength(*retained);
	}
	if (incoming_domain && !retained_domain) {
		return true;
	}
	return incoming_domain && retained_domain &&
	       qi::width(*incoming_domain) < qi::width(*retained_domain);
}

}  // namespace root_evidence_detail

/** @brief Certified root-containing interval with independent evidence axes. */
template <interval_real T>
class RootEnclosure {
 public:
	RootEnclosure(RootEnclosure const&) = default;
	RootEnclosure(RootEnclosure&&) noexcept = default;
	auto operator=(RootEnclosure const&) -> RootEnclosure& = default;
	auto operator=(RootEnclosure&&) noexcept -> RootEnclosure& = default;

	[[nodiscard]] auto interval() const noexcept -> interval_t<T> const& {
		return interval_;
	}

	[[nodiscard]] auto evidence() const noexcept -> RootEvidence const& {
		return evidence_;
	}

	[[nodiscard]] auto evidence_domains() const noexcept
			-> RootEvidenceDomains<T> const& {
		return evidence_domains_;
	}

	[[nodiscard]] auto provenance() const noexcept
			-> std::vector<ContractorProvenance> const& {
		return provenance_;
	}

	[[nodiscard]] auto target_width_reached() const noexcept -> bool {
		return target_width_reached_;
	}

	[[nodiscard]] auto lineage() const noexcept -> std::uint64_t {
		return lineage_;
	}

 private:
	/** @cond INTERNAL */
	friend class root_isolation_detail::RootIsolationFactory;
	/** @endcond */

	RootEnclosure(interval_t<T> interval,
	              RootEvidence evidence,
	              RootEvidenceDomains<T> evidence_domains,
	              std::vector<ContractorProvenance> provenance,
	              bool target_width_reached,
	              std::uint64_t lineage)
			: interval_{interval},
				evidence_{std::move(evidence)},
				evidence_domains_{std::move(evidence_domains)},
				provenance_{std::move(provenance)},
				target_width_reached_{target_width_reached},
				lineage_{lineage} {}
	interval_t<T> interval_;
	RootEvidence evidence_;
	RootEvidenceDomains<T> evidence_domains_;
	std::vector<ContractorProvenance> provenance_;
	bool target_width_reached_{};
	std::uint64_t lineage_{};
};

/** @brief A whole interval on which the callback encloses exactly zero. */
template <interval_real T>
class NonIsolatedZeroRegion {
 public:
	NonIsolatedZeroRegion(NonIsolatedZeroRegion const&) = default;
	NonIsolatedZeroRegion(NonIsolatedZeroRegion&&) noexcept = default;
	auto operator=(NonIsolatedZeroRegion const&)
			-> NonIsolatedZeroRegion& = default;
	auto operator=(NonIsolatedZeroRegion&&) noexcept
			-> NonIsolatedZeroRegion& = default;

	[[nodiscard]] auto interval() const noexcept -> interval_t<T> const& {
		return interval_;
	}

	[[nodiscard]] auto lineage() const noexcept -> std::uint64_t {
		return lineage_;
	}

 private:
	/** @cond INTERNAL */
	friend class root_isolation_detail::RootIsolationFactory;
	/** @endcond */

	NonIsolatedZeroRegion(interval_t<T> interval, std::uint64_t lineage)
			: interval_{interval}, lineage_{lineage} {}
	interval_t<T> interval_;
	std::uint64_t lineage_{};
};

/** @brief Retained root-preserving branch that did not reach a certificate. */
template <interval_real T>
class UnresolvedRegion {
 public:
	UnresolvedRegion(UnresolvedRegion const&) = default;
	UnresolvedRegion(UnresolvedRegion&&) noexcept = default;
	auto operator=(UnresolvedRegion const&) -> UnresolvedRegion& = default;
	auto operator=(UnresolvedRegion&&) noexcept -> UnresolvedRegion& = default;

	[[nodiscard]] auto interval() const noexcept -> interval_t<T> const& {
		return interval_;
	}

	[[nodiscard]] auto reason() const noexcept -> UnresolvedReason {
		return reason_;
	}

	[[nodiscard]] auto evidence() const noexcept -> RootEvidence const& {
		return evidence_;
	}

	[[nodiscard]] auto evidence_domains() const noexcept
			-> RootEvidenceDomains<T> const& {
		return evidence_domains_;
	}

	[[nodiscard]] auto provenance() const noexcept
			-> std::vector<ContractorProvenance> const& {
		return provenance_;
	}

	[[nodiscard]] auto lineage() const noexcept -> std::uint64_t {
		return lineage_;
	}

	[[nodiscard]] auto depth() const noexcept -> std::size_t { return depth_; }

	[[nodiscard]] auto iterations() const noexcept -> std::size_t {
		return iterations_;
	}

 private:
	/** @cond INTERNAL */
	friend class root_isolation_detail::RootIsolationFactory;
	/** @endcond */

	UnresolvedRegion(interval_t<T> interval,
	                 UnresolvedReason reason,
	                 RootEvidence evidence,
	                 RootEvidenceDomains<T> evidence_domains,
	                 std::vector<ContractorProvenance> provenance,
	                 std::uint64_t lineage,
	                 std::size_t depth,
	                 std::size_t iterations)
			: interval_{interval},
				reason_{reason},
				evidence_{std::move(evidence)},
				evidence_domains_{std::move(evidence_domains)},
				provenance_{std::move(provenance)},
				lineage_{lineage},
				depth_{depth},
				iterations_{iterations} {}
	interval_t<T> interval_;
	UnresolvedReason reason_;
	RootEvidence evidence_;
	RootEvidenceDomains<T> evidence_domains_;
	std::vector<ContractorProvenance> provenance_;
	std::uint64_t lineage_{};
	std::size_t depth_{};
	std::size_t iterations_{};
};

/** @brief Deterministic counters retained even for partial reports. */
class IsolationStatistics {
 public:
	IsolationStatistics() = default;
	IsolationStatistics(IsolationStatistics const&) = default;
	IsolationStatistics(IsolationStatistics&&) noexcept = default;
	auto operator=(IsolationStatistics const&) -> IsolationStatistics& = default;
	auto operator=(IsolationStatistics&&) noexcept
			-> IsolationStatistics& = default;

	[[nodiscard]] auto work_order() const noexcept
			-> std::vector<std::uint64_t> const& {
		return work_order_;
	}

	[[nodiscard]] auto value_evaluations() const noexcept -> std::size_t {
		return value_evaluations_;
	}

	[[nodiscard]] auto derivative_evaluations() const noexcept -> std::size_t {
		return derivative_evaluations_;
	}

	[[nodiscard]] auto contractor_invocations(
			ContractorProvenance provenance) const noexcept -> std::size_t {
		return contractor_invocations_[provenance_index(provenance)];
	}

	[[nodiscard]] auto contractor_outcomes(
			ContractorProvenance provenance,
			ContractorOutcome outcome) const noexcept -> std::size_t {
		return contractor_outcomes_[provenance_index(provenance)]
															 [outcome_index(outcome)];
	}

	[[nodiscard]] auto contractions() const noexcept -> std::size_t {
		return contractions_;
	}

	[[nodiscard]] auto splits() const noexcept -> std::size_t { return splits_; }

	[[nodiscard]] auto bisections() const noexcept -> std::size_t {
		return bisections_;
	}

	[[nodiscard]] auto range_rejections() const noexcept -> std::size_t {
		return range_rejections_;
	}

	[[nodiscard]] auto queue_budget_exhaustions() const noexcept -> std::size_t {
		return queue_budget_exhaustions_;
	}

	[[nodiscard]] auto maximum_depth() const noexcept -> std::size_t {
		return maximum_depth_;
	}

	[[nodiscard]] auto maximum_queue_size() const noexcept -> std::size_t {
		return maximum_queue_size_;
	}

	[[nodiscard]] auto processed_work() const noexcept -> std::size_t {
		return processed_work_;
	}

	[[nodiscard]] static constexpr auto provenance_index(
			ContractorProvenance provenance) noexcept -> std::size_t {
		switch (provenance) {
			case ContractorProvenance::ExtendedNewton:
				return 0;
			case ContractorProvenance::Krawczyk:
				return 1;
			case ContractorProvenance::ScalarHansenSengupta:
				return 2;
			case ContractorProvenance::VectorHansenSengupta:
				return 3;
		}
		return 0;
	}

	[[nodiscard]] static constexpr auto outcome_index(
			ContractorOutcome outcome) noexcept -> std::size_t {
		switch (outcome) {
			case ContractorOutcome::Rejected:
				return 0;
			case ContractorOutcome::Contracted:
				return 1;
			case ContractorOutcome::Split:
				return 2;
			case ContractorOutcome::Unchanged:
				return 3;
			case ContractorOutcome::CertifiedUnique:
				return 4;
		}
		return 0;
	}

 private:
	/** @cond INTERNAL */
	friend class root_isolation_detail::RootIsolationFactory;
	/** @endcond */

	IsolationStatistics(
			std::vector<std::uint64_t> work_order,
			std::size_t value_evaluations,
			std::size_t derivative_evaluations,
			std::array<std::size_t, 4> contractor_invocations,
			std::array<std::array<std::size_t, 5>, 4> contractor_outcomes,
			std::size_t contractions,
			std::size_t splits,
			std::size_t bisections,
			std::size_t range_rejections,
			std::size_t queue_budget_exhaustions,
			std::size_t maximum_depth,
			std::size_t maximum_queue_size,
			std::size_t processed_work)
			: work_order_{std::move(work_order)},
				value_evaluations_{value_evaluations},
				derivative_evaluations_{derivative_evaluations},
				contractor_invocations_{contractor_invocations},
				contractor_outcomes_{contractor_outcomes},
				contractions_{contractions},
				splits_{splits},
				bisections_{bisections},
				range_rejections_{range_rejections},
				queue_budget_exhaustions_{queue_budget_exhaustions},
				maximum_depth_{maximum_depth},
				maximum_queue_size_{maximum_queue_size},
				processed_work_{processed_work} {}
	std::vector<std::uint64_t> work_order_;
	std::size_t value_evaluations_{};
	std::size_t derivative_evaluations_{};
	std::array<std::size_t, 4> contractor_invocations_{};
	std::array<std::array<std::size_t, 5>, 4> contractor_outcomes_{};
	std::size_t contractions_{};
	std::size_t splits_{};
	std::size_t bisections_{};
	std::size_t range_rejections_{};
	std::size_t queue_budget_exhaustions_{};
	std::size_t maximum_depth_{};
	std::size_t maximum_queue_size_{};
	std::size_t processed_work_{};
};

/** @brief Immutable normalized result of a root-isolation search. */
template <interval_real T>
class RootIsolationReport {
 public:
	RootIsolationReport(RootIsolationReport const&) = default;
	RootIsolationReport(RootIsolationReport&&) noexcept = default;
	auto operator=(RootIsolationReport const&) -> RootIsolationReport& = default;
	auto operator=(RootIsolationReport&&) noexcept
			-> RootIsolationReport& = default;

	[[nodiscard]] auto certified_roots() const noexcept
			-> std::vector<RootEnclosure<T>> const& {
		return certified_roots_;
	}

	[[nodiscard]] auto zero_regions() const noexcept
			-> std::vector<NonIsolatedZeroRegion<T>> const& {
		return zero_regions_;
	}

	[[nodiscard]] auto unresolved_regions() const noexcept
			-> std::vector<UnresolvedRegion<T>> const& {
		return unresolved_regions_;
	}

	[[nodiscard]] auto statistics() const noexcept -> IsolationStatistics const& {
		return statistics_;
	}

	[[nodiscard]] auto termination() const noexcept -> IsolationTermination {
		return termination_;
	}

 private:
	/** @cond INTERNAL */
	friend class root_isolation_detail::RootIsolationFactory;
	/** @endcond */

	RootIsolationReport(std::vector<RootEnclosure<T>> certified_roots,
	                    std::vector<NonIsolatedZeroRegion<T>> zero_regions,
	                    std::vector<UnresolvedRegion<T>> unresolved_regions,
	                    IsolationStatistics statistics)
			: certified_roots_{std::move(certified_roots)},
				zero_regions_{std::move(zero_regions)},
				unresolved_regions_{std::move(unresolved_regions)},
				statistics_{std::move(statistics)},
				termination_{unresolved_regions_.empty()
												 ? IsolationTermination::Complete
												 : IsolationTermination::Partial} {}

	std::vector<RootEnclosure<T>> certified_roots_;
	std::vector<NonIsolatedZeroRegion<T>> zero_regions_;
	std::vector<UnresolvedRegion<T>> unresolved_regions_;
	IsolationStatistics statistics_;
	IsolationTermination termination_;
};

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<Function, T> &&
	         fallible_interval_function<Derivative, T>
[[nodiscard]] auto isolate_roots(interval_t<T> const& domain,
                                 Function function,
                                 Derivative derivative,
                                 RootIsolationConfig<T> const& config = {})
		-> std::expected<RootIsolationReport<T>, CriticalPointError>;

namespace root_isolation_detail {

struct StatisticsAccumulator {
	std::vector<std::uint64_t> work_order;
	std::size_t value_evaluations{};
	std::size_t derivative_evaluations{};
	std::array<std::size_t, 4> contractor_invocations{};
	std::array<std::array<std::size_t, 5>, 4> contractor_outcomes{};
	std::size_t contractions{};
	std::size_t splits{};
	std::size_t bisections{};
	std::size_t range_rejections{};
	std::size_t queue_budget_exhaustions{};
	std::size_t maximum_depth{};
	std::size_t maximum_queue_size{};
	std::size_t processed_work{};
};

template <interval_real T>
struct WorkItem {
	interval_t<T> interval;
	RootEvidence evidence;
	RootEvidenceDomains<T> evidence_domains;
	std::vector<ContractorProvenance> provenance;
	std::uint64_t lineage{1};
	std::size_t depth{};
	std::size_t iterations{};
};

[[nodiscard]] inline auto checked_increment(std::size_t& value)
		-> std::expected<void, CriticalPointError> {
	if (value == std::numeric_limits<std::size_t>::max()) {
		return std::unexpected(CriticalPointError::ArithmeticInvariantFailure);
	}
	++value;
	return {};
}

class LineageAllocator final {
 public:
	/** Reserve one deterministic contiguous batch in child-image order. */
	[[nodiscard]] auto reserve(std::size_t count)
			-> std::optional<std::uint64_t> {
		if (count == 0 || !next_ ||
		    count - 1 > std::numeric_limits<std::uint64_t>::max() - *next_) {
			return std::nullopt;
		}
		auto const first = *next_;
		auto const last = first + static_cast<std::uint64_t>(count - 1);
		if (last == std::numeric_limits<std::uint64_t>::max()) {
			next_.reset();
		} else {
			next_ = last + 1;
		}
		return first;
	}

 private:
	std::optional<std::uint64_t> next_{std::uint64_t{2}};
};

template <interval_real T>
[[nodiscard]] auto work_less(WorkItem<T> const& lhs, WorkItem<T> const& rhs)
		-> bool {
	auto const lhs_width = qi::width(lhs.interval);
	auto const rhs_width = qi::width(rhs.interval);
	if (lhs_width != rhs_width) {
		return lhs_width < rhs_width;
	}
	if (lhs.interval.lower_unchecked() != rhs.interval.lower_unchecked()) {
		return lhs.interval.lower_unchecked() < rhs.interval.lower_unchecked();
	}
	return lhs.lineage < rhs.lineage;
}

[[nodiscard]] inline auto queue_has_capacity(std::size_t current,
                                             std::size_t additional,
                                             std::size_t capacity) -> bool {
	return current <= capacity && additional <= capacity - current;
}

}  // namespace root_isolation_detail

/**
 * @brief Isolate every root of a shared-C1 scalar callback on a finite domain.
 *
 * @pre `function` and `derivative` enclose the same continuously
 * differentiable scalar function and its derivative on every input interval.
 */
namespace root_isolation_detail {

/** @cond INTERNAL */
/** Checked invariant-preserving root-isolation entrypoint. */
class RootIsolationFactory final {
 public:
	inline static constexpr auto run =
			[]<interval_real T, typename Function, typename Derivative>(
					interval_t<T> const& domain,
					Function function,
					Derivative derivative,
					RootIsolationConfig<T> const& config)
			-> std::expected<RootIsolationReport<T>, CriticalPointError>
		requires fallible_interval_function<Function, T> &&
		         fallible_interval_function<Derivative, T>
	{
		using namespace root_isolation_detail;
		using result_type =
				std::expected<RootIsolationReport<T>, CriticalPointError>;

		if (domain.is_empty() || !std::isfinite(domain.lower_unchecked()) ||
		    !std::isfinite(domain.upper_unchecked())) {
			return std::unexpected(CriticalPointError::InvalidDomain);
		}

		auto const make_evidence =
				[](std::optional<RootExistenceEvidence> existence,
				   std::optional<RootUniquenessEvidence> uniqueness) -> RootEvidence {
			return RootEvidence{existence, uniqueness};
		};
		auto const make_evidence_domains =
				[](std::optional<interval_t<T>> existence,
				   std::optional<interval_t<T>> uniqueness) -> RootEvidenceDomains<T> {
			return RootEvidenceDomains<T>{existence, uniqueness};
		};
		auto const make_root = [](interval_t<T> interval, RootEvidence evidence,
		                          RootEvidenceDomains<T> evidence_domains,
		                          std::vector<ContractorProvenance> provenance,
		                          bool target_width_reached,
		                          std::uint64_t lineage) -> RootEnclosure<T> {
			return RootEnclosure<T>{interval,
			                        std::move(evidence),
			                        std::move(evidence_domains),
			                        std::move(provenance),
			                        target_width_reached,
			                        lineage};
		};
		auto const make_zero_region =
				[](interval_t<T> interval,
				   std::uint64_t lineage) -> NonIsolatedZeroRegion<T> {
			return NonIsolatedZeroRegion<T>{interval, lineage};
		};
		auto const make_unresolved =
				[](interval_t<T> interval, UnresolvedReason reason,
				   RootEvidence evidence, RootEvidenceDomains<T> evidence_domains,
				   std::vector<ContractorProvenance> provenance, std::uint64_t lineage,
				   std::size_t depth, std::size_t iterations) -> UnresolvedRegion<T> {
			return UnresolvedRegion<T>{interval,
			                           reason,
			                           std::move(evidence),
			                           std::move(evidence_domains),
			                           std::move(provenance),
			                           lineage,
			                           depth,
			                           iterations};
		};
		auto const make_statistics = [](StatisticsAccumulator accumulator) {
			return IsolationStatistics{std::move(accumulator.work_order),
			                           accumulator.value_evaluations,
			                           accumulator.derivative_evaluations,
			                           accumulator.contractor_invocations,
			                           accumulator.contractor_outcomes,
			                           accumulator.contractions,
			                           accumulator.splits,
			                           accumulator.bisections,
			                           accumulator.range_rejections,
			                           accumulator.queue_budget_exhaustions,
			                           accumulator.maximum_depth,
			                           accumulator.maximum_queue_size,
			                           accumulator.processed_work};
		};
		auto const merge_evidence =
				[&](RootEvidence const& retained,
				    RootEvidenceDomains<T> const& retained_domains,
				    RootEvidence const& incoming,
				    RootEvidenceDomains<T> const& incoming_domains)
				-> std::pair<RootEvidence, RootEvidenceDomains<T>> {
			auto existence = retained.existence();
			auto existence_domain = retained_domains.existence();
			if (root_evidence_detail::prefer_incoming(existence, existence_domain,
			                                          incoming.existence(),
			                                          incoming_domains.existence())) {
				existence = incoming.existence();
				existence_domain = incoming_domains.existence();
			}

			auto uniqueness = retained.uniqueness();
			auto uniqueness_domain = retained_domains.uniqueness();
			if (root_evidence_detail::prefer_incoming(
							uniqueness, uniqueness_domain, incoming.uniqueness(),
							incoming_domains.uniqueness())) {
				uniqueness = incoming.uniqueness();
				uniqueness_domain = incoming_domains.uniqueness();
			}
			return {make_evidence(existence, uniqueness),
			        make_evidence_domains(existence_domain, uniqueness_domain)};
		};
		auto const make_report =
				[&](std::vector<RootEnclosure<T>> certified_roots,
				    std::vector<NonIsolatedZeroRegion<T>> zero_regions,
				    std::vector<UnresolvedRegion<T>> unresolved_regions,
				    IsolationStatistics statistics) -> RootIsolationReport<T> {
			auto const less = [](auto const& lhs, auto const& rhs) {
				if (lhs.interval().lower_unchecked() !=
				    rhs.interval().lower_unchecked()) {
					return lhs.interval().lower_unchecked() <
					       rhs.interval().lower_unchecked();
				}
				if (lhs.interval().upper_unchecked() !=
				    rhs.interval().upper_unchecked()) {
					return lhs.interval().upper_unchecked() <
					       rhs.interval().upper_unchecked();
				}
				return lhs.lineage() < rhs.lineage();
			};
			std::ranges::sort(certified_roots, less);
			std::ranges::sort(zero_regions, less);
			std::ranges::sort(unresolved_regions, less);

			auto canonical_roots = std::vector<RootEnclosure<T>>{};
			canonical_roots.reserve(certified_roots.size());
			for (auto& root : certified_roots) {
				auto const& witness = root.evidence_domains().existence();
				auto duplicate = canonical_roots.end();
				if (witness && witness->singleton()) {
					duplicate =
							std::ranges::find_if(canonical_roots, [&](auto const& other) {
								auto const& other_witness =
										other.evidence_domains().existence();
								return other_witness && other_witness->singleton() &&
								       qi::same_interval(*witness, *other_witness) &&
								       root.interval().contains(*witness) &&
								       other.interval().contains(*witness);
							});
				}
				if (duplicate == canonical_roots.end()) {
					canonical_roots.push_back(std::move(root));
					continue;
				}

				auto provenance = duplicate->provenance();
				for (auto const contractor : root.provenance()) {
					if (std::ranges::find(provenance, contractor) == provenance.end()) {
						provenance.push_back(contractor);
					}
				}
				auto const exact_intersection =
						qi::intersection(duplicate->interval(), root.interval());
				auto const target_width_reached =
						duplicate->target_width_reached() || root.target_width_reached();
				auto const [combined_evidence, combined_domains] =
						merge_evidence(duplicate->evidence(), duplicate->evidence_domains(),
						               root.evidence(), root.evidence_domains());
				*duplicate =
						make_root(exact_intersection, combined_evidence, combined_domains,
						          std::move(provenance), target_width_reached,
						          std::min(duplicate->lineage(), root.lineage()));
			}
			return RootIsolationReport<T>{
					std::move(canonical_roots), std::move(zero_regions),
					std::move(unresolved_regions), std::move(statistics)};
		};
		auto const exact_zero_image = [](interval_t<T> const& image) {
			return !image.is_empty() && image.lower_unchecked() == T{} &&
			       image.upper_unchecked() == T{};
		};
		auto const validate_child_batch =
				[](WorkItem<T> const& parent,
				   std::size_t child_count) -> std::expected<void, CriticalPointError> {
			if (parent.depth == std::numeric_limits<std::size_t>::max() ||
			    parent.iterations == std::numeric_limits<std::size_t>::max() ||
			    child_count == 0) {
				return std::unexpected(CriticalPointError::ArithmeticInvariantFailure);
			}
			return {};
		};
		auto const make_child = [&](WorkItem<T> const& parent,
		                            interval_t<T> const& image,
		                            std::uint64_t lineage, std::size_t image_count,
		                            RootEvidence const& evidence,
		                            RootEvidenceDomains<T> const& evidence_domains,
		                            std::optional<ContractorProvenance> provenance)
				-> std::expected<WorkItem<T>, CriticalPointError> {
			auto localized_existence = evidence.existence();
			auto localized_existence_domain = evidence_domains.existence();
			if (image_count > 1 && (!localized_existence_domain ||
			                        !localized_existence_domain->singleton() ||
			                        !image.contains(*localized_existence_domain))) {
				localized_existence.reset();
				localized_existence_domain.reset();
			}
			auto history = parent.provenance;
			if (provenance) {
				history.push_back(*provenance);
			}
			return WorkItem<T>{
					image,
					make_evidence(localized_existence, evidence.uniqueness()),
					make_evidence_domains(localized_existence_domain,
					                      evidence_domains.uniqueness()),
					std::move(history),
					lineage,
					parent.depth + 1,
					parent.iterations + 1};
		};
		auto const append_unresolved = [&](std::vector<UnresolvedRegion<T>>& output,
		                                   std::vector<WorkItem<T>> items,
		                                   UnresolvedReason reason) {
			for (auto& item : items) {
				output.push_back(make_unresolved(
						item.interval, reason, std::move(item.evidence),
						std::move(item.evidence_domains), std::move(item.provenance),
						item.lineage, item.depth, item.iterations));
			}
		};
		auto const append_children =
				[&](std::vector<WorkItem<T>>& destination, WorkItem<T> const& parent,
				    auto const& images, RootEvidence const& evidence,
				    RootEvidenceDomains<T> const& evidence_domains,
				    std::optional<ContractorProvenance> provenance,
				    LineageAllocator& lineages)
				-> std::expected<bool, CriticalPointError> {
			if (auto valid = validate_child_batch(parent, images.size()); !valid) {
				return std::unexpected(valid.error());
			}
			auto const first_lineage = lineages.reserve(images.size());
			if (!first_lineage) {
				return false;
			}
			std::size_t index = 0;
			for (auto const& image : images) {
				auto child =
						make_child(parent, image, *first_lineage + index, images.size(),
						           evidence, evidence_domains, provenance);
				if (!child) {
					return std::unexpected(child.error());
				}
				destination.push_back(std::move(*child));
				++index;
			}
			return true;
		};
		auto const append_unresolved_children =
				[&](std::vector<UnresolvedRegion<T>>& destination,
				    WorkItem<T> const& parent, auto const& images,
				    RootEvidence const& evidence,
				    RootEvidenceDomains<T> const& evidence_domains,
				    std::optional<ContractorProvenance> provenance,
				    UnresolvedReason reason, LineageAllocator& lineages)
				-> std::expected<bool, CriticalPointError> {
			if (auto valid = validate_child_batch(parent, images.size()); !valid) {
				return std::unexpected(valid.error());
			}
			auto const first_lineage = lineages.reserve(images.size());
			if (!first_lineage) {
				return false;
			}
			std::size_t index = 0;
			for (auto const& image : images) {
				auto child =
						make_child(parent, image, *first_lineage + index, images.size(),
						           evidence, evidence_domains, provenance);
				if (!child) {
					return std::unexpected(child.error());
				}
				destination.push_back(make_unresolved(
						child->interval, reason, std::move(child->evidence),
						std::move(child->evidence_domains), std::move(child->provenance),
						child->lineage, child->depth, child->iterations));
				++index;
			}
			return true;
		};

		auto statistics = StatisticsAccumulator{};
		auto roots = std::vector<RootEnclosure<T>>{};
		auto zero_regions = std::vector<NonIsolatedZeroRegion<T>>{};
		auto unresolved = std::vector<UnresolvedRegion<T>>{};
		auto work = std::vector<WorkItem<T>>{{domain, {}, {}, {}, 1, 0, 0}};
		auto lineages = LineageAllocator{};
		statistics.maximum_queue_size = 1;

		auto finish = [&]() -> result_type {
			return make_report(std::move(roots), std::move(zero_regions),
			                   std::move(unresolved),
			                   make_statistics(std::move(statistics)));
		};
		auto exhaust = [&](UnresolvedReason reason,
		                   std::optional<WorkItem<T>> current =
		                       std::nullopt) -> result_type {
			if (current) {
				work.push_back(std::move(*current));
			}
			append_unresolved(unresolved, std::move(work), reason);
			work.clear();
			return finish();
		};

		if (config.max_work_items() == 0) {
			return exhaust(UnresolvedReason::WorkBudget);
		}
		if (config.max_depth() == 0) {
			return exhaust(UnresolvedReason::DepthBudget);
		}
		if (config.max_iterations() == 0) {
			return exhaust(UnresolvedReason::IterationBudget);
		}
		if (config.max_queue_size() == 0) {
			return exhaust(UnresolvedReason::QueueBudget);
		}

		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(CriticalPointError::DirectedRoundingFailure);
		}

		auto counted_function =
				[&](interval_t<T> const& value) -> ContractorEvaluation<T> {
			if (auto increment = checked_increment(statistics.value_evaluations);
			    !increment) {
				return std::unexpected(increment.error());
			}
			return std::invoke(function, value).and_then([](auto image) {
				if (image.is_empty() || !std::isfinite(image.lower_unchecked()) ||
				    !std::isfinite(image.upper_unchecked())) {
					return ContractorEvaluation<T>{
							std::unexpected(CriticalPointError::CallbackFailure)};
				}
				return ContractorEvaluation<T>{image};
			});
		};
		auto counted_derivative =
				[&](interval_t<T> const& value) -> ContractorEvaluation<T> {
			if (auto increment = checked_increment(statistics.derivative_evaluations);
			    !increment) {
				return std::unexpected(increment.error());
			}
			return std::invoke(derivative, value).and_then([](auto image) {
				if (image.is_empty() || !std::isfinite(image.lower_unchecked()) ||
				    !std::isfinite(image.upper_unchecked())) {
					return ContractorEvaluation<T>{
							std::unexpected(CriticalPointError::CallbackFailure)};
				}
				return ContractorEvaluation<T>{image};
			});
		};

		auto record_contractor = [&](ContractorProvenance provenance,
		                             ContractorOutcome outcome)
				-> std::expected<void, CriticalPointError> {
			auto const provenance_slot =
					IsolationStatistics::provenance_index(provenance);
			auto const outcome_slot = IsolationStatistics::outcome_index(outcome);
			if (auto increment = checked_increment(
							statistics.contractor_invocations[provenance_slot]);
			    !increment) {
				return increment;
			}
			return checked_increment(
					statistics.contractor_outcomes[provenance_slot][outcome_slot]);
		};

		while (!work.empty()) {
			if (statistics.processed_work >= config.max_work_items()) {
				return exhaust(UnresolvedReason::WorkBudget);
			}

			auto const next = std::ranges::min_element(work, work_less<T>);
			auto current = std::move(*next);
			work.erase(next);
			if (current.depth >= config.max_depth()) {
				return exhaust(UnresolvedReason::DepthBudget, std::move(current));
			}
			if (current.iterations >= config.max_iterations()) {
				return exhaust(UnresolvedReason::IterationBudget, std::move(current));
			}
			if (auto increment = checked_increment(statistics.processed_work);
			    !increment) {
				return std::unexpected(increment.error());
			}
			statistics.work_order.push_back(current.lineage);
			statistics.maximum_depth =
					std::max(statistics.maximum_depth, current.depth);

			auto range = counted_function(current.interval);
			if (!range) {
				return std::unexpected(range.error());
			}
			if (exact_zero_image(*range)) {
				zero_regions.push_back(
						make_zero_region(current.interval, current.lineage));
				continue;
			}
			if (!qi::zero_in(*range)) {
				if (auto increment = checked_increment(statistics.range_rejections);
				    !increment) {
					return std::unexpected(increment.error());
				}
				continue;
			}

			auto apply = [&](auto result, ContractorProvenance provenance)
					-> std::expected<ContractorResult<T>, CriticalPointError> {
				if (!result) {
					return std::unexpected(result.error());
				}
				if (auto recorded = record_contractor(provenance, result->outcome());
				    !recorded) {
					return std::unexpected(recorded.error());
				}
				return std::move(*result);
			};

			auto process_result =
					[&](ContractorResult<T> result,
					    interval_t<T> const& contractor_parent,
					    T contractor_center) -> std::expected<bool, CriticalPointError> {
				auto const provenance = result.contractor();
				auto existence_domain = std::optional<interval_t<T>>{};
				if (result.evidence().existence()) {
					switch (*result.evidence().existence()) {
						case RootExistenceEvidence::ExactPointRoot:
							existence_domain = interval_t<T>::point(contractor_center);
							break;
						case RootExistenceEvidence::ExactEndpointRoot: {
							auto const left_point =
									interval_t<T>::point(contractor_parent.lower_unchecked());
							auto const right_point =
									interval_t<T>::point(contractor_parent.upper_unchecked());
							auto left_image = counted_function(left_point);
							if (!left_image) {
								return std::unexpected(left_image.error());
							}
							auto right_image = counted_function(right_point);
							if (!right_image) {
								return std::unexpected(right_image.error());
							}
							auto const left_exact = exact_zero_image(*left_image);
							auto const right_exact = exact_zero_image(*right_image);
							if (left_exact != right_exact) {
								existence_domain = left_exact ? left_point : right_point;
							} else {
								existence_domain = contractor_parent;
							}
							break;
						}
						case RootExistenceEvidence::EndpointSignChange:
						case RootExistenceEvidence::StrictContractorInclusion:
							existence_domain = contractor_parent;
							break;
					}
				}
				auto uniqueness_domain = result.evidence().uniqueness()
				                             ? std::optional{contractor_parent}
				                             : std::nullopt;
				auto const incoming_domains =
						make_evidence_domains(existence_domain, uniqueness_domain);
				auto const [combined_evidence, combined_domains] =
						merge_evidence(current.evidence, current.evidence_domains,
						               result.evidence(), incoming_domains);
				if (result.outcome() == ContractorOutcome::Rejected) {
					return false;
				}
				if (result.images().size() > 1) {
					if (auto increment = checked_increment(statistics.splits);
					    !increment) {
						return std::unexpected(increment.error());
					}
					if (!queue_has_capacity(work.size(), result.images().size(),
					                        config.max_queue_size())) {
						if (auto valid =
						        validate_child_batch(current, result.images().size());
						    !valid) {
							return std::unexpected(valid.error());
						}
						if (auto increment =
						        checked_increment(statistics.queue_budget_exhaustions);
						    !increment) {
							return std::unexpected(increment.error());
						}
						append_unresolved(unresolved, std::move(work),
						                  UnresolvedReason::QueueBudget);
						work.clear();
						auto appended = append_unresolved_children(
								unresolved, current, result.images(), combined_evidence,
								combined_domains, provenance, UnresolvedReason::QueueBudget,
								lineages);
						if (!appended) {
							return std::unexpected(appended.error());
						}
						if (!*appended) {
							current.evidence = combined_evidence;
							current.evidence_domains = combined_domains;
							current.provenance.push_back(provenance);
							unresolved.push_back(make_unresolved(
									current.interval, UnresolvedReason::QueueBudget,
									std::move(current.evidence),
									std::move(current.evidence_domains),
									std::move(current.provenance), current.lineage, current.depth,
									current.iterations));
						}
						return true;
					}
					auto children = std::vector<WorkItem<T>>{};
					children.reserve(result.images().size());
					auto appended = append_children(children, current, result.images(),
					                                combined_evidence, combined_domains,
					                                provenance, lineages);
					if (!appended) {
						return std::unexpected(appended.error());
					}
					if (!*appended) {
						current.evidence = combined_evidence;
						current.evidence_domains = combined_domains;
						current.provenance.push_back(provenance);
						work.push_back(std::move(current));
						append_unresolved(unresolved, std::move(work),
						                  UnresolvedReason::WorkBudget);
						work.clear();
						return true;
					}
					work.insert(work.end(), std::make_move_iterator(children.begin()),
					            std::make_move_iterator(children.end()));
					statistics.maximum_queue_size =
							std::max(statistics.maximum_queue_size, work.size());
					return true;
				}
				if (result.images().empty()) {
					return std::unexpected(
							CriticalPointError::ArithmeticInvariantFailure);
				}
				auto const& image = *result.images().begin();
				if (!qi::same_interval(image, current.interval)) {
					if (auto increment = checked_increment(statistics.contractions);
					    !increment) {
						return std::unexpected(increment.error());
					}
				}
				current.interval = image;
				current.evidence = combined_evidence;
				current.evidence_domains = combined_domains;
				current.provenance.push_back(provenance);
				return true;
			};

			auto const extended_parent = current.interval;
			auto const extended_center = qi::midpoint(current.interval);
			auto extended_result = apply(contractor_detail::extended_newton(
																			 current.interval, extended_center,
																			 counted_function, counted_derivative),
			                             ContractorProvenance::ExtendedNewton);
			if (!extended_result) {
				return std::unexpected(extended_result.error());
			}
			auto const extended_split = extended_result->images().size() > 1;
			auto extended_live = process_result(std::move(*extended_result),
			                                    extended_parent, extended_center);
			if (!extended_live) {
				return std::unexpected(extended_live.error());
			}
			if (!*extended_live) {
				continue;
			}
			if (extended_split) {
				continue;
			}

			auto center_derivative = counted_derivative(
					interval_t<T>::point(qi::midpoint(current.interval)));
			if (!center_derivative) {
				return std::unexpected(center_derivative.error());
			}
			auto const derivative_midpoint = qi::midpoint(*center_derivative);
			auto const preconditioner =
					std::isfinite(derivative_midpoint) && derivative_midpoint != T{}
			        ? T{1} / derivative_midpoint
			        : T{};
			auto const krawczyk_parent = current.interval;
			auto const krawczyk_center = qi::midpoint(current.interval);
			auto krawczyk_result =
					apply(contractor_detail::krawczyk(current.interval, krawczyk_center,
					                                  counted_function,
					                                  counted_derivative, preconditioner),
					      ContractorProvenance::Krawczyk);
			if (!krawczyk_result) {
				return std::unexpected(krawczyk_result.error());
			}
			auto const krawczyk_split = krawczyk_result->images().size() > 1;
			auto krawczyk_live = process_result(std::move(*krawczyk_result),
			                                    krawczyk_parent, krawczyk_center);
			if (!krawczyk_live) {
				return std::unexpected(krawczyk_live.error());
			}
			if (!*krawczyk_live) {
				continue;
			}
			if (krawczyk_split) {
				continue;
			}

			auto const hansen_parent = current.interval;
			auto const hansen_center = qi::midpoint(current.interval);
			auto hansen_result = apply(contractor_detail::scalar_hansen_sengupta(
																		 current.interval, hansen_center,
																		 counted_function, counted_derivative),
			                           ContractorProvenance::ScalarHansenSengupta);
			if (!hansen_result) {
				return std::unexpected(hansen_result.error());
			}
			auto const hansen_split = hansen_result->images().size() > 1;
			auto hansen_live = process_result(std::move(*hansen_result),
			                                  hansen_parent, hansen_center);
			if (!hansen_live) {
				return std::unexpected(hansen_live.error());
			}
			if (!*hansen_live) {
				continue;
			}
			if (hansen_split) {
				continue;
			}

			auto const target_reached =
					qi::width(current.interval) <= config.target_width();
			if (current.evidence.existence() && current.evidence.uniqueness()) {
				roots.push_back(make_root(current.interval, std::move(current.evidence),
				                          std::move(current.evidence_domains),
				                          std::move(current.provenance), target_reached,
				                          current.lineage));
				continue;
			}
			if (current.interval.singleton()) {
				unresolved.push_back(make_unresolved(
						current.interval, UnresolvedReason::PrecisionStall,
						std::move(current.evidence), std::move(current.evidence_domains),
						std::move(current.provenance), current.lineage, current.depth,
						current.iterations));
				continue;
			}
			if (target_reached) {
				unresolved.push_back(make_unresolved(
						current.interval, UnresolvedReason::TargetWidthWithoutCertificate,
						std::move(current.evidence), std::move(current.evidence_domains),
						std::move(current.provenance), current.lineage, current.depth,
						current.iterations));
				continue;
			}

			auto const [left, right] = qi::bisect(current.interval);
			if (qi::same_interval(left, current.interval) ||
			    qi::same_interval(right, current.interval)) {
				unresolved.push_back(make_unresolved(
						current.interval, UnresolvedReason::PrecisionStall,
						std::move(current.evidence), std::move(current.evidence_domains),
						std::move(current.provenance), current.lineage, current.depth,
						current.iterations));
				continue;
			}
			if (auto increment = checked_increment(statistics.bisections);
			    !increment) {
				return std::unexpected(increment.error());
			}
			auto const images = std::array<interval_t<T>, 2>{left, right};
			if (!queue_has_capacity(work.size(), images.size(),
			                        config.max_queue_size())) {
				if (auto valid = validate_child_batch(current, images.size()); !valid) {
					return std::unexpected(valid.error());
				}
				if (auto increment =
				        checked_increment(statistics.queue_budget_exhaustions);
				    !increment) {
					return std::unexpected(increment.error());
				}
				append_unresolved(unresolved, std::move(work),
				                  UnresolvedReason::QueueBudget);
				work.clear();
				auto appended = append_unresolved_children(
						unresolved, current, images, current.evidence,
						current.evidence_domains, std::nullopt,
						UnresolvedReason::QueueBudget, lineages);
				if (!appended) {
					return std::unexpected(appended.error());
				}
				if (!*appended) {
					unresolved.push_back(make_unresolved(
							current.interval, UnresolvedReason::QueueBudget,
							std::move(current.evidence), std::move(current.evidence_domains),
							std::move(current.provenance), current.lineage, current.depth,
							current.iterations));
				}
				break;
			}
			auto children = std::vector<WorkItem<T>>{};
			children.reserve(images.size());
			auto appended =
					append_children(children, current, images, current.evidence,
					                current.evidence_domains, std::nullopt, lineages);
			if (!appended) {
				return std::unexpected(appended.error());
			}
			if (!*appended) {
				return exhaust(UnresolvedReason::WorkBudget, std::move(current));
			}
			work.insert(work.end(), std::make_move_iterator(children.begin()),
			            std::make_move_iterator(children.end()));
			statistics.maximum_queue_size =
					std::max(statistics.maximum_queue_size, work.size());
		}

		return finish();
	};

 private:
	RootIsolationFactory() = delete;
};
/** @endcond */

}  // namespace root_isolation_detail

template <interval_real T, typename Function, typename Derivative>
	requires fallible_interval_function<Function, T> &&
	         fallible_interval_function<Derivative, T>
[[nodiscard]] auto isolate_roots(interval_t<T> const& domain,
                                 Function function,
                                 Derivative derivative,
                                 RootIsolationConfig<T> const& config)
		-> std::expected<RootIsolationReport<T>, CriticalPointError> {
	return root_isolation_detail::RootIsolationFactory::run(
			domain, std::move(function), std::move(derivative), config);
}

}  // namespace qsp_tools::critical_point
