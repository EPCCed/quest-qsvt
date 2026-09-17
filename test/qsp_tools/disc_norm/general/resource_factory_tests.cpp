#include "general_evidence_test_support.hpp"

using namespace qsp_disc_norm_general_test;

TEST_CASE("General transition shape makes commit and rejection exclusive",
          "[unit][supnorm][disc][general][evidence][typestate]") {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = prepared(fingerprint);
	auto const next = live_cover(fingerprint);
	auto const resource = general::GeneralResourceSnapshot{
			.kind = polynomial::SupNormResourceKind::GridSize,
			.current = 0,
			.required_next_lower_bound = initial_grid,
			.required_next_upper_bound = initial_grid,
			.workspace_peak_bytes = general::GeneralResourceRequirement{2048, 2048},
			.live_arcs =
					general::GeneralResourceRequirement{initial_grid, initial_grid},
			.grid_size =
					general::GeneralResourceRequirement{initial_grid, initial_grid},
			.refinement_count = std::nullopt,
			.adaptive_work = general::GeneralResourceRequirement{
					retained.work.adaptive_work_units + 64,
					retained.work.adaptive_work_units + 64}};

	CHECK(general::valid_general_transition_shape(
			general::GeneralAction::InitialBuild, retained, std::nullopt, next,
			std::nullopt));
	CHECK(general::valid_general_transition_shape(
			general::GeneralAction::InitialBuild, retained, next, std::nullopt,
			resource));
	CHECK_FALSE(general::valid_general_transition_shape(
			general::GeneralAction::InitialBuild, retained, next, next, resource));
	CHECK_FALSE(general::valid_general_transition_shape(
			general::GeneralAction::InitialBuild, retained, next, std::nullopt,
			std::nullopt));
	CHECK_FALSE(general::valid_general_transition_shape(
			general::GeneralAction::InitialBuild, retained, std::nullopt, next,
			resource));

	auto direct_only = resource;
	direct_only.kind = polynomial::SupNormResourceKind::GridSize;
	CHECK_FALSE(general::valid_general_transition_shape(
			general::GeneralAction::DirectBatch, live_cover(fingerprint),
			after_direct(fingerprint), std::nullopt, direct_only));
}

TEST_CASE("General snapshots enforce all five cumulative resource caps",
          "[unit][supnorm][disc][general][evidence][resource]") {
	auto const snapshot = after_direct(chebyshev_full_fingerprint());
	REQUIRE(general::general_snapshot_within_caps(snapshot, config_with_caps()));

	SECTION("logical workspace") {
		CHECK_FALSE(general::general_snapshot_within_caps(
				snapshot, config_with_caps(snapshot.historical_peak_bytes - 1)));
	}
	SECTION("historical live-arc peak") {
		CHECK_FALSE(general::general_snapshot_within_caps(
				snapshot, config_with_caps(std::numeric_limits<std::size_t>::max(),
		                               snapshot.work.peak_live_arcs - 1)));
	}
	SECTION("largest grid") {
		CHECK_FALSE(general::general_snapshot_within_caps(
				snapshot, config_with_caps(std::numeric_limits<std::size_t>::max(),
		                               std::numeric_limits<std::size_t>::max(),
		                               snapshot.work.largest_grid_size - 1)));
	}
	SECTION("refinement count") {
		CHECK_FALSE(general::general_snapshot_within_caps(
				snapshot, config_with_caps(std::numeric_limits<std::size_t>::max(),
		                               std::numeric_limits<std::size_t>::max(),
		                               std::numeric_limits<std::size_t>::max(),
		                               snapshot.work.arc_refinements - 1)));
	}
	SECTION("adaptive work") {
		CHECK_FALSE(general::general_snapshot_within_caps(
				snapshot, config_with_caps(std::numeric_limits<std::size_t>::max(),
		                               std::numeric_limits<std::size_t>::max(),
		                               std::numeric_limits<std::size_t>::max(),
		                               std::numeric_limits<std::size_t>::max(),
		                               snapshot.work.adaptive_work_units - 1)));
	}
}

