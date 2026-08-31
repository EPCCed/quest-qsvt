#include "general_evidence_test_support.hpp"

using namespace qsp_disc_norm_general_test;

TEST_CASE("General stage A replays exact conversion and classification",
          "[unit][supnorm][disc][general][evidence][prepare]") {
	auto const fingerprint = chebyshev_conversion_fingerprint();
	auto const retained = baseline(fingerprint);
	auto const next = conversion_ready(fingerprint);
	auto const plan = Access::conversion_and_classification();
	REQUIRE(general::valid_general_transition(
			general::GeneralAction::PrepareWorking, fingerprint, plan, retained,
			std::nullopt, next, std::nullopt));

	CHECK(next.work.coefficient_scans == 12);
	CHECK(next.work.native_recurrence_steps == 1);
	CHECK(next.work.interval_operations == 15);
	CHECK(next.work.total_work_units == 28);

	SECTION("A rejects altered conversion scans") {
		auto changed = next;
		++changed.work.coefficient_scans;
		++changed.work.adaptive_coefficient_scans;
		++changed.work.total_work_units;
		++changed.work.adaptive_work_units;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint, plan, retained,
				std::nullopt, changed, std::nullopt));
	}

	SECTION("A rejects altered conversion recurrence") {
		auto changed = next;
		++changed.work.native_recurrence_steps;
		++changed.work.adaptive_native_recurrence_steps;
		++changed.work.total_work_units;
		++changed.work.adaptive_work_units;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint, plan, retained,
				std::nullopt, changed, std::nullopt));
	}

	SECTION("A rejects altered classification intervals") {
		auto changed = next;
		++changed.work.interval_operations;
		++changed.work.adaptive_interval_operations;
		++changed.work.total_work_units;
		++changed.work.adaptive_work_units;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint, plan, retained,
				std::nullopt, changed, std::nullopt));
	}

	SECTION("A cannot use a caller-shaped trim plan") {
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(canonical_trim()), retained, std::nullopt, next,
				std::nullopt));
	}
}

TEST_CASE("General stage A binds work to the active ordinary source prefix",
          "[unit][supnorm][disc][general][evidence][prepare][active-support]") {
	constexpr auto allocated = std::size_t{1024};
	constexpr auto active_basis_count = std::size_t{2};
	constexpr auto sparse_source_bytes = allocated * sizeof(std::complex<Real>);
	constexpr auto sparse_working_bytes = allocated * rectangle_bytes;
	constexpr auto sparse_conversion_bytes = (4 * allocated) * rectangle_bytes;
	constexpr auto sparse_scans = std::size_t{3074};
	constexpr auto sparse_intervals = std::size_t{1030};
	constexpr auto sparse_total = sparse_scans + sparse_intervals;

	auto const sparse_support = polynomial::SupNormSupportEvidence<Real>{
			polynomial::Basis::Chebyshev,
			polynomial::Basis::Chebyshev,
			polynomial::BasisParams<Real>{},
			polynomial::ExponentRange{0, 1023},
			polynomial::CoefficientSupport{0, 1, active_basis_count},
			std::nullopt,
			polynomial::CoefficientSupport{0, 1, active_basis_count}};
	auto const sparse =
			Fingerprint{{0.25, -0.5},
	                1.25,
	                {},
	                sparse_support,
	                make_unapplied_tail(),
	                allocated,
	                allocated,
	                allocated,
	                general::GeneralPreparationScope::ConversionOnly,
	                sparse_source_bytes,
	                sparse_working_bytes,
	                sparse_conversion_bytes};
	REQUIRE(general::valid_general_fingerprint(sparse));

	auto const retained = baseline(sparse);
	auto const next = Snapshot{
			.work = {.total_work_units = sparse_total,
	             .adaptive_work_units = sparse_total,
	             .coefficient_scans = sparse_scans,
	             .adaptive_coefficient_scans = sparse_scans,
	             .interval_operations = sparse_intervals,
	             .adaptive_interval_operations = sparse_intervals},
			.memory = {.source_coefficient_payload_bytes = sparse_source_bytes,
	               .logical_workspace_peak_bytes = sparse_conversion_bytes,
	               .prepared_coefficient_bytes = sparse_conversion_bytes,
	               .transition_index_bytes = allocated},
			.stage = general::GeneralStage::ConversionReady,
			.working_storage_bytes = sparse_working_bytes,
			.historical_peak_bytes = sparse_conversion_bytes};
	auto const plan = Access::conversion_and_classification();
	REQUIRE(general::valid_general_snapshot(retained, sparse));
	REQUIRE(general::valid_general_snapshot(next, sparse));
	auto const canonical = general::implementation::expected_general_transition(
			general::GeneralAction::PrepareWorking, sparse, plan, retained);
	REQUIRE(canonical.has_value());
	REQUIRE(general::same_general_ledger(*canonical, next));
	CHECK(next.work.native_recurrence_steps == 0);
	CHECK(next.work.adaptive_native_recurrence_steps == 0);

	auto const widened_support = polynomial::SupNormSupportEvidence<Real>{
			polynomial::Basis::Chebyshev,
			polynomial::Basis::Chebyshev,
			polynomial::BasisParams<Real>{},
			polynomial::ExponentRange{0, 1023},
			polynomial::CoefficientSupport{0, 2, 3},
			std::nullopt,
			polynomial::CoefficientSupport{0, 2, 3}};
	auto const widened =
			Fingerprint{{0.25, -0.5},
	                1.25,
	                {},
	                widened_support,
	                make_unapplied_tail(),
	                allocated,
	                allocated,
	                allocated,
	                general::GeneralPreparationScope::ConversionOnly,
	                sparse_source_bytes,
	                sparse_working_bytes,
	                sparse_conversion_bytes};
	REQUIRE(general::valid_general_fingerprint(widened));
	auto const widened_canonical =
			general::implementation::expected_general_transition(
					general::GeneralAction::PrepareWorking, widened, plan,
					baseline(widened));
	REQUIRE(widened_canonical.has_value());
	CHECK_FALSE(general::same_general_ledger(*widened_canonical, next));
}

