#include <array>
#include <cstdint>
#include <fstream>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "nlft_bench_campaign.hpp"
#include "test_helpers.hpp"

namespace {

using test::nlft_bench::Corpus;
using test::nlft_bench::CorpusCase;
using test::nlft_bench::Scope;
using test::nlft_bench::SolverRoute;

auto small_case(std::string id) -> CorpusCase {
	return CorpusCase{
			.case_id = std::move(id),
			.family = "fixture",
			.source_basis = "Monomial",
			.source_parameters = {},
			.source_minimum_order = 0,
			.source_coefficients_real = {0.1, 0.0, 0.2},
			.source_coefficients_imag = {0.0, 0.0, 0.0},
			.canonical_coefficients_real = {0.1, 0.0, 0.2},
			.canonical_coefficients_imag = {0.0, 0.0, 0.0},
			.canonical_minimum_order = 0,
			.degree = 2,
			.eta_target = 0.5,
			.sup_norm_estimate = 0.3,
			.tags = {},
	};
}

auto canonical_noncontractive_case() -> CorpusCase {
	return CorpusCase{
			.case_id = "industrial_inverse_default_kappa2_degree15",
			.family = "industrial_inverse",
			.source_basis = "Monomial",
			.source_parameters = {},
			.source_minimum_order = 0,
			.source_coefficients_real = {0.0, 5.687499981705958, 0.0,
	                                 -39.00312529727978, 0.0, 147.49218470787685,
	                                 0.0, -336.75880901595315, 0.0,
	                                 476.1441175137327, 0.0, -407.9015577146133,
	                                 0.0, 193.9757595753754, 0.0,
	                                 -39.286229787424425},
			.source_coefficients_imag = std::vector<double>(16, 0.0),
			.canonical_coefficients_real =
					{0.0, 5.687499981705958, 0.0, -39.00312529727978, 0.0,
	         147.49218470787685, 0.0, -336.75880901595315, 0.0, 476.1441175137327,
	         0.0, -407.9015577146133, 0.0, 193.9757595753754, 0.0,
	         -39.286229787424425},
			.canonical_coefficients_imag = std::vector<double>(16, 0.0),
			.canonical_minimum_order = 0,
			.degree = 15,
			.eta_target = 0.5,
			.sup_norm_estimate = 1646.2492835939615,
			.tags = {},
	};
}

template <typename Target>
concept CompletesTarget = requires(Target const& target) {
	test::nlft_bench::complete_target(target);
};

auto json_keys(glz::generic const& object) -> std::set<std::string> {
	auto result = std::set<std::string>{};
	for (auto const& [key, value] : object.get_object()) {
		static_cast<void>(value);
		result.insert(key);
	}
	return result;
}

}  // namespace

TEST_CASE("Campaign scopes retain the protocol order",
          "[unit][qsp][benchmark][campaign]") {
	auto const scopes = test::nlft_bench::all_scopes();
	REQUIRE(scopes == std::array{Scope::InverseOnly, Scope::CompletionInverse,
	                             Scope::ValidatedRoundtrip, Scope::Solver});
	CHECK(test::nlft_bench::scope_name(scopes[0]) == "inverse_only");
	CHECK(test::nlft_bench::scope_name(scopes[1]) == "completion_inverse");
	CHECK(test::nlft_bench::scope_name(scopes[2]) == "validated_roundtrip");
	CHECK(test::nlft_bench::scope_name(scopes[3]) == "solver");
	CHECK(test::nlft_bench::parse_scope("validated_roundtrip") ==
	      Scope::ValidatedRoundtrip);
	CHECK_FALSE(test::nlft_bench::parse_scope("kernel").has_value());
}

TEST_CASE("Campaign rows use the sample median and unscaled MAD",
          "[unit][qsp][benchmark][campaign]") {
	auto const stats = test::nlft_bench::sample_statistics(
			std::array<std::uint64_t, 5>{140, 80, 130, 100, 90});

	CHECK(stats.median_ns == 100);
	CHECK(stats.mad_ns == 20);
}

