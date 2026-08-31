#include "general_evidence_test_support.hpp"

using namespace qsp_disc_norm_general_test;

TEST_CASE("Native completion seals only a certified center-point baseline",
          "[unit][supnorm][disc][general][evidence][native][report]") {
	using Interval = quest_qsvt::intervals::interval<Real>;

	auto const fingerprint = make_native_fingerprint();
	auto certificate =
			Access::native_completion(fingerprint, baseline(fingerprint));
	REQUIRE(certificate.has_value());
	auto const center = fingerprint.center();
	auto witness = polynomial::SupNormWitness<Real>::center_point(
			Rectangle{Interval::point(center.real()), Interval::point(center.imag())},
			center, 1.0);
	auto gap = polynomial::SupNormGapCertificate<Real>::create(
			1.0, 1.0, fingerprint.config());
	REQUIRE(gap.has_value());
	REQUIRE(gap->certified());
	auto const report = general::GeneralReportView<Real>{
			.lower_bound = 1.0,
			.upper_bound = 1.0,
			.rigor = polynomial::SupNormRigor::OutwardRounded,
			.termination = polynomial::SupNormTermination::CertifiedTolerance,
			.witness = &witness,
			.gap_certificate = &*gap};
	auto reported = certificate->report_base_snapshot();
	reported.work.total_work_units += 3;
	reported.work.interval_operations += 3;
	auto finalized = Access::finalize(*certificate, reported, report);
	REQUIRE(finalized.has_value());

	SECTION("finalization admits only the exact three-operation report charge") {
		auto plus_two = certificate->report_base_snapshot();
		plus_two.work.total_work_units += 2;
		plus_two.work.interval_operations += 2;
		CHECK_FALSE(Access::finalize(*certificate, plus_two, report).has_value());

		auto plus_four = certificate->report_base_snapshot();
		plus_four.work.total_work_units += 4;
		plus_four.work.interval_operations += 4;
		CHECK_FALSE(Access::finalize(*certificate, plus_four, report).has_value());

		auto wrong_category = certificate->report_base_snapshot();
		wrong_category.work.total_work_units += 3;
		wrong_category.work.coefficient_scans += 3;
		CHECK_FALSE(
				Access::finalize(*certificate, wrong_category, report).has_value());
	}

	SECTION(
			"finalization validates rigor termination witness and certified gap") {
		auto changed = report;
		changed.rigor = polynomial::SupNormRigor::Exact;
		CHECK_FALSE(Access::finalize(*certificate, reported, changed).has_value());

		changed = report;
		changed.termination = polynomial::SupNormTermination::PrecisionStall;
		CHECK_FALSE(Access::finalize(*certificate, reported, changed).has_value());

		changed = report;
		changed.witness = nullptr;
		CHECK_FALSE(Access::finalize(*certificate, reported, changed).has_value());

		auto boundary = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{0, 0, 0},
				Rectangle{Interval::point(center.real()),
				          Interval::point(center.imag())},
				center, 1.0);
		changed = report;
		changed.witness = &boundary;
		CHECK_FALSE(Access::finalize(*certificate, reported, changed).has_value());

		changed = report;
		changed.gap_certificate = nullptr;
		CHECK_FALSE(Access::finalize(*certificate, reported, changed).has_value());

		auto uncertified_gap = polynomial::SupNormGapCertificate<Real>::create(
				1.0, 2.0, fingerprint.config());
		REQUIRE(uncertified_gap.has_value());
		REQUIRE_FALSE(uncertified_gap->certified());
		changed = report;
		changed.gap_certificate = &*uncertified_gap;
		CHECK_FALSE(Access::finalize(*certificate, reported, changed).has_value());
	}

	auto const work = polynomial::SupNormWork{finalized->snapshot().work};
	auto const memory =
			polynomial::SupNormMemoryEvidence{finalized->snapshot().memory};
	auto replay = general::GeneralReplayView<Real>{
			.center = center,
			.radius = fingerprint.radius(),
			.report = report,
			.analytic_method = std::nullopt,
			.config = fingerprint.config(),
			.support = fingerprint.support(),
			.tail = fingerprint.tail(),
			.work = work,
			.memory = memory,
			.source_coefficient_capacity = fingerprint.source_coefficient_capacity(),
			.working_coefficient_capacity = 0,
			.working_active_span = 0,
			.preparation_scope = general::GeneralPreparationScope::NativeOnly,
			.source_coefficient_payload_bytes =
					fingerprint.source_coefficient_payload_bytes(),
			.working_coefficient_payload_bytes = 0,
			.prepared_coefficient_peak_bytes = 0,
			.resource_evidence = nullptr};
	REQUIRE(general::valid_general_evidence(*finalized, replay));
	auto make_native_replay = [&](auto const& candidate_support,
	                              auto const& candidate_tail) {
		return general::GeneralReplayView<Real>{
				.center = replay.center,
				.radius = replay.radius,
				.report = replay.report,
				.analytic_method = replay.analytic_method,
				.config = replay.config,
				.support = candidate_support,
				.tail = candidate_tail,
				.work = replay.work,
				.memory = replay.memory,
				.source_coefficient_capacity = replay.source_coefficient_capacity,
				.working_coefficient_capacity = replay.working_coefficient_capacity,
				.working_active_span = replay.working_active_span,
				.preparation_scope = replay.preparation_scope,
				.source_coefficient_payload_bytes =
						replay.source_coefficient_payload_bytes,
				.working_coefficient_payload_bytes =
						replay.working_coefficient_payload_bytes,
				.prepared_coefficient_peak_bytes =
						replay.prepared_coefficient_peak_bytes,
				.resource_evidence = replay.resource_evidence};
	};

	SECTION("precision stall is inconsistent with native completion") {
		replay.report.termination = polynomial::SupNormTermination::PrecisionStall;
		CHECK_FALSE(general::valid_general_evidence(*finalized, replay));
	}

	SECTION("a boundary witness is inconsistent with the native center") {
		auto boundary = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{0, 0, 0},
				Rectangle{Interval::point(center.real()),
				          Interval::point(center.imag())},
				center, 1.0);
		replay.report.witness = &boundary;
		CHECK_FALSE(general::valid_general_evidence(*finalized, replay));
	}

	SECTION(
			"native evidence validates support tail resource and analytic "
			"exclusivity") {
		auto const changed_support =
				make_support(polynomial::Basis::Chebyshev, active_count);
		auto support_replay =
				make_native_replay(changed_support, fingerprint.tail());
		CHECK_FALSE(general::valid_general_evidence(*finalized, support_replay));

		auto const changed_tail = make_tail(source_count);
		auto tail_replay = make_native_replay(fingerprint.support(), changed_tail);
		CHECK_FALSE(general::valid_general_evidence(*finalized, tail_replay));

		auto analytic_replay = replay;
		analytic_replay.analytic_method =
				polynomial::SupNormAnalyticMethod::Constant;
		CHECK_FALSE(general::valid_general_evidence(*finalized, analytic_replay));

		auto resource_replay = replay;
		resource_replay.resource_evidence =
				static_cast<polynomial::SupNormResourceEvidence const*>(
						static_cast<void const*>(&fingerprint));
		CHECK_FALSE(general::valid_general_evidence(*finalized, resource_replay));
	}

	SECTION("native evidence validates every absent working-lifetime field") {
		auto rejects = [&](auto mutation) {
			auto changed = replay;
			mutation(changed);
			CHECK_FALSE(general::valid_general_evidence(*finalized, changed));
		};
		rejects([](auto& changed) { ++changed.source_coefficient_capacity; });
		rejects([](auto& changed) { ++changed.working_coefficient_capacity; });
		rejects([](auto& changed) { ++changed.working_active_span; });
		rejects([](auto& changed) {
			changed.preparation_scope =
					general::GeneralPreparationScope::ConversionOnly;
		});
		rejects([](auto& changed) { ++changed.source_coefficient_payload_bytes; });
		rejects([](auto& changed) { ++changed.working_coefficient_payload_bytes; });
		rejects([](auto& changed) { ++changed.prepared_coefficient_peak_bytes; });
	}

	SECTION("native evidence validates every center witness field") {
		auto changed_point = polynomial::SupNormWitness<Real>::center_point(
				Rectangle{Interval{center.real(), center.real() + 0.25},
				          Interval::point(center.imag())},
				center, 1.0);
		auto point_replay = replay;
		point_replay.report.witness = &changed_point;
		CHECK_FALSE(general::valid_general_evidence(*finalized, point_replay));

		auto changed_display = polynomial::SupNormWitness<Real>::center_point(
				Rectangle{Interval::point(center.real()),
				          Interval::point(center.imag())},
				center + std::complex<Real>{0.25, 0.0}, 1.0);
		auto display_replay = replay;
		display_replay.report.witness = &changed_display;
		CHECK_FALSE(general::valid_general_evidence(*finalized, display_replay));

		auto changed_magnitude = polynomial::SupNormWitness<Real>::center_point(
				Rectangle{Interval::point(center.real()),
				          Interval::point(center.imag())},
				center, 0.5);
		auto magnitude_replay = replay;
		magnitude_replay.report.witness = &changed_magnitude;
		CHECK_FALSE(general::valid_general_evidence(*finalized, magnitude_replay));
	}
}

