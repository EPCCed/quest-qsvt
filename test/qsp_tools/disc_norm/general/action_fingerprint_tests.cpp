#include "general_evidence_test_support.hpp"

using namespace qsp_disc_norm_general_test;

TEST_CASE("General evidence action plans and report seals have private gates",
          "[unit][supnorm][disc][general][evidence][types]") {
	using Certificate = general::GeneralEvidenceCertificate<Real>;

	STATIC_REQUIRE_FALSE(std::default_initializable<general::GeneralActionPlan>);
	STATIC_REQUIRE_FALSE(std::is_aggregate_v<general::GeneralActionPlan>);
	STATIC_REQUIRE_FALSE(
			std::constructible_from<
					general::GeneralActionPlan, general::GeneralPlanKind,
					general::GeneralWorkDelta, general::GeneralTrimExecutionPlan,
					std::optional<general::GeneralCoverProjection>>);
	STATIC_REQUIRE_FALSE(
			std::default_initializable<general::GeneralReportSeal<Real>>);
	STATIC_REQUIRE_FALSE(std::is_aggregate_v<general::GeneralReportSeal<Real>>);
	STATIC_REQUIRE_FALSE(std::default_initializable<Certificate>);
	STATIC_REQUIRE_FALSE(std::is_aggregate_v<Certificate>);

	CHECK(Access::native_completion_plan().kind() ==
	      general::GeneralPlanKind::NativeCompletion);
	CHECK(Access::conversion_and_classification().kind() ==
	      general::GeneralPlanKind::ConversionAndClassification);
	CHECK(Access::trim_execution(canonical_trim()).kind() ==
	      general::GeneralPlanKind::TrimExecution);
}

TEST_CASE("Native-only fingerprints bind an absent working lifetime",
          "[unit][supnorm][disc][general][evidence][fingerprint][native]") {
	auto const native = make_native_fingerprint();
	REQUIRE(general::valid_general_fingerprint(native));

	SECTION("all working-lifetime quantities are exactly zero") {
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 1)));
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 0, 1)));
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 1)));
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 1)));
	}

	SECTION("source capacity and payload remain exact") {
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count + 1)));
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes + 1)));
	}

	SECTION("native support is unconverted and retained exactly") {
		auto const changed = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Chebyshev,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, source_count},
				polynomial::CoefficientSupport{0, 2, source_count},
				polynomial::CoefficientSupport{0, 2, source_count}};
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0, changed)));

		auto const changed_working_basis = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, source_count},
				std::nullopt,
				polynomial::CoefficientSupport{0, 2, source_count}};
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 0, 0, source_payload_bytes, 0,
				                        0, changed_working_basis)));

		auto const changed_retained = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Chebyshev,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, source_count},
				std::nullopt,
				polynomial::CoefficientSupport{0, 1, 2}};
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0, changed_retained)));

		auto const invalid_basis = static_cast<polynomial::Basis>(
				std::numeric_limits<std::uint8_t>::max());
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 0, 0, source_payload_bytes, 0,
				                        0, make_preconversion_support(invalid_basis))));
	}

	SECTION("native completion has an unapplied zero tail") {
		auto const applied = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero,
				Real{},
				true,
				0,
				Real{},
				Real{}};
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 0, 0, source_payload_bytes, 0,
				                        0, std::nullopt, applied)));

		auto const nonzero_discard = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero,
				Real{},
				false,
				1,
				Real{},
				Real{}};
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 0, 0, source_payload_bytes, 0,
				                        0, std::nullopt, nonzero_discard)));

		auto const nonzero_bound = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero,
				Real{},
				false,
				0,
				Real{1},
				Real{1}};
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 0, 0, source_payload_bytes, 0,
				                        0, std::nullopt, nonzero_bound)));
	}

	SECTION("native-only scope is action-sealed") {
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0, std::nullopt,
				std::nullopt, general::GeneralPreparationScope::ConversionOnly)));
	}

	SECTION(
			"a 32-bit source may fit even when conversion cannot be represented") {
		if constexpr (sizeof(std::size_t) == 4) {
			constexpr auto large_count = std::size_t{1} << 27U;
			constexpr auto large_source_bytes =
					large_count * sizeof(std::complex<Real>);
			auto const large_support = polynomial::SupNormSupportEvidence<Real>{
					polynomial::Basis::Chebyshev,
					polynomial::Basis::Chebyshev,
					polynomial::BasisParams<Real>{},
					polynomial::ExponentRange{
							0, static_cast<int>(large_count - std::size_t{1})},
					polynomial::CoefficientSupport{
							0, static_cast<int>(large_count - std::size_t{1}), large_count},
					std::nullopt,
					polynomial::CoefficientSupport{
							0, static_cast<int>(large_count - std::size_t{1}), large_count}};
			REQUIRE_FALSE(general::implementation::conversion_peak_bytes<Real>(
					polynomial::Basis::Chebyshev, large_count));
			CHECK(general::valid_general_fingerprint(make_native_fingerprint(
					{}, large_count, 0, 0, large_source_bytes, 0, 0, large_support)));
		} else {
			SUCCEED("32-bit representability guard is compile-time exercised");
		}
	}
}

