#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include "native_dispatch.hpp"

namespace bench = test::approximation_bench;
TEST_CASE("Retained constrained candidates require explicit actual-target admission",
          "[approximation][constrained_pipeline]") {
	for (auto const& kind : {std::string{"sequenced"}, std::string{"hpx"}}) {
		auto evidence = test::nlft_bench::ExecutorEvidence{};
		evidence.kind = kind;
		evidence.effective_workers = kind == "hpx" ? 2U : 1U;
		if (kind == "hpx") {
			evidence.requested_workers = 2;
			evidence.hpx_version = QUEST_QSVT_BENCH_HPX_VERSION;
			evidence.scheduler = "local-priority-fifo";
			evidence.pool = "default";
		}
		auto owner = test::nlft_bench::ExecutorOwner::create(evidence);
		INFO("executor: " << kind);
		INFO("executor setup: " << (owner ? "ready" : owner.error()));
		REQUIRE(owner);
		for (auto const& method : {std::string{"constrained_lp"}, std::string{"constrained_exchange"}}) {
			auto request = bench::Request{};
			request.method = method;
			request.executor = kind;
			request.workers = evidence.effective_workers;
			request.route = "phases";
			request.target = "sign";
			request.degree = 3;
			request.parity = "odd";
			request.fitting_set = {{-1, -0.5}, {0.5, 1}};
			request.strict_slack = 1.0 / 16;
			request.output_scale = 15.0 / 16;
			request.max_iterations = 1;
			request.constructor_parameters.global_bound = 15.0 / 16;
			request.constructor_parameters.sampling_nodes = 2;
			request.constructor_parameters.separation_nodes = 129;
			request.constructor_parameters.retain_candidate_on_failure = true;
			auto failed = (*owner)->visit([&](auto const& executor) { return bench::run_phase(request, executor); });
			INFO("method: " << method);
			INFO("status: " << failed.status);
			INFO("failure stage: " << (failed.failure ? failed.failure->stage : "none"));
			INFO("failure code: " << (failed.failure ? failed.failure->code : "none"));
			INFO("optimizer termination: " << failed.optimizer_termination.value_or("none"));
			REQUIRE(failed.failure);
			CHECK(failed.failure->stage == "approximation");
			CHECK(failed.status == "nonconvergence");
			REQUIRE(failed.stored_coefficients.size() == 4);
			CHECK_THAT(bench::parse_scalar(failed.stored_coefficients[1]), Catch::Matchers::WithinAbs(1.25, 2e-10));
			CHECK_THAT(bench::parse_scalar(failed.stored_coefficients[3]), Catch::Matchers::WithinAbs(-0.3125, 2e-10));
			CHECK(failed.actual_degree == 3);
			CHECK_FALSE(failed.numerical_completed);
			CHECK(failed.admitted_target.empty());
			CHECK(failed.phases.empty());
			CHECK_FALSE(failed.admitted_gap_lower_bound);
			CHECK_FALSE(failed.minimax_lower_bound);
			CHECK_FALSE(failed.minimax_optimality_gap);
			CHECK_FALSE(failed.fitting_uniform_upper_bound);
			// Explicitly submit the retained, already normalized coefficients.
			// Unit fixture scaling preserves their exact binary64 identity.
			auto resubmission = request;
			resubmission.method = "frozen_chebyshev_fixture";
			resubmission.normalization = 1;
			resubmission.strict_slack = 0;
			resubmission.output_scale = 1;
			resubmission.raw_coefficients = failed.stored_coefficients;
			auto admission = (*owner)->visit([&](auto const& executor) { return bench::run_phase(resubmission, executor); });
			INFO("resubmission status: " << admission.status);
			REQUIRE(admission.failure);
			CHECK(admission.failure->stage == "admission");
			CHECK(admission.status == "proven_noncontractive");
			CHECK(admission.stored_coefficients == failed.stored_coefficients);
			CHECK_FALSE(admission.numerical_completed);
			CHECK(admission.phases.empty());
			CHECK_FALSE(admission.admitted_gap_lower_bound);
		}
		auto near = bench::Request{};
		near.method = "frozen_chebyshev_fixture";
		near.executor = kind;
		near.workers = evidence.effective_workers;
		near.route = "phases";
		near.parity = "even";
		near.raw_coefficients = {bench::scalar_text(63.0 / 64)};
		near.required_contractivity_margin = 1.0 / 32;
		auto insufficient = (*owner)->visit([&](auto const& executor) { return bench::run_phase(near, executor); });
		INFO("near-saturation status: " << insufficient.status);
		REQUIRE(insufficient.failure);
		CHECK(insufficient.failure->stage == "admission");
		CHECK(insufficient.status == "unresolved_admission");
		CHECK_FALSE(insufficient.numerical_completed);
		CHECK(insufficient.phases.empty());
		CHECK_FALSE(insufficient.admitted_gap_lower_bound);
		REQUIRE((*owner)->finish());
	}
}