TEST_CASE("Solver scope selects phases only for real definite-parity targets",
          "[unit][qsp][benchmark][campaign]") {
	auto real_parity = small_case("real-parity");
	CHECK(test::nlft_bench::solver_route(real_parity) == SolverRoute::Phases);

	auto mixed_parity = real_parity;
	mixed_parity.canonical_coefficients_real[1] = 0.05;
	CHECK(test::nlft_bench::solver_route(mixed_parity) == SolverRoute::Controls);

	auto complex_target = real_parity;
	complex_target.canonical_coefficients_imag[2] = 0.01;
	CHECK(test::nlft_bench::solver_route(complex_target) ==
	      SolverRoute::Controls);
}

TEST_CASE("Analytic admission evidence follows the selected solver endpoint",
          "[unit][qsp][benchmark][campaign][admission]") {
	auto invalid = canonical_noncontractive_case();
	REQUIRE(test::nlft_bench::has_analytic_noncontractivity_evidence(invalid));
	REQUIRE(test::nlft_bench::solver_route(invalid) == SolverRoute::Phases);
	CHECK_FALSE(test::nlft_bench::expects_admission_error(invalid, Scope::Solver,
	                                                      SolverRoute::Phases));
	CHECK(test::nlft_bench::expects_admission_error(invalid, Scope::Solver,
	                                                SolverRoute::Controls));
	CHECK(test::nlft_bench::expects_admission_error(invalid, Scope::InverseOnly,
	                                                SolverRoute::Phases));
	auto phase_poly =
			test::nlft_bench::build_solver_polynomial(invalid, SolverRoute::Phases);
	REQUIRE(phase_poly);
	REQUIRE(std::holds_alternative<test::nlft_bench::monomial_poly>(*phase_poly));
	auto phases =
			test::nlft_bench::run_phase_solver_once(*phase_poly, invalid.degree);
	REQUIRE(phases);
	CHECK(test::nlft_bench::validate_phase_report(*phases, *phase_poly));

	auto control_poly =
			test::nlft_bench::build_solver_polynomial(invalid, SolverRoute::Controls);
	REQUIRE(control_poly);
	REQUIRE(
			std::holds_alternative<test::nlft_bench::laurent_poly>(*control_poly));
	auto controls =
			test::nlft_bench::run_solver_once(*control_poly, invalid.degree);
	REQUIRE_FALSE(controls);
	CHECK(controls.error().stage == "admission");
	CHECK(controls.error().is_admission);

	auto contractive = invalid;
	contractive.sup_norm_estimate = 0.5;
	CHECK_FALSE(test::nlft_bench::expects_admission_error(
			contractive, Scope::InverseOnly, SolverRoute::Phases));
}

TEST_CASE("Bulk selection is corpus-major and supports focused dry runs",
          "[unit][qsp][benchmark][campaign]") {
	auto corpus = Corpus{.schema_version = "0.1.0",
	                     .campaign_profile = "fixture",
	                     .seed = 7,
	                     .generation_timestamp_utc = "2026-08-13T12:00:00Z",
	                     .cases = {small_case("alpha"), small_case("beta")}};

	auto const all =
			test::nlft_bench::select_work(corpus, std::nullopt, std::nullopt);
	REQUIRE(all.has_value());
	REQUIRE(all->size() == 8);
	CHECK((*all)[0].case_index == 0);
	CHECK((*all)[0].scope == Scope::InverseOnly);
	CHECK((*all)[3].case_index == 0);
	CHECK((*all)[3].scope == Scope::Solver);
	CHECK((*all)[4].case_index == 1);
	CHECK((*all)[4].scope == Scope::InverseOnly);

	auto const focused = test::nlft_bench::select_work(
			corpus, std::string_view{"beta"}, Scope::CompletionInverse);
	REQUIRE(focused.has_value());
	REQUIRE(focused->size() == 1);
	CHECK(focused->front().case_index == 1);
	CHECK(focused->front().scope == Scope::CompletionInverse);

	auto const missing = test::nlft_bench::select_work(
			corpus, std::string_view{"absent"}, std::nullopt);
	CHECK_FALSE(missing.has_value());
}