TEST_CASE("General initial resource evidence replays every ordered prefix",
          "[unit][supnorm][disc][general][evidence][resource]") {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = prepared(fingerprint);
	auto const prospective = live_cover(fingerprint);

	SECTION("each applicable cap can reject independently") {
		auto const cases = std::array{
				std::pair{polynomial::SupNormResourceKind::WorkspacePeakBytes,
		              config_with_caps(prospective.historical_peak_bytes - 1)},
				std::pair{polynomial::SupNormResourceKind::LiveArcs,
		              config_with_caps(prospective.historical_peak_bytes,
		                               prospective.current_live_arcs - 1)},
				std::pair{polynomial::SupNormResourceKind::GridSize,
		              config_with_caps(prospective.historical_peak_bytes,
		                               prospective.current_live_arcs,
		                               prospective.work.final_grid_size - 1)},
				std::pair{polynomial::SupNormResourceKind::AdaptiveWork,
		              config_with_caps(prospective.historical_peak_bytes,
		                               prospective.current_live_arcs,
		                               prospective.work.final_grid_size,
		                               std::numeric_limits<std::size_t>::max(),
		                               prospective.work.adaptive_work_units - 1)}};
		for (auto const& [kind, config] : cases) {
			auto const resource = resource_for(general::GeneralAction::InitialBuild,
			                                   kind, retained, prospective);
			CAPTURE(kind);
			CHECK(general::valid_general_resource_transition(
					general::GeneralAction::InitialBuild, retained, prospective, resource,
					config));
		}
	}

	SECTION("a later limit cannot skip an earlier failed prefix") {
		auto const resource = resource_for(
				general::GeneralAction::InitialBuild,
				polynomial::SupNormResourceKind::LiveArcs, retained, prospective);
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, resource,
				config_with_caps(prospective.historical_peak_bytes - 1,
		                     prospective.current_live_arcs - 1)));
	}

	SECTION("selected current lower and upper fields are exact") {
		auto const config = config_with_caps(prospective.historical_peak_bytes - 1);
		auto resource =
				resource_for(general::GeneralAction::InitialBuild,
		                 polynomial::SupNormResourceKind::WorkspacePeakBytes,
		                 retained, prospective);
		REQUIRE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, resource,
				config));

		++resource.current;
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, resource,
				config));
		--resource.current;
		++resource.required_next_lower_bound;
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, resource,
				config));
		--resource.required_next_lower_bound;
		resource.required_next_upper_bound.reset();
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, resource,
				config));
	}

	SECTION("all five requirement slots are exact") {
		auto const config = config_with_caps(prospective.historical_peak_bytes - 1);
		auto canonical =
				resource_for(general::GeneralAction::InitialBuild,
		                 polynomial::SupNormResourceKind::WorkspacePeakBytes,
		                 retained, prospective);
		for (auto field : {&general::GeneralResourceSnapshot::workspace_peak_bytes,
		                   &general::GeneralResourceSnapshot::live_arcs,
		                   &general::GeneralResourceSnapshot::grid_size,
		                   &general::GeneralResourceSnapshot::adaptive_work}) {
			auto changed = canonical;
			++(changed.*field)->lower_bound;
			CHECK_FALSE(general::valid_general_resource_transition(
					general::GeneralAction::InitialBuild, retained, prospective, changed,
					config));
		}
		auto changed = canonical;
		changed.refinement_count = exact_resource(1);
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, changed,
				config));
	}

	SECTION("retained state must still be within every cap") {
		auto const resource = resource_for(
				general::GeneralAction::InitialBuild,
				polynomial::SupNormResourceKind::AdaptiveWork, retained, prospective);
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, resource,
				config_with_caps(retained.historical_peak_bytes - 1,
		                     std::numeric_limits<std::size_t>::max(),
		                     std::numeric_limits<std::size_t>::max(),
		                     std::numeric_limits<std::size_t>::max(),
		                     prospective.work.adaptive_work_units - 1)));
	}
}