TEST_CASE("General fingerprints enforce centered-unit route invariants",
          "[unit][supnorm][disc][general][evidence][fingerprint][validation]") {
	auto check_centered_native = [](polynomial::Basis basis) {
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0,
				make_preconversion_support(basis), std::nullopt,
				general::GeneralPreparationScope::NativeOnly, {0.0, 0.0}, 1.0)));
	};
	auto check_centered_preparation = [](polynomial::Basis basis,
	                                     general::GeneralPreparationScope scope) {
		auto const retained =
				scope == general::GeneralPreparationScope::ConversionOnly
		        ? source_count
		        : active_count;
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				basis, scope, retained, source_count, source_count,
				source_payload_bytes, dense_working_bytes, std::nullopt, {},
				std::nullopt, std::nullopt, std::nullopt, {0.0, 0.0}, 1.0)));
	};

	for (auto const basis :
	     {polynomial::Basis::Monomial, polynomial::Basis::Laurent}) {
		check_centered_native(basis);
		check_centered_preparation(
				basis, general::GeneralPreparationScope::ConversionOnly);
		check_centered_preparation(
				basis, general::GeneralPreparationScope::ConversionAndTrim);
	}

	SECTION("Chebyshev and non-centered ordinary routes remain admissible") {
		CHECK(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				std::nullopt, {}, std::nullopt, std::nullopt, std::nullopt, {0.0, 0.0},
				1.0)));
		CHECK(general::valid_general_fingerprint(monomial_full_fingerprint()));
	}
}

TEST_CASE("Native completion rejects analytic-route evidence",
          "[unit][supnorm][disc][general][evidence][native][validation]") {
	auto completion_rejected = [](Fingerprint const& fingerprint) {
		REQUIRE(general::valid_general_fingerprint(fingerprint));
		CHECK_FALSE(Access::native_completion(fingerprint, baseline(fingerprint))
		                .has_value());
	};

	SECTION("zero support") {
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Chebyshev,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				std::nullopt,
				std::nullopt,
				std::nullopt};
		completion_rejected(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0, support));
	}

	SECTION("constant support") {
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Chebyshev,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 0, 1},
				std::nullopt,
				polynomial::CoefficientSupport{0, 0, 1}};
		completion_rejected(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0, support));
	}

	SECTION("point disc") {
		completion_rejected(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0, std::nullopt,
				std::nullopt, general::GeneralPreparationScope::NativeOnly,
				{0.25, -0.5}, 0.0));
	}

	SECTION("single Monomial or Laurent term") {
		for (auto const basis :
		     {polynomial::Basis::Monomial, polynomial::Basis::Laurent}) {
			auto const support = polynomial::SupNormSupportEvidence<Real>{
					basis,
					basis,
					polynomial::BasisParams<Real>{},
					polynomial::ExponentRange{0, 2},
					polynomial::CoefficientSupport{1, 1, 1},
					std::nullopt,
					polynomial::CoefficientSupport{1, 1, 1}};
			completion_rejected(make_native_fingerprint(
					{}, source_count, 0, 0, source_payload_bytes, 0, 0, support));
		}
	}

	SECTION("an ordinary multi-term native baseline remains admissible") {
		auto const fingerprint = make_native_fingerprint();
		REQUIRE(Access::native_completion(fingerprint, baseline(fingerprint))
		            .has_value());
	}
}