TEST_CASE("Corpus hashing checks the bytes loaded by the campaign",
          "[unit][qsp][benchmark][campaign]") {
	auto temporary = test::support::TempDirectory::create("nlft-campaign-hash");
	REQUIRE(temporary.has_value());
	auto path = temporary->child("corpus.json");
	REQUIRE(path.has_value());
	{
		std::ofstream output(*path, std::ios::binary);
		REQUIRE(output.is_open());
		output << "abc";
	}

	auto const digest = test::nlft_bench::sha256_file(*path);
	REQUIRE(digest.has_value());
	CHECK(*digest ==
	      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST_CASE("Successful campaign rows retain raw samples and robust summaries",
          "[unit][qsp][benchmark][campaign]") {
	auto item = small_case("row-success");
	auto context = test::nlft_bench::RowContext{
			.run_id = "run-candidate-openmp-4",
			.implementation = {.label = "candidate_openmp_4",
	                       .git_commit = std::string(40, 'a'),
	                       .git_dirty = false},
			.corpus = {.path = "corpus.json",
	               .sha256 = std::string(64, 'b'),
	               .bytes = 123,
	               .schema_version = "0.1.0",
	               .profile = "full",
	               .seed = 1337},
			.provenance_sha256 = std::string(64, 'c'),
			.build_stamp_sha256 = std::string(64, 'd'),
			.openmp_available = true,
			.requested_threads = 4,
			.effective_max_threads = 4,
			.cutoffs = test::nlft_bench::BuildCutoffs{.nlft_coefficients = 2048,
	                                              .weiss_pointwise = 16384,
	                                              .weiss_residual_pairs = 65536},
	};
	auto row = test::nlft_bench::make_result_row(
			context, item, Scope::ValidatedRoundtrip, SolverRoute::Controls,
			"2026-08-13T12:00:00Z");
	test::nlft_bench::finish_success(row, {140, 80, 130, 100, 90},
	                                 {.completion_error_l2 = 1.0e-12,
	                                  .inlft_error_l2 = 2.0e-12,
	                                  .inlft_error_linf = 3.0e-12,
	                                  .gamma_count = 3,
	                                  .solver_response_linf = std::nullopt});

	CHECK(row.schema_version == "0.3.0");
	CHECK(row.scope == "validated_roundtrip");
	CHECK(row.duration_ns == 100);
	CHECK(row.median_ns == 100);
	CHECK(row.mad_ns == 20);
	CHECK(row.duration_samples_ns ==
	      std::vector<std::uint64_t>{140, 80, 130, 100, 90});
	REQUIRE(row.metrics.has_value());
	CHECK(row.metrics->gamma_count == 3);
	CHECK(row.execution_route.task_cutoff_coefficients == 2048);
	CHECK(row.execution_route.weiss_pointwise_cutoff == 16384);
	CHECK(row.execution_route.weiss_residual_pair_cutoff == 65536);
	CHECK(row.execution_route.phases ==
	      std::vector<std::string>{"weiss_completion", "inverse_nlft",
	                               "forward_nlft", "validation"});
	CHECK(row.build_stamp_sha256 == std::string(64, 'd'));
}

TEST_CASE("Expected-invalid rows remain untimed admission evidence",
          "[unit][qsp][benchmark][campaign]") {
	auto item = small_case("row-invalid");
	auto context = test::nlft_bench::RowContext{
			.run_id = "run-baseline",
			.implementation = {.label = "baseline",
	                       .git_commit = std::string(40, 'a'),
	                       .git_dirty = false},
			.corpus = {.path = "corpus.json",
	               .sha256 = std::string(64, 'b'),
	               .bytes = 123,
	               .schema_version = "0.1.0",
	               .profile = "full",
	               .seed = 1337},
			.provenance_sha256 = std::string(64, 'c'),
			.build_stamp_sha256 = std::string(64, 'd'),
			.openmp_available = false,
			.requested_threads = std::nullopt,
			.effective_max_threads = 1,
			.cutoffs = std::nullopt,
	};
	auto row = test::nlft_bench::make_result_row(
			context, item, Scope::InverseOnly, SolverRoute::Phases,
			"2026-08-13T12:00:00Z");
	test::nlft_bench::finish_error(row, "admission");

	CHECK(row.status == "error");
	CHECK(row.error_stage == "admission");
	CHECK_FALSE(row.duration_ns.has_value());
	CHECK_FALSE(row.median_ns.has_value());
	CHECK_FALSE(row.mad_ns.has_value());
	CHECK(row.duration_samples_ns.empty());
	CHECK_FALSE(row.metrics.has_value());
	CHECK_FALSE(row.execution_route.task_cutoff_coefficients.has_value());
	CHECK_FALSE(row.execution_route.weiss_pointwise_cutoff.has_value());
	CHECK_FALSE(row.execution_route.weiss_residual_pair_cutoff.has_value());
}

TEST_CASE("Serialized campaign rows retain every required nullable member",
          "[unit][qsp][benchmark][campaign][serialization]") {
	auto temporary =
			test::support::TempDirectory::create("nlft-campaign-row-json");
	REQUIRE(temporary.has_value());
	auto output = temporary->child("rows.jsonl");
	REQUIRE(output.has_value());

	auto const item = small_case("serialized-row");
	auto const context = test::nlft_bench::RowContext{
			.run_id = "run-baseline",
			.implementation = {.label = "baseline",
	                       .git_commit = std::string(40, 'a'),
	                       .git_dirty = false},
			.corpus = {.path = "data/corpus.json",
	               .sha256 = std::string(64, 'b'),
	               .bytes = 123,
	               .schema_version = "0.1.0",
	               .profile = "full",
	               .seed = 1337},
			.provenance_sha256 = std::string(64, 'c'),
			.build_stamp_sha256 = std::string(64, 'd'),
			.openmp_available = false,
			.requested_threads = std::nullopt,
			.effective_max_threads = 1,
			.cutoffs = std::nullopt,
	};
	auto success = test::nlft_bench::make_result_row(
			context, item, Scope::InverseOnly, SolverRoute::Phases,
			"2026-08-14T12:00:00Z");
	test::nlft_bench::finish_success(success, {80, 90, 100, 130, 140},
	                                 {.completion_error_l2 = 1.0e-12,
	                                  .inlft_error_l2 = 2.0e-12,
	                                  .inlft_error_linf = 3.0e-12,
	                                  .gamma_count = 3,
	                                  .solver_response_linf = std::nullopt});
	REQUIRE(test::nlft_bench::append_jsonl(*output, success).has_value());

	auto error = test::nlft_bench::make_result_row(
			context, item, Scope::CompletionInverse, SolverRoute::Phases,
			"2026-08-14T12:00:01Z");
	test::nlft_bench::finish_error(error, "inverse");
	REQUIRE(test::nlft_bench::append_jsonl(*output, error).has_value());

	auto input = std::ifstream{*output};
	REQUIRE(input.is_open());
	auto success_line = std::string{};
	auto error_line = std::string{};
	auto trailing = std::string{};
	REQUIRE(static_cast<bool>(std::getline(input, success_line)));
	REQUIRE(static_cast<bool>(std::getline(input, error_line)));
	CHECK_FALSE(static_cast<bool>(std::getline(input, trailing)));

	auto const success_json = glz::read_json<glz::generic>(success_line);
	auto const error_json = glz::read_json<glz::generic>(error_line);
	REQUIRE(success_json.has_value());
	REQUIRE(error_json.has_value());

	auto const row_keys = std::set<std::string>{"schema_version",
	                                            "run_id",
	                                            "implementation",
	                                            "corpus",
	                                            "case_id",
	                                            "family",
	                                            "source_basis",
	                                            "degree",
	                                            "scope",
	                                            "mode",
	                                            "status",
	                                            "error_stage",
	                                            "duration_ns",
	                                            "median_ns",
	                                            "mad_ns",
	                                            "warmup_count",
	                                            "sample_count",
	                                            "duration_samples_ns",
	                                            "execution_route",
	                                            "metrics",
	                                            "provenance_sha256",
	                                            "build_stamp_sha256",
	                                            "timestamp_utc"};
	auto const route_keys = std::set<std::string>{"openmp_available",
	                                              "requested_threads",
	                                              "effective_max_threads",
	                                              "task_cutoff_coefficients",
	                                              "weiss_pointwise_cutoff",
	                                              "weiss_residual_pair_cutoff",
	                                              "phases"};
	auto const metric_keys = std::set<std::string>{
			"completion_error_l2", "inlft_error_l2", "inlft_error_linf",
			"gamma_count", "solver_response_linf"};
	auto const implementation_keys =
			std::set<std::string>{"label", "git_commit", "git_dirty"};
	auto const corpus_keys = std::set<std::string>{
			"path", "sha256", "bytes", "schema_version", "profile", "seed"};

	for (auto const* document : {&*success_json, &*error_json}) {
		REQUIRE(document->is_object());
		CHECK(json_keys(*document) == row_keys);
		REQUIRE((*document)["implementation"].is_object());
		CHECK(json_keys((*document)["implementation"]) == implementation_keys);
		REQUIRE((*document)["corpus"].is_object());
		CHECK(json_keys((*document)["corpus"]) == corpus_keys);
		REQUIRE((*document)["execution_route"].is_object());
		CHECK(json_keys((*document)["execution_route"]) == route_keys);
		CHECK((*document)["execution_route"]["requested_threads"].is_null());
		CHECK((*document)["execution_route"]["task_cutoff_coefficients"].is_null());
		CHECK((*document)["execution_route"]["weiss_pointwise_cutoff"].is_null());
		CHECK(
				(*document)["execution_route"]["weiss_residual_pair_cutoff"].is_null());
	}

	CHECK((*success_json)["error_stage"].is_null());
	CHECK((*success_json)["duration_samples_ns"].is_array());
	CHECK((*success_json)["duration_samples_ns"].get_array().size() == 5);
	REQUIRE((*success_json)["metrics"].is_object());
	CHECK(json_keys((*success_json)["metrics"]) == metric_keys);
	CHECK((*success_json)["metrics"]["solver_response_linf"].is_null());

	CHECK((*error_json)["duration_ns"].is_null());
	CHECK((*error_json)["median_ns"].is_null());
	CHECK((*error_json)["mad_ns"].is_null());
	CHECK((*error_json)["duration_samples_ns"].is_array());
	CHECK((*error_json)["duration_samples_ns"].get_array().empty());
	CHECK((*error_json)["metrics"].is_null());
}

TEST_CASE("Campaign harness describes its compiled numerical backend",
          "[unit][qsp][benchmark][campaign][build]") {
	auto const description = test::nlft_bench::current_build_description();

	CHECK(description.schema_version == "0.1.0");
	CHECK(description.api_generation == "0.4");
	CHECK(description.project_version == "0.4.0");
	CHECK(description.build_identity_sha256.size() == 64);
	REQUIRE(description.cutoffs.has_value());
	CHECK(description.cutoffs->nlft_coefficients == 2048);
	CHECK(description.cutoffs->weiss_pointwise == 16384);
	CHECK(description.cutoffs->weiss_residual_pairs == 65536);
	CHECK(description.openmp_compiled == description.uses_openmp);
}

TEST_CASE("Solver rows expose the selected public synthesis route",
          "[unit][qsp][benchmark][campaign]") {
	CHECK(
			test::nlft_bench::execution_phases(Scope::Solver, SolverRoute::Phases) ==
			std::vector<std::string>{"disc_norm_admission", "weiss_completion",
	                             "inverse_nlft", "forward_nlft",
	                             "phase_synthesis"});
	CHECK(test::nlft_bench::execution_phases(Scope::Solver,
	                                         SolverRoute::Controls) ==
	      std::vector<std::string>{"disc_norm_admission", "weiss_completion",
	                               "inverse_nlft", "forward_nlft",
	                               "control_synthesis"});
}

TEST_CASE("Dry-run plans are deterministic and are not campaign rows",
          "[unit][qsp][benchmark][campaign]") {
	auto const line = test::nlft_bench::work_plan_line("dry-run", Scope::Solver,
	                                                   SolverRoute::Phases);

	CHECK(line == "dry-run\tsolver\tphases");
	CHECK(line.find("schema_version") == std::string::npos);
}

TEST_CASE("Campaign execution rejects mismatched OpenMP environments",
          "[unit][qsp][benchmark][campaign]") {
	CHECK_FALSE(test::nlft_bench::environment_error(false, std::nullopt, 1, false)
	                .has_value());
	CHECK_FALSE(
			test::nlft_bench::environment_error(true, 4, 4, false).has_value());
	CHECK(test::nlft_bench::environment_error(true, std::nullopt, 4, false) ==
	      "OpenMP configurations require --requested-threads");
	CHECK(test::nlft_bench::environment_error(false, 4, 1, false) ==
	      "serial configurations must not request OpenMP threads");
	CHECK(test::nlft_bench::environment_error(true, 4, 2, false) ==
	      "effective OpenMP thread capacity is below the request");
	CHECK(test::nlft_bench::environment_error(true, 4, 4, true) ==
	      "OMP_DYNAMIC must be FALSE");
}

TEST_CASE("Analytic noncontractivity is fixed by corpus admission evidence",
          "[unit][qsp][benchmark][campaign]") {
	auto valid = small_case("valid");
	valid.sup_norm_estimate = 1.0;
	CHECK_FALSE(test::nlft_bench::has_analytic_noncontractivity_evidence(valid));
	auto invalid = valid;
	invalid.sup_norm_estimate = 1.0001;
	CHECK(test::nlft_bench::has_analytic_noncontractivity_evidence(invalid));
}

TEST_CASE(
		"Timed completion accepts only a canonical target prepared beforehand",
		"[unit][qsp][benchmark][campaign]") {
	using test::nlft_bench::CanonicalTarget;
	using test::nlft_bench::CompletionState;
	using test::nlft_bench::poly_variant;
	using test::nlft_bench::StageError;

	static_assert(std::is_same_v<decltype(test::nlft_bench::prepare_target(
																	 std::declval<poly_variant const&>(), 10)),
	                             std::expected<CanonicalTarget, StageError>>);
	static_assert(std::is_same_v<decltype(test::nlft_bench::complete_target(
																	 std::declval<CanonicalTarget const&>())),
	                             std::expected<CompletionState, StageError>>);
	static_assert(!CompletesTarget<poly_variant>);

	SUCCEED();
}

TEST_CASE("Completion preserves typed noncontractive admission failures",
          "[unit][qsp][benchmark][campaign][admission]") {
	auto item = small_case("noncontractive");
	item.canonical_coefficients_real = {2.0};
	item.canonical_coefficients_imag = {0.0};
	item.degree = 0;
	auto poly = test::nlft_bench::build_case_polynomial(item, "canonical");
	REQUIRE(poly);
	auto target = test::nlft_bench::prepare_target(*poly, item.degree);
	REQUIRE(target);
	auto completion = test::nlft_bench::complete_target(*target);
	REQUIRE_FALSE(completion);
	CHECK(completion.error().stage == "admission");
	CHECK(completion.error().code == "InvalidPolynomial");
	CHECK(completion.error().is_admission);

	item.canonical_coefficients_real = {0.9999};
	poly = test::nlft_bench::build_case_polynomial(item, "canonical");
	REQUIRE(poly);
	target = test::nlft_bench::prepare_target(*poly, item.degree);
	REQUIRE(target);
	completion = test::nlft_bench::complete_target(*target, 1.0e-3);
	REQUIRE_FALSE(completion);
	CHECK(completion.error().stage == "completion");
	CHECK(completion.error().code == "InsufficientContractivityMargin");
	CHECK_FALSE(completion.error().is_admission);
}

TEST_CASE(
		"Solver response checks reject same-size phase and control corruption",
		"[unit][qsp][benchmark][campaign][solver-response]") {
	auto phase_item = small_case("phase-response");
	auto phase_poly = test::nlft_bench::build_solver_polynomial(
			phase_item, SolverRoute::Phases);
	REQUIRE(phase_poly);
	CHECK(std::holds_alternative<test::nlft_bench::monomial_poly>(*phase_poly));

	auto phases =
			test::nlft_bench::run_phase_solver_once(*phase_poly, phase_item.degree);
	REQUIRE(phases);
	REQUIRE(test::nlft_bench::validate_phase_report(*phases, *phase_poly));
	auto const phase_values = phases->phases().values();
	auto changed_phases =
			std::vector<double>{phase_values.begin(), phase_values.end()};
	REQUIRE_FALSE(changed_phases.empty());
	changed_phases.front() += 0.1;
	auto changed_phase_result = test::nlft_bench::validate_phase_response(
			std::span<double const>{changed_phases}, *phase_poly,
			test::nlft_bench::api::phase_response_bound(*phases));
	CHECK_FALSE(changed_phase_result);

	auto control_item = small_case("control-response");
	control_item.canonical_coefficients_real[1] = 0.05;
	control_item.canonical_coefficients_imag[1] = 0.02;
	auto control_poly = test::nlft_bench::build_solver_polynomial(
			control_item, SolverRoute::Controls);
	REQUIRE(control_poly);
	CHECK(std::holds_alternative<test::nlft_bench::laurent_poly>(*control_poly));
	auto controls =
			test::nlft_bench::run_solver_once(*control_poly, control_item.degree);
	REQUIRE(controls);
	auto observed_control_response = test::nlft_bench::validate_control_response(
			controls->controls().gates, *control_poly, 5.0e-8);
	REQUIRE(observed_control_response);
	CHECK(*observed_control_response <= 5.0e-8);
	REQUIRE(test::nlft_bench::validate_control_report(*controls, *control_poly));
	auto monomial_control_poly =
			test::nlft_bench::build_case_polynomial(control_item, "canonical");
	REQUIRE(monomial_control_poly);
	auto preprocessed_controls = test::nlft_bench::run_solver_once(
			*monomial_control_poly, control_item.degree);
	REQUIRE(preprocessed_controls);
	CHECK(test::nlft_bench::max_abs_diff(
						test::nlft_bench::api::reflection_target(
								preprocessed_controls->reflection()),
						std::get<test::nlft_bench::laurent_poly>(*control_poly)) > 1.0e-3);
	auto changed_controls = controls->controls().gates;
	REQUIRE_FALSE(changed_controls.empty());
	changed_controls.front().setZero();
	auto changed_control_result = test::nlft_bench::validate_control_response(
			changed_controls, *control_poly,
			test::nlft_bench::api::solver_tolerance(*controls));
	CHECK_FALSE(changed_control_result);

	auto invalid_terminal = controls->controls();
	invalid_terminal.gates.back() =
			(Eigen::Matrix2cd{} << 1.0, 0.0, 0.0, std::complex<double>{0.0, 1.0})
					.finished();
	CHECK_FALSE(
			test::nlft_bench::validate_control_sequence(std::move(invalid_terminal)));
}

TEST_CASE("Unexpected invalid-case stages retain an untimed diagnostic row",
          "[unit][qsp][benchmark][campaign][admission]") {
	auto item = small_case("unexpected-stage");
	auto context = test::nlft_bench::RowContext{
			.run_id = "run-baseline",
			.implementation = {.label = "baseline",
	                       .git_commit = std::string(40, 'a'),
	                       .git_dirty = false},
			.corpus = {.path = "corpus.json",
	               .sha256 = std::string(64, 'b'),
	               .bytes = 123,
	               .schema_version = "0.1.0",
	               .profile = "full",
	               .seed = 1337},
			.provenance_sha256 = std::string(64, 'c'),
			.build_stamp_sha256 = std::string(64, 'd'),
			.openmp_available = false,
			.requested_threads = std::nullopt,
			.effective_max_threads = 1,
			.cutoffs = std::nullopt,
	};
	auto row = test::nlft_bench::make_result_row(
			context, item, Scope::InverseOnly, SolverRoute::Phases,
			"2026-08-13T12:00:00Z");

	CHECK(test::nlft_bench::finish_expected_invalid(
			row, {.stage = "completion", .code = "ConvergenceFailure"}));
	CHECK(row.status == "error");
	CHECK(row.error_stage == "completion");
	CHECK_FALSE(row.duration_ns.has_value());
}