TEST_CASE(
		"General direct resource evidence binds staged live and refinement totals",
		"[unit][supnorm][disc][general][evidence][resource]") {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = live_cover(fingerprint);
	auto const prospective = after_direct(fingerprint);
	auto const config = config_with_caps(
			prospective.historical_peak_bytes, prospective.work.peak_live_arcs,
			prospective.work.final_grid_size, prospective.work.arc_refinements - 1,
			prospective.work.adaptive_work_units);
	auto const refinement = resource_for(
			general::GeneralAction::DirectBatch,
			polynomial::SupNormResourceKind::RefinementCount, retained, prospective);
	REQUIRE(general::valid_general_resource_transition(
			general::GeneralAction::DirectBatch, retained, prospective, refinement,
			config));
	REQUIRE(refinement.live_arcs);
	CHECK(refinement.live_arcs->lower_bound == initial_grid + 2);
	REQUIRE(refinement.refinement_count);
	CHECK(refinement.refinement_count->lower_bound == 1);

	SECTION("staged live requirement is not the committed live count") {
		auto changed = refinement;
		changed.live_arcs = exact_resource(prospective.current_live_arcs);
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::DirectBatch, retained, prospective, changed,
				config));
	}

	SECTION("direct transitions do not report a grid requirement") {
		auto changed = refinement;
		changed.grid_size = exact_resource(prospective.work.final_grid_size);
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::DirectBatch, retained, prospective, changed,
				config));
	}
}

TEST_CASE(
		"General report finalization charges exactly three interval operations",
		"[unit][supnorm][disc][general][evidence][report]") {
	auto const report_base = after_direct(chebyshev_full_fingerprint());
	auto reported = report_base;
	reported.work.total_work_units += 3;
	reported.work.interval_operations += 3;
	REQUIRE(general::valid_general_report_snapshot(report_base, reported));

	SECTION("total charge") {
		auto changed = reported;
		++changed.work.total_work_units;
		CHECK_FALSE(general::valid_general_report_snapshot(report_base, changed));
	}
	SECTION("interval category") {
		auto changed = reported;
		++changed.work.interval_operations;
		++changed.work.total_work_units;
		CHECK_FALSE(general::valid_general_report_snapshot(report_base, changed));
	}
	SECTION("no memory or topology may change") {
		auto changed = reported;
		++changed.historical_peak_bytes;
		++changed.memory.logical_workspace_peak_bytes;
		CHECK_FALSE(general::valid_general_report_snapshot(report_base, changed));
	}
}