TEST_CASE("General fingerprints bind N K C P and exact logical payloads",
          "[unit][supnorm][disc][general][evidence][fingerprint]") {
	auto const conversion = chebyshev_conversion_fingerprint();
	auto const full = chebyshev_full_fingerprint();
	auto const monomial = monomial_full_fingerprint();
	REQUIRE(general::valid_general_fingerprint(conversion));
	REQUIRE(general::valid_general_fingerprint(full));
	REQUIRE(general::valid_general_fingerprint(monomial));

	SECTION("N is the allocated source and working capacity") {
		CHECK_FALSE(general::valid_general_fingerprint(
				make_fingerprint(polynomial::Basis::Chebyshev,
				                 general::GeneralPreparationScope::ConversionAndTrim,
				                 active_count, source_count + 1)));
		CHECK_FALSE(general::valid_general_fingerprint(
				make_fingerprint(polynomial::Basis::Chebyshev,
				                 general::GeneralPreparationScope::ConversionAndTrim,
				                 active_count, source_count, source_count + 1)));
	}

	SECTION("K is the exact retained support span even when P is recomputed") {
		auto const one_active = make_fingerprint(
				polynomial::Basis::Monomial,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				(7 * rectangle_bytes), {}, 1);
		CHECK_FALSE(general::valid_general_fingerprint(one_active));
	}

	SECTION("source and dense working payloads are exact") {
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes + 1)));
		CHECK_FALSE(general::valid_general_fingerprint(
				make_fingerprint(polynomial::Basis::Chebyshev,
				                 general::GeneralPreparationScope::ConversionAndTrim,
				                 active_count, source_count, source_count,
				                 source_payload_bytes, dense_working_bytes + 1)));
	}

	SECTION("C and P use the source basis lifetime plan") {
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionOnly, source_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_conversion_bytes - 1)));
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Monomial,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				monomial_preparation_bytes - 1)));
	}
}

TEST_CASE("General fingerprints bind representation and tail provenance",
          "[unit][supnorm][disc][general][evidence][fingerprint]") {
	SECTION("a changed working basis requires converted support") {
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, source_count},
				std::nullopt,
				polynomial::CoefficientSupport{0, 2, source_count}};
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, source_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_preparation_bytes, {}, source_count, support)));
	}

	SECTION("converted support stays inside the allocated working range") {
		auto const displaced = polynomial::CoefficientSupport{100, 101, 2};
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, source_count},
				displaced,
				displaced};
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_preparation_bytes, {}, active_count, support)));
	}

	SECTION("same-basis direct copies expose an exact converted descriptor") {
		REQUIRE(general::valid_general_fingerprint(monomial_full_fingerprint()));
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Monomial,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 1, 2},
				polynomial::CoefficientSupport{0, 2, 2},
				polynomial::CoefficientSupport{0, 2, 2}};
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Monomial,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				9 * rectangle_bytes, {}, 3, support)));
	}

	SECTION("applied tails count every allocated slot not proved retained") {
		auto const wrong_tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero,
				Real{},
				true,
				0,
				Real{},
				Real{}};
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_preparation_bytes, {}, active_count, std::nullopt,
				wrong_tail)));
	}

	SECTION("ExactZero retains exactly the converted nonzero support") {
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, source_count},
				polynomial::CoefficientSupport{0, 2, source_count},
				polynomial::CoefficientSupport{0, 1, active_count}};
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_preparation_bytes, {}, active_count, support)));
	}

	SECTION("Threshold cardinality permits internal zeros inside K") {
		auto config = polynomial::SupNormConfig<Real>::create(
				{.tail_policy = polynomial::CoefficientTailPolicy::Threshold,
				 .coefficient_threshold = 0.25});
		REQUIRE(config.has_value());
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Monomial,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, 2},
				polynomial::CoefficientSupport{0, 2, 2},
				polynomial::CoefficientSupport{0, 2, 1}};
		auto const tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::Threshold, 0.25, true, 2, 0.5, 0.25};
		CHECK(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Monomial,
				general::GeneralPreparationScope::ConversionAndTrim, 1, source_count,
				source_count, source_payload_bytes, dense_working_bytes,
				9 * rectangle_bytes, *config, 3, support, tail)));
	}
}