TEST_CASE("General Taylor origin work follows the signed-power kernel",
          "[unit][supnorm][disc][general][evidence][taylor][work]") {
	CHECK(general::working_taylor_origin_work(0) ==
	      std::optional{std::size_t{0}});
	CHECK(general::working_taylor_origin_work(1) ==
	      std::optional{std::size_t{0}});
	CHECK(general::working_taylor_origin_work(2) ==
	      std::optional{std::size_t{1}});
	CHECK(general::working_taylor_origin_work(3) ==
	      std::optional{std::size_t{2}});
	CHECK(general::working_taylor_origin_work(-1) ==
	      std::optional{std::size_t{2}});
	CHECK(general::working_taylor_origin_work(-2) ==
	      std::optional{std::size_t{3}});
}

TEST_CASE("General stage B consumes one sealed trim execution plan",
          "[unit][supnorm][disc][general][evidence][prepare]") {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = conversion_ready(fingerprint);
	auto const next = prepared(fingerprint);
	auto const canonical = canonical_trim();
	REQUIRE(general::valid_general_transition(
			general::GeneralAction::PrepareWorking, fingerprint,
			Access::trim_execution(canonical), retained, std::nullopt, next,
			std::nullopt));

	SECTION("B scans exactly N coefficients") {
		auto changed = canonical;
		++changed.coefficient_scans;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(changed), retained, std::nullopt, next,
				std::nullopt));
	}

	SECTION("B accepts at most one completed geometry proof") {
		auto changed = canonical;
		changed.exact_geometry_proofs = 2;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(changed), retained, std::nullopt, next,
				std::nullopt));
	}

	SECTION("B seals the 2N plus K coefficient lifetime") {
		auto changed = canonical;
		--changed.coefficient_peak_slots;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(changed), retained, std::nullopt, next,
				std::nullopt));
	}

	SECTION("B seals the N-byte decision mask") {
		auto changed = canonical;
		--changed.transition_index_bytes;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(changed), retained, std::nullopt, next,
				std::nullopt));
	}

	SECTION("B report counters must equal the sealed execution") {
		auto changed = next;
		++changed.work.coefficient_scans;
		++changed.work.adaptive_coefficient_scans;
		++changed.work.total_work_units;
		++changed.work.adaptive_work_units;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(canonical), retained, std::nullopt, changed,
				std::nullopt));
	}
}