TEST_CASE("General certificate factories seal every action result",
          "[unit][supnorm][disc][general][evidence][certificate]") {
	SECTION("native baseline completion") {
		auto const fingerprint = make_native_fingerprint();
		auto const retained = baseline(fingerprint);
		auto certificate = Access::native_completion(fingerprint, retained);
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->action() == general::GeneralAction::NativeCompletion);
		CHECK(certificate->action_plan().kind() ==
		      general::GeneralPlanKind::NativeCompletion);
		CHECK(general::same_general_ledger(certificate->retained_snapshot(),
		                                   retained));
		REQUIRE(certificate->committed_snapshot().has_value());
		CHECK(general::same_general_ledger(*certificate->committed_snapshot(),
		                                   retained));
		CHECK(general::same_general_ledger(certificate->report_base_snapshot(),
		                                   retained));
		CHECK_FALSE(certificate->prospective_snapshot().has_value());
		CHECK_FALSE(certificate->rejected_resource().has_value());

		auto changed = retained;
		++changed.work.coefficient_scans;
		++changed.work.total_work_units;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::NativeCompletion, fingerprint,
				Access::native_completion_plan(), retained, std::nullopt, changed,
				std::nullopt));

		SECTION("the native action rejects every other sealed plan") {
			CHECK_FALSE(general::valid_general_transition(
					general::GeneralAction::NativeCompletion, fingerprint,
					Access::conversion_and_classification(), retained, std::nullopt,
					retained, std::nullopt));
		}

		SECTION("the native action has neither a prospective nor resource branch") {
			auto const conversion = chebyshev_conversion_fingerprint();
			auto const resource =
					resource_for(general::GeneralAction::PrepareWorking,
			                 polynomial::SupNormResourceKind::WorkspacePeakBytes,
			                 baseline(conversion), conversion_ready(conversion));
			CHECK_FALSE(general::valid_general_transition(
					general::GeneralAction::NativeCompletion, fingerprint,
					Access::native_completion_plan(), retained, retained, std::nullopt,
					resource));
			CHECK_FALSE(general::valid_general_transition(
					general::GeneralAction::NativeCompletion, fingerprint,
					Access::native_completion_plan(), retained, std::nullopt, retained,
					resource));
		}

		SECTION("the native action is an exact source-only baseline identity") {
			auto changed_stage = retained;
			changed_stage.stage = general::GeneralStage::ConversionReady;
			CHECK_FALSE(
					Access::native_completion(fingerprint, changed_stage).has_value());

			auto changed_memory = retained;
			changed_memory.memory.logical_workspace_peak_bytes = 1;
			changed_memory.historical_peak_bytes = 1;
			CHECK_FALSE(
					Access::native_completion(fingerprint, changed_memory).has_value());
		}
	}

	SECTION("committed preparation") {
		auto const fingerprint = chebyshev_conversion_fingerprint();
		auto certificate = Access::prepared_working(
				fingerprint, Access::conversion_and_classification(),
				baseline(fingerprint), conversion_ready(fingerprint));
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->action() == general::GeneralAction::PrepareWorking);
		CHECK(certificate->committed_snapshot().has_value());
		CHECK_FALSE(certificate->prospective_snapshot().has_value());
		CHECK_FALSE(certificate->rejected_resource().has_value());
	}

	SECTION("rejected preparation") {
		auto const config =
				config_with_caps(chebyshev_conversion_logical_bytes - 1);
		auto const fingerprint = make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionOnly, source_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_conversion_bytes, config);
		auto const retained = baseline(fingerprint);
		auto const prospective = conversion_ready(fingerprint);
		auto const resource =
				resource_for(general::GeneralAction::PrepareWorking,
		                 polynomial::SupNormResourceKind::WorkspacePeakBytes,
		                 retained, prospective);
		auto certificate = Access::rejected_preparation(
				fingerprint, Access::conversion_and_classification(), retained,
				prospective, resource);
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->prospective_snapshot().has_value());
		CHECK_FALSE(certificate->committed_snapshot().has_value());
		CHECK(certificate->rejected_resource() == resource);
	}

	SECTION("committed initial build") {
		auto const fingerprint = chebyshev_full_fingerprint();
		auto certificate = Access::committed_initial_build(
				fingerprint,
				Access::initial_build(initial_delta(), initial_projection()),
				prepared(fingerprint), live_cover(fingerprint));
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->action() == general::GeneralAction::InitialBuild);
		CHECK(certificate->committed_snapshot().has_value());
	}

	SECTION("rejected initial build") {
		auto const config = config_with_caps(
				std::numeric_limits<std::size_t>::max(),
				std::numeric_limits<std::size_t>::max(), initial_grid - 1);
		auto const fingerprint = make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_preparation_bytes, config);
		auto const retained = prepared(fingerprint);
		auto const prospective = live_cover(fingerprint);
		auto const resource = resource_for(
				general::GeneralAction::InitialBuild,
				polynomial::SupNormResourceKind::GridSize, retained, prospective);
		auto certificate = Access::rejected_initial_build(
				fingerprint,
				Access::initial_build(initial_delta(), initial_projection()), retained,
				prospective, resource);
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->rejected_resource() == resource);
	}

	SECTION("committed direct batch") {
		auto const fingerprint = chebyshev_full_fingerprint();
		auto certificate = Access::committed_direct_batch(
				fingerprint, Access::direct_batch(direct_delta(), direct_projection()),
				live_cover(fingerprint), after_direct(fingerprint));
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->action() == general::GeneralAction::DirectBatch);
		CHECK(certificate->committed_snapshot().has_value());
	}

	SECTION("rejected direct batch") {
		auto const config =
				config_with_caps(std::numeric_limits<std::size_t>::max(),
		                     std::numeric_limits<std::size_t>::max(),
		                     std::numeric_limits<std::size_t>::max(), 0);
		auto const fingerprint = make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_preparation_bytes, config);
		auto const retained = live_cover(fingerprint);
		auto const prospective = after_direct(fingerprint);
		auto const resource =
				resource_for(general::GeneralAction::DirectBatch,
		                 polynomial::SupNormResourceKind::RefinementCount, retained,
		                 prospective);
		auto certificate = Access::rejected_direct_batch(
				fingerprint, Access::direct_batch(direct_delta(), direct_projection()),
				retained, prospective, resource);
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->rejected_resource() == resource);
	}

	SECTION("a malformed action result never receives a certificate") {
		auto const fingerprint = chebyshev_full_fingerprint();
		auto changed = after_direct(fingerprint);
		++changed.current_live_arcs;
		auto certificate = Access::committed_direct_batch(
				fingerprint, Access::direct_batch(direct_delta(), direct_projection()),
				live_cover(fingerprint), changed);
		REQUIRE_FALSE(certificate.has_value());
		CHECK(certificate.error() == polynomial::SupNormFailure::InvalidEnclosure);
	}
}