TEST_CASE("Unapplied tails are evidence only for rejected preparation",
          "[unit][supnorm][disc][general][evidence][prepare][tail]") {
	SECTION("rejected Stage A may retain pre-conversion provenance") {
		auto const fingerprint = make_preconversion_fingerprint(
				config_with_caps(chebyshev_conversion_logical_bytes - 1));
		auto const retained = baseline(fingerprint);
		auto const prospective = conversion_ready(fingerprint);
		auto const resource =
				resource_for(general::GeneralAction::PrepareWorking,
				             polynomial::SupNormResourceKind::WorkspacePeakBytes,
				             retained, prospective);
		CHECK(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::conversion_and_classification(), retained, prospective,
				std::nullopt, resource));
	}

	SECTION("rejected Stage B may expose classified but unapplied tail data") {
		auto const fingerprint = make_unapplied_full_fingerprint(
				polynomial::Basis::Monomial,
				config_with_caps(monomial_preparation_logical_bytes - 1));
		auto const retained = conversion_ready(fingerprint);
		auto const prospective = prepared(fingerprint);
		auto const resource =
				resource_for(general::GeneralAction::PrepareWorking,
				             polynomial::SupNormResourceKind::WorkspacePeakBytes,
				             retained, prospective);
		CHECK(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(canonical_trim()), retained, prospective,
				std::nullopt, resource));
	}

	SECTION("committed Stage A requires applied tail provenance") {
		auto const fingerprint = make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionOnly, source_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_conversion_bytes, {}, source_count, std::nullopt,
				make_unapplied_tail());
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::conversion_and_classification(), baseline(fingerprint),
				std::nullopt, conversion_ready(fingerprint), std::nullopt));
	}

	SECTION("committed Stage B requires applied tail provenance") {
		auto const fingerprint = make_unapplied_full_fingerprint();
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(canonical_trim()), conversion_ready(fingerprint),
				std::nullopt, prepared(fingerprint), std::nullopt));
	}

	SECTION("initial and direct cover commits require applied tail provenance") {
		auto const fingerprint = make_unapplied_full_fingerprint();
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::InitialBuild, fingerprint,
				Access::initial_build(initial_delta(), initial_projection()),
				prepared(fingerprint), std::nullopt, live_cover(fingerprint),
				std::nullopt));
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::DirectBatch, fingerprint,
				Access::direct_batch(direct_delta(), direct_projection()),
				live_cover(fingerprint), std::nullopt, after_direct(fingerprint),
				std::nullopt));
	}
}

TEST_CASE(
		"General preparation snapshots bind dense active mask and logical peaks",
		"[unit][supnorm][disc][general][evidence][memory]") {
	auto const fingerprint = monomial_full_fingerprint();
	auto const ready = conversion_ready(fingerprint);
	auto const compact = prepared(fingerprint);
	REQUIRE(general::valid_general_snapshot(ready, fingerprint));
	REQUIRE(general::valid_general_snapshot(compact, fingerprint));

	SECTION("ConversionReady owns dense N working rectangles") {
		auto changed = ready;
		++changed.working_storage_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("ConversionReady records C independently") {
		auto changed = ready;
		++changed.memory.prepared_coefficient_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("ConversionReady records the N-byte classification mask") {
		auto changed = ready;
		++changed.memory.transition_index_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("ConversionReady records its simultaneous logical peak") {
		auto changed = ready;
		++changed.memory.logical_workspace_peak_bytes;
		++changed.historical_peak_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("PreparedOnly owns compact K working rectangles") {
		auto changed = compact;
		++changed.working_storage_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("PreparedOnly records P independently") {
		auto changed = compact;
		--changed.memory.prepared_coefficient_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("PreparedOnly retains exactly the N-byte mask") {
		auto changed = compact;
		++changed.memory.transition_index_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("PreparedOnly records the trim logical peak") {
		auto changed = compact;
		--changed.memory.logical_workspace_peak_bytes;
		--changed.historical_peak_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}
}