TEST_CASE("General initial build replays the canonical G per-arc kernel",
          "[unit][supnorm][disc][general][evidence][initial]") {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = prepared(fingerprint);
	auto const committed = live_cover(fingerprint);
	auto const delta = initial_delta();
	REQUIRE(general::valid_general_transition(
			general::GeneralAction::InitialBuild, fingerprint,
			Access::initial_build(delta, initial_projection()), retained,
			std::nullopt, committed, std::nullopt));

	CHECK(delta.native_recurrence_steps == 32);
	CHECK(delta.point_evaluations == 8);
	CHECK(delta.interval_operations == 8);
	CHECK(delta.gap_interval_operations == 3);
	CHECK(delta.arcs_constructed == 8);
	CHECK(delta.arcs_evaluated == 8);
	auto const adaptive_delta =
			delta.native_recurrence_steps + delta.point_evaluations +
			delta.interval_operations + delta.arcs_constructed + delta.arcs_evaluated;
	CHECK(adaptive_delta == 64);
	CHECK(adaptive_delta + delta.gap_interval_operations == 67);
	CHECK(committed.work.total_work_units == retained.work.total_work_units + 67);
	CHECK(committed.work.adaptive_work_units ==
	      retained.work.adaptive_work_units + 64);
	CHECK(committed.work.interval_operations ==
	      retained.work.interval_operations + 11);
	CHECK(committed.work.adaptive_interval_operations ==
	      retained.work.adaptive_interval_operations + 8);

	SECTION("recurrence") {
		check_bad_initial_delta(
				[](auto& changed) { ++changed.native_recurrence_steps; });
	}
	SECTION("point evaluation") {
		check_bad_initial_delta([](auto& changed) { ++changed.point_evaluations; });
	}
	SECTION("origin interval work") {
		check_bad_initial_delta(
				[](auto& changed) { ++changed.interval_operations; });
	}
	SECTION("initial build cannot omit the pending baseline gap") {
		check_bad_initial_delta(
				[](auto& changed) { changed.gap_interval_operations = 0; });
	}
	SECTION("initial build cannot duplicate the pending baseline gap") {
		check_bad_initial_delta(
				[](auto& changed) { ++changed.gap_interval_operations; });
	}
	SECTION("arc construction") {
		check_bad_initial_delta([](auto& changed) { ++changed.arcs_constructed; });
	}
	SECTION("arc evaluation") {
		check_bad_initial_delta([](auto& changed) { ++changed.arcs_evaluated; });
	}
	SECTION("initial build cannot consume a refinement") {
		check_bad_initial_delta([](auto& changed) { ++changed.arc_refinements; });
	}

	SECTION("G topology is exact") {
		auto changed = initial_projection();
		changed.current_live_arcs = initial_grid - 1;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::InitialBuild, fingerprint,
				Access::initial_build(delta, changed), retained, std::nullopt,
				committed, std::nullopt));
	}
}

