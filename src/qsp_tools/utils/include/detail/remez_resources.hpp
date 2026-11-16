#pragma once

#include "remez.hpp"

/** @cond INTERNAL */
namespace qsp_tools::remez::detail {

// All terms propagate overflow, including terms subsequently multiplied by
// zero.
struct ResourceSize final {
	std::optional<std::size_t> value;
	constexpr ResourceSize(std::size_t count) : value{count} {}
	constexpr explicit ResourceSize(std::optional<std::size_t> count)
			: value{count} {}
	friend constexpr auto operator+(ResourceSize left, ResourceSize right)
			-> ResourceSize {
		return ResourceSize{left.value && right.value
														? checked_size_sum(*left.value, *right.value)
														: std::nullopt};
	}
	friend constexpr auto operator*(ResourceSize left, ResourceSize right)
			-> ResourceSize {
		return ResourceSize{left.value && right.value
														? checked_size_product(*left.value, *right.value)
														: std::nullopt};
	}
};

struct RemezResourcePlan final {
	std::size_t planned_work_units{};
	std::size_t report_payload_bytes{};
	std::size_t producer_peak_payload_bytes{};
	std::size_t alternation_workspace_bytes{};
};

struct RemezReportResourcePlan final {
	AlternationSystemResources alternation;
	std::size_t processed_regions{};
	std::size_t terminal_regions{};
	std::size_t provenance_per_region{};
	std::size_t report_payload_bytes{};
};

// A report retains only the final iteration's evidence. Its storage does not
// depend on the outer iteration allowance or on the full producer work/peak.
// Keep the constructor's existing alternation-workspace admission unchanged.
template <critical_point::interval_real Real>
[[nodiscard]] auto plan_remez_report_resources(int degree,
                                               RemezConfig<Real> const& config)
		-> std::expected<RemezReportResourcePlan, RemezFailure> {
	auto admitted = admit_alternation_system<Real>(degree, config);
	if (!admitted) {
		return std::unexpected(admitted.error());
	}
	using Size = ResourceSize;
	using Witness = AlternationWitness<Real>;
	using Root = critical_point::RootEnclosure<Real>;
	using Zero = critical_point::NonIsolatedZeroRegion<Real>;
	using Unresolved = critical_point::UnresolvedRegion<Real>;
	using Provenance = critical_point::ContractorProvenance;
	auto const& isolation = config.root_isolation();
	auto const processed = isolation.max_depth() == 0 ||
	                               isolation.max_iterations() == 0 ||
	                               isolation.max_queue_size() == 0
	                           ? std::size_t{}
	                           : isolation.max_work_items();
	auto const n = Size{admitted->reference_count};
	auto const p = Size{admitted->reference_count - 1U};
	auto const k = Size{processed};
	// Each processed branch produces at most two children. Exhaustion drains
	// the remaining branches, so all terminal report regions together <= K+1.
	auto const leaves = k + 1U;
	// Three contractor tags per ancestry stage; canonical merging can add
	// at most the three missing tag kinds to a copied history.
	auto const history = Size{3} * std::min({processed, isolation.max_depth(),
	                                         isolation.max_iterations()}) +
	                     3U;
	auto const report =
			Size{sizeof(RemezReport<Real>)} + p * sizeof(Real) + n * sizeof(Witness) +
			leaves * std::max({sizeof(Root), sizeof(Zero), sizeof(Unresolved)}) +
			leaves * history * sizeof(Provenance) + k * sizeof(std::uint64_t);
	if (!report.value) {
		return std::unexpected(RemezFailure::ResourceOverflow);
	}
	return RemezReportResourcePlan{*admitted, processed, *leaves.value,
	                               *history.value, *report.value};
}

// Conservative sum of component lifetime maxima. Vector payload includes
// old/new live elements during growth, but not unused capacity, allocator
// bookkeeping, callback/runtime storage, or additional opaque backend scratch.
// This is a logical payload bound, not an allocation/RSS limit. Known Eigen QR
// factor/permutation arrays and solve RHS temporaries are explicitly included.
template <critical_point::interval_real Real>
[[nodiscard]] auto plan_remez_resources(int degree,
                                        RemezConfig<Real> const& config)
		-> std::expected<RemezResourcePlan, RemezFailure> {
	auto report = plan_remez_report_resources<Real>(degree, config);
	if (!report) {
		return std::unexpected(report.error());
	}
	using Size = ResourceSize;
	using Matrix = Eigen::Matrix<Real, Eigen::Dynamic, Eigen::Dynamic>;
	using Vector = Eigen::VectorX<Real>;
	using QR = Eigen::ColPivHouseholderQR<Matrix>;
	using Witness = AlternationWitness<Real>;
	using Root = critical_point::RootEnclosure<Real>;
	using Zero = critical_point::NonIsolatedZeroRegion<Real>;
	using Unresolved = critical_point::UnresolvedRegion<Real>;
	using Item = critical_point::root_isolation_detail::WorkItem<Real>;
	using Provenance = critical_point::ContractorProvenance;
	auto const n = Size{report->alternation.reference_count};
	auto const p = Size{report->alternation.reference_count - 1U};
	auto const k = Size{report->processed_regions};
	auto const leaves = Size{report->terminal_regions};
	auto const history = Size{report->provenance_per_region};
	auto const queue = Size{std::min(
			std::max(config.root_isolation().max_queue_size(), std::size_t{1}),
			report->terminal_regions)};
	auto const grid = Size{config.exchange_grid_size()};
	auto const boundaries = Size{2} * leaves + 2U;
	auto const candidates = Size{3} * leaves + grid + 1U;
	auto const exchange = candidates + n + 1U;
	auto const vector_bytes = []<typename T>(Size count) {
		return Size{sizeof(std::vector<T>)} + Size{2} * count * sizeof(T);
	};
	auto const owners =
			Size{sizeof(RemezReport<Real>)} +
			Size{4} * sizeof(RemezPolynomial<Real>) + sizeof(Matrix) +
			Size{13} * sizeof(Vector) + sizeof(QR) +
			sizeof(critical_point::RootIsolationReport<Real>) +
			sizeof(critical_point::root_isolation_detail::StatisticsAccumulator);
	// Input and QR matrices; RHS, five lazy solve outputs, residual/product,
	// four QR arrays and five solve-RHS copies; five live polynomial copies.
	auto const numerical =
			(Size{2} * n * n + Size{17} * n + Size{5} * p) * sizeof(Real) +
			Size{2} * n * sizeof(typename QR::PermutationIndex);
	auto const scalars = Size{2} * vector_bytes.template operator()<Real>(n) +
	                     vector_bytes.template operator()<Real>(n + 1U) +
	                     vector_bytes.template operator()<Real>(boundaries);
	auto const witnesses =
			vector_bytes.template operator()<Witness>(candidates + n) +
			Size{2} * vector_bytes.template operator()<Witness>(n) +
			Size{3} * vector_bytes.template operator()<Witness>(exchange);
	auto const roots = vector_bytes.template operator()<Item>(queue) +
	                   vector_bytes.template operator()<Item>(Size{2}) +
	                   Size{2} * sizeof(Item) +
	                   Size{2} * vector_bytes.template operator()<Root>(k) +
	                   vector_bytes.template operator()<Zero>(k) +
	                   vector_bytes.template operator()<Unresolved>(leaves) +
	                   vector_bytes.template operator()<std::uint64_t>(k);
	auto const histories = Size{2} * (queue + Size{2} * k + leaves + 5U) *
	                       history * sizeof(Provenance);
	auto const contractors =
			Size{6} *
			vector_bytes.template operator()<critical_point::interval_t<Real>>(
					Size{2});
	auto const peak = owners + numerical + scalars + witnesses + roots +
	                  histories + contractors;

	// Prepaid logical tariffs: one dispatch/recurrence/element visit, n^3 per
	// QR, n^2 per backsolve, and s^2 for ordering s items. These are not measured
	// FLOPs, comparison counts, time, or a bound on user-callback runtime.
	// Root isolation performs <=19 first +4 second derivative dispatches/item.
	auto const error_calls =
			Size{2} * n + Size{7} * leaves + Size{2} * grid + 6U + Size{23} * k;
	auto const dense = n * n * n + Size{5} * n * n;
	auto const solve = Size{4} * n * n + n * p + Size{11} * n + Size{6} * p + 1U;
	auto const root_queue = Size{2} * (k + 1U) * queue + Size{2} * k * queue;
	auto const root_growth = Size{3} * k * k + leaves * leaves;
	auto const root_ordering = Size{2} * k * k + leaves * leaves;
	auto const provenance =
			Size{7} * k * history + k * (history * history + Size{4} * history);
	auto const root_visits = Size{8} * k + Size{2} * leaves + 1U;
	auto const evidence = candidates + leaves + Size{3} * boundaries +
	                      Size{config.exchange_grid_size() - 1U} +
	                      candidates * candidates +
	                      Size{2} * boundaries * boundaries;
	auto const full_exchange = Size{3} * exchange * exchange + exchange * n +
	                           Size{7} * exchange + Size{4} * candidates +
	                           Size{7} * n + n * n + 1U;
	auto const first_exchange = (n + 1U) * (n + 1U) + Size{7} * n + 4U;
	// Matrix construction evaluates each Chebyshev order independently: n^3
	// also bounds its recurrence count, separately from the QR tariff.
	auto const iteration = dense + solve + n * n * n + error_calls + n +
	                       p * error_calls + root_queue + root_growth +
	                       root_ordering + k * k + provenance + root_visits +
	                       evidence + Size{6} * n + full_exchange +
	                       first_exchange + 6U;
	auto const work = Size{4} * n + Size{config.max_iterations()} * iteration;
	if (!peak.value || !work.value) {
		return std::unexpected(RemezFailure::ResourceOverflow);
	}
	return RemezResourcePlan{*work.value, report->report_payload_bytes,
	                         *peak.value, report->alternation.workspace_bytes};
}

}  // namespace qsp_tools::remez::detail
/** @endcond */