TEST_CASE("General report finalization validates complete numerical evidence",
          "[unit][supnorm][disc][general][evidence][report][validation]") {
	using Interval = quest_qsvt::intervals::interval<Real>;

	auto const fingerprint = chebyshev_full_fingerprint();
	auto certificate = Access::committed_initial_build(
			fingerprint, Access::initial_build(initial_delta(), initial_projection()),
			prepared(fingerprint), live_cover(fingerprint));
	REQUIRE(certificate.has_value());
	REQUIRE_FALSE(certificate->finalized());

	auto witness = polynomial::SupNormWitness<Real>::dyadic_boundary(
			polynomial::DyadicAngleProvenance{1, 3, 7},
			Rectangle{Interval::point(1.0), Interval::point(0.0)}, {1.0, 0.0}, 1.0);
	auto gap = polynomial::SupNormGapCertificate<Real>::create(
			1.0, 1.0, certificate->fingerprint().config());
	REQUIRE(gap.has_value());
	auto const report = general::GeneralReportView<Real>{
			.lower_bound = 1.0,
			.upper_bound = 1.0,
			.rigor = polynomial::SupNormRigor::OutwardRounded,
			.termination = polynomial::SupNormTermination::CertifiedTolerance,
			.witness = &witness,
			.gap_certificate = &*gap};
	auto reported = certificate->report_base_snapshot();
	reported.work.total_work_units += 3;
	reported.work.interval_operations += 3;
	auto finalized = Access::finalize(*certificate, reported, report);
	REQUIRE(finalized.has_value());
	REQUIRE(finalized->finalized());
	REQUIRE(finalized->report_seal().has_value());
	CHECK(general::valid_general_certificate_transition(*finalized));

	auto const work = polynomial::SupNormWork{finalized->snapshot().work};
	auto const memory =
			polynomial::SupNormMemoryEvidence{finalized->snapshot().memory};
	auto make_replay =
			[&](general::GeneralReportView<Real> candidate_report,
			    polynomial::SupNormWork const& candidate_work,
			    polynomial::SupNormMemoryEvidence const& candidate_memory) {
				auto const& sealed = finalized->fingerprint();
				return general::GeneralReplayView<Real>{
						.center = sealed.center(),
						.radius = sealed.radius(),
						.report = candidate_report,
						.analytic_method = std::nullopt,
						.config = sealed.config(),
						.support = sealed.support(),
						.tail = sealed.tail(),
						.work = candidate_work,
						.memory = candidate_memory,
						.source_coefficient_capacity = sealed.source_coefficient_capacity(),
						.working_coefficient_capacity =
								sealed.working_coefficient_capacity(),
						.working_active_span = sealed.working_active_span(),
						.preparation_scope = sealed.preparation_scope(),
						.source_coefficient_payload_bytes =
								sealed.source_coefficient_payload_bytes(),
						.working_coefficient_payload_bytes =
								sealed.working_coefficient_payload_bytes(),
						.prepared_coefficient_peak_bytes =
								sealed.prepared_coefficient_peak_bytes(),
						.resource_evidence = nullptr};
			};
	auto const replay = make_replay(report, work, memory);
	REQUIRE(general::valid_general_evidence(*finalized, replay));
	auto rejects_replay = [&](auto mutation) {
		auto changed = replay;
		mutation(changed);
		CHECK_FALSE(general::valid_general_evidence(*finalized, changed));
	};

	SECTION(
			"an intermediate conversion-only certificate cannot become a report") {
		auto const conversion = chebyshev_conversion_fingerprint();
		auto intermediate = Access::prepared_working(
				conversion, Access::conversion_and_classification(),
				baseline(conversion), conversion_ready(conversion));
		REQUIRE(intermediate.has_value());
		auto intermediate_reported = intermediate->report_base_snapshot();
		intermediate_reported.work.total_work_units += 3;
		intermediate_reported.work.interval_operations += 3;
		CHECK_FALSE(Access::finalize(*intermediate, intermediate_reported, report)
		                .has_value());
	}

	SECTION("finalization happens exactly once") {
		CHECK_FALSE(Access::finalize(*finalized, reported, report).has_value());
	}

	SECTION("finalization rejects any charge other than exact plus three") {
		auto changed = reported;
		++changed.work.total_work_units;
		CHECK_FALSE(Access::finalize(*certificate, changed, report).has_value());
	}

	SECTION("an unfinalized transition is not candidate evidence") {
		CHECK_FALSE(general::valid_general_evidence(*certificate, replay));
	}

	SECTION("bounds rigor and termination are sealed") {
		rejects_replay([](auto& changed) { changed.report.lower_bound = 0.5; });
		rejects_replay([](auto& changed) { changed.report.upper_bound = 1.5; });
		rejects_replay([](auto& changed) {
			changed.report.rigor = polynomial::SupNormRigor::Exact;
		});
		rejects_replay([](auto& changed) {
			changed.report.termination = polynomial::SupNormTermination::WorkLimit;
		});
	}

	SECTION("analytic completion cannot masquerade as general evidence") {
		rejects_replay([](auto& changed) {
			changed.analytic_method = polynomial::SupNormAnalyticMethod::Constant;
			changed.report.termination =
					polynomial::SupNormTermination::AnalyticCompletion;
		});
	}

	SECTION(
			"witness kind dyadic lineage rectangle display and magnitude are "
			"sealed") {
		auto center = polynomial::SupNormWitness<Real>::center_point(
				Rectangle{Interval::point(1.0), Interval::point(0.0)}, {1.0, 0.0}, 1.0);
		rejects_replay([&](auto& changed) { changed.report.witness = &center; });

		auto lineage = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{1, 3, 6},
				Rectangle{Interval::point(1.0), Interval::point(0.0)}, {1.0, 0.0}, 1.0);
		rejects_replay([&](auto& changed) { changed.report.witness = &lineage; });

		auto rectangle = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{1, 3, 7},
				Rectangle{Interval{0.5, 1.0}, Interval::point(0.0)}, {1.0, 0.0}, 1.0);
		rejects_replay([&](auto& changed) { changed.report.witness = &rectangle; });

		auto display = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{1, 3, 7},
				Rectangle{Interval::point(1.0), Interval::point(0.0)}, {0.5, 0.0}, 1.0);
		rejects_replay([&](auto& changed) { changed.report.witness = &display; });

		auto magnitude = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{1, 3, 7},
				Rectangle{Interval::point(1.0), Interval::point(0.0)}, {1.0, 0.0}, 0.5);
		rejects_replay([&](auto& changed) { changed.report.witness = &magnitude; });
	}

	SECTION("both stored gap fields are sealed") {
		auto changed_gap = polynomial::SupNormGapCertificate<Real>::create(
				1.0, 1.5, finalized->fingerprint().config());
		REQUIRE(changed_gap.has_value());
		rejects_replay(
				[&](auto& changed) { changed.report.gap_certificate = &*changed_gap; });
	}

	SECTION("fingerprint scalar and capacity fields replay exactly") {
		rejects_replay(
				[](auto& changed) { changed.center += std::complex<Real>{0.25, 0.0}; });
		rejects_replay([](auto& changed) { changed.radius += 0.25; });
		rejects_replay(
				[](auto& changed) { ++changed.source_coefficient_capacity; });
		rejects_replay(
				[](auto& changed) { ++changed.working_coefficient_capacity; });
		rejects_replay([](auto& changed) { --changed.working_active_span; });
		rejects_replay([](auto& changed) {
			changed.preparation_scope =
					general::GeneralPreparationScope::ConversionOnly;
		});
		rejects_replay(
				[](auto& changed) { ++changed.source_coefficient_payload_bytes; });
		rejects_replay(
				[](auto& changed) { ++changed.working_coefficient_payload_bytes; });
		rejects_replay(
				[](auto& changed) { ++changed.prepared_coefficient_peak_bytes; });
	}

	SECTION("reported work and memory replay exactly") {
		auto bad_work_counters = finalized->snapshot().work;
		++bad_work_counters.interval_operations;
		++bad_work_counters.total_work_units;
		auto const bad_work = polynomial::SupNormWork{bad_work_counters};
		CHECK_FALSE(general::valid_general_evidence(
				*finalized, make_replay(report, bad_work, memory)));

		auto bad_memory_counters = finalized->snapshot().memory;
		++bad_memory_counters.transition_index_bytes;
		auto const bad_memory =
				polynomial::SupNormMemoryEvidence{bad_memory_counters};
		CHECK_FALSE(general::valid_general_evidence(
				*finalized, make_replay(report, work, bad_memory)));
	}
}