TEST_CASE("General direct transition is one exact parent delta",
          "[unit][supnorm][disc][general][evidence][direct]") {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = live_cover(fingerprint);
	auto const committed = after_direct(fingerprint);
	auto const delta = direct_delta();
	REQUIRE(general::valid_general_transition(
			general::GeneralAction::DirectBatch, fingerprint,
			Access::direct_batch(delta, direct_projection()), retained, std::nullopt,
			committed, std::nullopt));

	CHECK(delta.native_recurrence_steps == 8);
	CHECK(delta.point_evaluations == 2);
	CHECK(delta.interval_operations == 2);
	CHECK(delta.gap_interval_operations == 3);
	CHECK(delta.arcs_constructed == 2);
	CHECK(delta.arcs_evaluated == 2);
	CHECK(delta.arc_refinements == 1);
	auto const adaptive_delta =
			delta.native_recurrence_steps + delta.point_evaluations +
			delta.interval_operations + delta.arcs_constructed +
			delta.arcs_evaluated + delta.arc_refinements;
	CHECK(adaptive_delta == 17);
	CHECK(adaptive_delta + delta.gap_interval_operations == 20);
	CHECK(committed.work.total_work_units == retained.work.total_work_units + 20);
	CHECK(committed.work.adaptive_work_units ==
	      retained.work.adaptive_work_units + 17);
	CHECK(committed.work.interval_operations ==
	      retained.work.interval_operations + 5);
	CHECK(committed.work.adaptive_interval_operations ==
	      retained.work.adaptive_interval_operations + 2);

	SECTION("recurrence") {
		check_bad_direct_delta(
				[](auto& changed) { ++changed.native_recurrence_steps; });
	}
	SECTION("point evaluation") {
		check_bad_direct_delta([](auto& changed) { ++changed.point_evaluations; });
	}
	SECTION("origin interval work") {
		check_bad_direct_delta(
				[](auto& changed) { ++changed.interval_operations; });
	}
	SECTION("current gap work") {
		check_bad_direct_delta(
				[](auto& changed) { ++changed.gap_interval_operations; });
	}
	SECTION("children constructed") {
		check_bad_direct_delta([](auto& changed) { ++changed.arcs_constructed; });
	}
	SECTION("children evaluated") {
		check_bad_direct_delta([](auto& changed) { ++changed.arcs_evaluated; });
	}
	SECTION("exactly one parent is refined") {
		check_bad_direct_delta([](auto& changed) { ++changed.arc_refinements; });
	}

	SECTION("one parent commits one net live arc") {
		auto changed = direct_projection();
		++changed.current_live_arcs;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::DirectBatch, fingerprint,
				Access::direct_batch(delta, changed), retained, std::nullopt, committed,
				std::nullopt));
	}

	SECTION("both children are staged before commit") {
		auto changed = direct_projection();
		--changed.peak_live_arcs;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::DirectBatch, fingerprint,
				Access::direct_batch(delta, changed), retained, std::nullopt, committed,
				std::nullopt));
	}

	SECTION("storage admits the committed topology") {
		auto changed = direct_projection();
		changed.arc_pool_capacity = committed.current_live_arcs - 1;
		auto changed_committed = committed;
		changed_committed.arc_pool_capacity = committed.current_live_arcs - 1;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::DirectBatch, fingerprint,
				Access::direct_batch(delta, changed), retained, std::nullopt,
				changed_committed, std::nullopt));
	}

	SECTION("pending children do not force committed-capacity growth") {
		auto boundary_retained = retained;
		for (auto const [committed_live, staged_live] :
		     std::array{std::pair{std::size_t{9}, std::size_t{10}},
		                std::pair{std::size_t{10}, std::size_t{11}},
		                std::pair{std::size_t{11}, std::size_t{12}}}) {
			auto projection = direct_projection();
			projection.current_live_arcs = committed_live;
			projection.peak_live_arcs = staged_live;
			projection.arc_pool_capacity = 12;
			projection.heap_capacity = 12;
			auto next = general::implementation::expected_general_transition(
					general::GeneralAction::DirectBatch, fingerprint,
					Access::direct_batch(delta, projection), boundary_retained);
			REQUIRE(next.has_value());
			boundary_retained = *next;
		}
		REQUIRE(boundary_retained.current_live_arcs == 11);
		REQUIRE(boundary_retained.arc_pool_capacity == 12);
		REQUIRE(boundary_retained.heap_capacity == 12);

		auto projection = direct_projection();
		projection.current_live_arcs = 12;
		projection.peak_live_arcs = 13;
		projection.arc_pool_capacity = 12;
		projection.heap_capacity = 12;
		auto const plan = Access::direct_batch(delta, projection);
		auto next = general::implementation::expected_general_transition(
				general::GeneralAction::DirectBatch, fingerprint, plan,
				boundary_retained);
		REQUIRE(next.has_value());
		CHECK(next->current_live_arcs == 12);
		CHECK(next->work.peak_live_arcs == 13);
		CHECK(next->arc_pool_capacity == 12);
		CHECK(next->heap_capacity == 12);
		CHECK(general::valid_general_transition(
				general::GeneralAction::DirectBatch, fingerprint, plan,
				boundary_retained, std::nullopt, *next, std::nullopt));
	}
}
