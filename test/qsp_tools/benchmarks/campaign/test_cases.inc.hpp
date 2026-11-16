#pragma once

#if (defined(QSP_NLFT_BENCH_CAMPAIGN_CONTRACT_EXECUTOR_TESTS) + \
     defined(QSP_NLFT_BENCH_CAMPAIGN_EXCHANGE_INPUT_TESTS) +    \
     defined(QSP_NLFT_BENCH_CAMPAIGN_ROWS_PROCESS_TESTS) +      \
     defined(QSP_NLFT_BENCH_CAMPAIGN_SOLVER_CORRECTNESS_TESTS)) != 1
#error "Select exactly one NLFT benchmark campaign test group"
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "nlft_bench_campaign.hpp"
#include "nlft_bench_exchange.hpp"
#include "nlft_bench_executor.hpp"
#include "nlft_bench_input_bundle.hpp"
#include "nlft_bench_measurement.hpp"
#include "nlft_bench_oracle.hpp"
#include "nlft_bench_process.hpp"
#include "test_helpers.hpp"

namespace {

using test::nlft_bench::Corpus;
using test::nlft_bench::CorpusCase;
using test::nlft_bench::Scope;
using test::nlft_bench::SolverRoute;

#if defined(QSP_NLFT_BENCH_CAMPAIGN_EXCHANGE_INPUT_TESTS)
auto generator_identity(char marker)
		-> test::nlft_bench::input_bundle::GeneratorIdentity {
	return {.implementation_id = "native-input-generator",
	        .commit = std::string(40, marker),
	        .tree = std::string(40, marker),
	        .source_inventory_sha256 = std::string(64, marker),
	        .build_identity_sha256 = std::string(64, marker),
	        .dependency_identity_sha256 = std::string(64, marker),
	        .binary_sha256 = std::string(64, marker),
	        .stamp_sha256 = std::string(64, marker)};
}
#endif

#if defined(QSP_NLFT_BENCH_CAMPAIGN_CONTRACT_EXECUTOR_TESTS) || \
		defined(QSP_NLFT_BENCH_CAMPAIGN_ROWS_PROCESS_TESTS) ||      \
		defined(QSP_NLFT_BENCH_CAMPAIGN_SOLVER_CORRECTNESS_TESTS)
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
#endif

#if defined(QSP_NLFT_BENCH_CAMPAIGN_CONTRACT_EXECUTOR_TESTS)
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
#endif

#if defined(QSP_NLFT_BENCH_CAMPAIGN_SOLVER_CORRECTNESS_TESTS)
template <typename Target>
concept CompletesTarget = requires(Target const& target) {
	test::nlft_bench::complete_target(target);
};

template <typename State>
concept OwnsTarget = requires(State const& state) { state.target; };

template <typename State>
concept OwnsFactor = requires(State const& state) { state.factor; };

template <typename State>
concept OwnsResourcePolicy =
		requires(State const& state) { state.resource_policy; };

template <typename State>
void check_completion_resource_evidence(State const& state) {
	if constexpr (requires { state.resource_policy.policy_id; }) {
		CHECK(state.resource_policy.policy_id ==
		      "weiss-v1-independent-stage-caps-tolerance-binary64-"
		      "3d719799812dea11-max-iterations-10-grid-1048576-workspace-"
		      "1073741824-work-8589934592");
		CHECK(state.resource_policy.admitted == true);
		REQUIRE(state.resource_policy.logical_work.has_value());
		CHECK(*state.resource_policy.logical_work > 0);
		CHECK(state.resource_policy.work_limit == (std::uint64_t{1} << 33U));
		CHECK(state.resource_policy.workspace_limit_bytes ==
		      (std::uint64_t{1} << 30U));
	} else {
		FAIL("CompletionState discarded the exact Weiss resource evidence");
	}
}
#endif

#if defined(QSP_NLFT_BENCH_CAMPAIGN_ROWS_PROCESS_TESTS)
auto json_keys(glz::generic const& object) -> std::set<std::string> {
	auto result = std::set<std::string>{};
	for (auto const& [key, value] : object.get_object()) {
		static_cast<void>(value);
		result.insert(key);
	}
	return result;
}

auto row_context(bool parallel = false) -> test::nlft_bench::RowContext {
	return {
			.run_id = parallel ? "run-candidate-hpx-4" : "run-baseline",
			.implementation_id = parallel ? "hpx-0.4" : "serial-0.4",
			.build_id = parallel ? "build-hpx-0.4" : "build-serial-0.4",
			.corpus = {.path = "data/corpus.json",
			           .sha256 = std::string(64, 'b'),
			           .bytes = 123,
			           .schema_version = "0.1.0",
			           .profile = "full",
			           .seed = 1337},
			.provenance_sha256 = std::string(64, 'c'),
			.build_stamp_sha256 = std::string(64, 'd'),
			.executor =
					parallel
			        ? test::nlft_bench::ExecutorEvidence{.kind = "hpx",
			                                             .hpx_version = "1.11.0",
			                                             .requested_workers = 4,
			                                             .effective_workers = 4,
			                                             .scheduler =
			                                                 "local-priority-fifo",
			                                             .pool = "default"}
			        : test::nlft_bench::ExecutorEvidence{.kind = "sequenced",
			                                             .hpx_version = std::nullopt,
			                                             .requested_workers =
			                                                 std::nullopt,
			                                             .effective_workers = 1,
			                                             .scheduler = std::nullopt,
			                                             .pool = std::nullopt},
			.cutoffs = parallel ? std::optional{test::nlft_bench::BuildCutoffs{
																.nlft_coefficients = 2048,
																.weiss_pointwise = 16384,
																.weiss_residual_pairs = 65536}}
			                    : std::nullopt,
			.resource_policy = {},
			.warmup_count = 1,
			.sample_count = 5,
	};
}
#endif

}  // namespace

#if defined(QSP_NLFT_BENCH_CAMPAIGN_CONTRACT_EXECUTOR_TESTS)
TEST_CASE("Campaign rows declare the schema-0.4 timing contract",
          "[unit][qsp][benchmark][campaign][schema-0.4]") {
	CHECK(test::nlft_bench::k_schema_version == "0.4.0");

	auto const scopes = test::nlft_bench::all_scopes();
	auto names = std::vector<std::string_view>{};
	std::ranges::transform(scopes, std::back_inserter(names), [](auto scope) {
		return test::nlft_bench::scope_name(scope);
	});
	CHECK(names == std::vector<std::string_view>{
										 "inverse_only", "forward_only", "completion_inverse",
										 "validated_roundtrip", "full_pipeline_numerical"});
}

TEST_CASE("Campaign scopes retain the protocol order",
          "[unit][qsp][benchmark][campaign]") {
	auto const scopes = test::nlft_bench::all_scopes();
	REQUIRE(scopes == std::array{Scope::InverseOnly, Scope::ForwardOnly,
	                             Scope::CompletionInverse,
	                             Scope::ValidatedRoundtrip, Scope::FullPipeline});
	CHECK(test::nlft_bench::scope_name(scopes[0]) == "inverse_only");
	CHECK(test::nlft_bench::scope_name(scopes[1]) == "forward_only");
	CHECK(test::nlft_bench::scope_name(scopes[2]) == "completion_inverse");
	CHECK(test::nlft_bench::scope_name(scopes[3]) == "validated_roundtrip");
	CHECK(test::nlft_bench::scope_name(scopes[4]) == "full_pipeline_numerical");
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
	CHECK_FALSE(test::nlft_bench::expects_admission_error(
			invalid, Scope::FullPipeline, SolverRoute::Phases));
	CHECK(test::nlft_bench::expects_admission_error(invalid, Scope::FullPipeline,
	                                                SolverRoute::Controls));
	CHECK(test::nlft_bench::expects_admission_error(invalid, Scope::InverseOnly,
	                                                SolverRoute::Phases));
	CHECK_FALSE(test::nlft_bench::expects_admission_error(
			invalid, Scope::ForwardOnly, SolverRoute::Phases));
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
	REQUIRE(all->size() == 10);
	CHECK((*all)[0].case_index == 0);
	CHECK((*all)[0].scope == Scope::InverseOnly);
	CHECK((*all)[4].case_index == 0);
	CHECK((*all)[4].scope == Scope::FullPipeline);
	CHECK((*all)[5].case_index == 1);
	CHECK((*all)[5].scope == Scope::InverseOnly);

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

TEST_CASE("Neutral SHA-256 matches independent known answers",
          "[unit][qsp][benchmark][campaign][hash]") {
	auto const empty = std::string_view{};
	auto const abc = std::string_view{"abc"};
	CHECK(test::nlft_bench::hash::hex(test::nlft_bench::hash::sha256(
						std::as_bytes(std::span{empty.data(), empty.size()}))) ==
	      "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	CHECK(test::nlft_bench::hash::hex(test::nlft_bench::hash::sha256(
						std::as_bytes(std::span{abc.data(), abc.size()}))) ==
	      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST_CASE("Typed measurement validates every result outside timing",
          "[unit][qsp][benchmark][campaign][measurement]") {
	auto executions = std::uint32_t{0};
	auto validations = std::uint32_t{0};
	auto ticks = std::int64_t{0};
	auto execute = [&]() -> std::expected<std::uint32_t, std::string> {
		return ++executions;
	};
	auto validate =
			[&](std::uint32_t value) -> std::expected<std::uint32_t, std::string> {
		++validations;
		return value * 2;
	};
	auto now = [&] {
		ticks += 7;
		return std::chrono::steady_clock::time_point{
				std::chrono::nanoseconds{ticks}};
	};

	auto const measured =
			test::nlft_bench::measure_operation(2, 3, execute, validate, now);
	REQUIRE(measured.has_value());
	CHECK(executions == 5);
	CHECK(validations == 5);
	CHECK(measured->last_result == 5);
	CHECK(measured->metrics == 10);
	CHECK(measured->duration_samples_ns == std::vector<std::uint64_t>{7, 7, 7});
}

TEST_CASE("Typed measurement rejects an invalid intermediate result",
          "[unit][qsp][benchmark][campaign][measurement]") {
	auto executions = std::uint32_t{0};
	auto validations = std::uint32_t{0};
	auto ticks = std::int64_t{0};
	auto execute = [&]() -> std::expected<std::uint32_t, std::string> {
		return ++executions;
	};
	auto validate =
			[&](std::uint32_t value) -> std::expected<std::uint32_t, std::string> {
		++validations;
		return value == 2 ? std::unexpected("resource evidence drift")
		                  : std::expected<std::uint32_t, std::string>{value};
	};
	auto now = [&] {
		ticks += 7;
		return std::chrono::steady_clock::time_point{
				std::chrono::nanoseconds{ticks}};
	};

	auto const measured =
			test::nlft_bench::measure_operation(0, 3, execute, validate, now);
	REQUIRE_FALSE(measured.has_value());
	CHECK(measured.error() == "resource evidence drift");
	CHECK(executions == 2);
	CHECK(validations == 2);
}

TEST_CASE("Executor evidence cannot claim an uncompiled HPX route",
          "[unit][qsp][benchmark][campaign][executor]") {
	auto const evidence =
			test::nlft_bench::ExecutorEvidence{.kind = "hpx",
			                                   .hpx_version = "1.11.0",
			                                   .requested_workers = 4,
			                                   .effective_workers = 4,
			                                   .scheduler = "local-priority-fifo",
			                                   .pool = "default"};
	auto const rejected = test::nlft_bench::validate_executor(
			evidence, test::nlft_bench::ExecutorCapabilities{});
	REQUIRE_FALSE(rejected.has_value());
	CHECK(rejected.error() == "HPX executor requires an HPX-routed build");
}

TEST_CASE("Executor evidence admits the closed native HPX policy",
          "[unit][qsp][benchmark][campaign][executor]") {
	auto const evidence =
			test::nlft_bench::ExecutorEvidence{.kind = "hpx",
			                                   .hpx_version = "1.11.0",
			                                   .requested_workers = 4,
			                                   .effective_workers = 4,
			                                   .scheduler = "local-priority-fifo",
			                                   .pool = "default"};
	auto const capabilities =
			test::nlft_bench::ExecutorCapabilities{.hpx = true, .worker_capacity = 4};
	CHECK(test::nlft_bench::validate_executor(evidence, capabilities));

	auto const sequenced =
			test::nlft_bench::ExecutorEvidence{.kind = "sequenced",
			                                   .hpx_version = std::nullopt,
			                                   .requested_workers = std::nullopt,
			                                   .effective_workers = 1,
			                                   .scheduler = std::nullopt,
			                                   .pool = std::nullopt};
	CHECK(test::nlft_bench::validate_executor(sequenced, capabilities));

	auto mismatched = evidence;
	mismatched.effective_workers = 3;
	CHECK_FALSE(test::nlft_bench::validate_executor(mismatched, capabilities));
	auto unsupported = evidence;
	unsupported.scheduler = "local";
	CHECK_FALSE(test::nlft_bench::validate_executor(unsupported, capabilities));
}

TEST_CASE("Native benchmark owns one exact stock HPX runtime when available",
          "[unit][qsp][benchmark][campaign][executor]") {
	auto const affinity = test::nlft_bench::process::observed_affinity();
	if (!affinity || affinity->cpus.size() < 2) {
		SUCCEED("two processing units are unavailable");
		return;
	}

	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto owner = test::nlft_bench::ExecutorOwner::create({
			.kind = "hpx",
			.hpx_version = QUEST_QSVT_BENCH_HPX_VERSION,
			.requested_workers = 2,
			.effective_workers = 2,
			.scheduler = "local-priority-fifo",
			.pool = "default",
	});
	REQUIRE(owner);
	CHECK((*owner)->observed_workers() == 2);
	CHECK((*owner)->visit([](auto const& executor) {
		return std::is_same_v<std::remove_cvref_t<decltype(executor)>,
		                      test::nlft_bench::ExecutorOwner::ScheduledExecutor>;
	}));
	REQUIRE((*owner)->finish());
	REQUIRE((*owner)->finish());
	CHECK(hpx::get_runtime_ptr() == nullptr);
}

TEST_CASE("Native benchmark rejects historical OpenMP routing",
          "[unit][qsp][benchmark][campaign][executor]") {
	auto const evidence =
			test::nlft_bench::ExecutorEvidence{.kind = "openmp",
			                                   .hpx_version = std::nullopt,
			                                   .requested_workers = 4,
			                                   .effective_workers = 4,
			                                   .scheduler = "libomp",
			                                   .pool = "default"};
	auto const rejected = test::nlft_bench::validate_executor(
			evidence, {.hpx = true, .worker_capacity = 4});
	REQUIRE_FALSE(rejected.has_value());
	CHECK(rejected.error() == "executor kind is unsupported by this harness");
}

TEST_CASE("Bounded forward oracle evaluates the transfer recurrence directly",
          "[unit][qsp][benchmark][campaign][oracle]") {
	auto const gamma = std::array{std::complex<double>{0x1p-2, -0x1p-3}};
	auto const oracle = test::nlft_bench::oracle::direct_forward(gamma);
	REQUIRE(oracle.has_value());
	auto const inverse_norm = 1.0 / std::sqrt(1.0 + std::norm(gamma[0]));
	CHECK(oracle->first.offset == 0);
	CHECK(oracle->second.offset == 0);
	REQUIRE(oracle->first.coefficients.size() == 1);
	REQUIRE(oracle->second.coefficients.size() == 1);
	CHECK(oracle->first.coefficients[0] ==
	      std::complex<double>{inverse_norm, 0.0});
	CHECK(oracle->second.coefficients[0] == gamma[0] * inverse_norm);

	auto const pair_gamma = std::array{std::complex<double>{0x1p-2, 0.0},
	                                   std::complex<double>{0.0, 0x1p-1}};
	auto const pair = test::nlft_bench::oracle::direct_forward(pair_gamma);
	REQUIRE(pair.has_value());
	auto const scale = 1.0 / (std::sqrt(1.0 + std::norm(pair_gamma[0])) *
	                          std::sqrt(1.0 + std::norm(pair_gamma[1])));
	CHECK(pair->first.offset == -1);
	CHECK(pair->second.offset == 0);
	CHECK(pair->first.coefficients ==
	      std::vector<std::complex<double>>{
						-pair_gamma[0] * std::conj(pair_gamma[1]) * scale,
						std::complex<double>{scale, 0.0}});
	CHECK(pair->second.coefficients ==
	      std::vector<std::complex<double>>{pair_gamma[0] * scale,
	                                        pair_gamma[1] * scale});

	auto too_large = std::vector<std::complex<double>>(
			test::nlft_bench::oracle::direct_fixture_limit + 1);
	CHECK_FALSE(test::nlft_bench::oracle::direct_forward(too_large).has_value());
	auto nonfinite = pair_gamma;
	nonfinite[1] = {std::numeric_limits<double>::infinity(), 0.0};
	CHECK_FALSE(test::nlft_bench::oracle::direct_forward(nonfinite).has_value());
}
#endif

#if defined(QSP_NLFT_BENCH_CAMPAIGN_EXCHANGE_INPUT_TESTS)
TEST_CASE("Common-input exchange preserves binary64 components and signed zero",
          "[unit][qsp][benchmark][campaign][exchange]") {
	using namespace test::nlft_bench::exchange;
	STATIC_REQUIRE(binary64_platform());
	auto const identity = Identity{.corpus_sha256 = std::string(64, 'a'),
	                               .case_id = "signed-zero",
	                               .scope_id = "forward_only",
	                               .degree = 2};
	auto const input =
			Gamma{.identity = identity,
			      .logical_offset = 0,
			      .coefficients = {std::complex<double>{-0.0, 0.0},
			                       std::complex<double>{0x1.8p-2, -0x1p-3},
			                       std::complex<double>{0x1p-1, 0x1p-4}}};

	auto const encoded = encode(Input{input});
	REQUIRE(encoded.has_value());
	CHECK(sha256_hex(*encoded).size() == 64);
	auto const decoded = decode(*encoded, identity);
	REQUIRE(decoded.has_value());
	auto const* gamma = std::get_if<Gamma>(&*decoded);
	REQUIRE(gamma != nullptr);
	REQUIRE(gamma->coefficients.size() == input.coefficients.size());
	for (auto index = std::size_t{0}; index < input.coefficients.size();
	     ++index) {
		CHECK(std::bit_cast<std::uint64_t>(gamma->coefficients[index].real()) ==
		      std::bit_cast<std::uint64_t>(input.coefficients[index].real()));
		CHECK(std::bit_cast<std::uint64_t>(gamma->coefficients[index].imag()) ==
		      std::bit_cast<std::uint64_t>(input.coefficients[index].imag()));
	}
}

TEST_CASE("Common-input exchange rejects corrupted and inadmissible bytes",
          "[unit][qsp][benchmark][campaign][exchange]") {
	using namespace test::nlft_bench::exchange;
	auto const identity = Identity{.corpus_sha256 = std::string(64, 'b'),
	                               .case_id = "corruption",
	                               .scope_id = "inverse_only",
	                               .degree = 1};
	auto const pair =
			ScatteringPair{.identity = identity,
			               .a = {.offset = -1,
			                     .coefficients = {std::complex<double>{0.5, 0.0},
			                                      std::complex<double>{0.75, 0.0}}},
			               .b = {.offset = 0,
			                     .coefficients = {std::complex<double>{0.125, 0.0},
			                                      std::complex<double>{0.25, 0.0}}}};
	auto const encoded = encode(Input{pair});
	REQUIRE(encoded.has_value());

	auto mutated = *encoded;
	mutated[20] ^= std::byte{1};
	auto result = decode(mutated, identity);
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == Error::DigestMismatch);

	auto trailing = *encoded;
	trailing.push_back(std::byte{0});
	result = decode(trailing, identity);
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == Error::TrailingData);

	auto reserved = *encoded;
	reserved[14] = std::byte{1};
	result = decode(reserved, identity);
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == Error::ReservedBits);

	auto overflow = *encoded;
	std::ranges::fill(overflow.begin() + 68, overflow.begin() + 76,
	                  std::byte{0xff});
	result = decode(overflow, identity);
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == Error::CountOverflow);

	auto wrong_identity = identity;
	wrong_identity.case_id = "different";
	result = decode(*encoded, wrong_identity);
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == Error::IdentityMismatch);

	auto nonfinite = pair;
	nonfinite.a.coefficients.front() =
			std::complex<double>{std::numeric_limits<double>::infinity(), 0.0};
	auto const rejected = encode(Input{nonfinite});
	REQUIRE_FALSE(rejected.has_value());
	CHECK(rejected.error() == Error::NonFiniteComponent);
}

TEST_CASE("Common-input exchange rejects aggregate component-byte overflow",
          "[unit][qsp][benchmark][campaign][exchange]") {
	using namespace test::nlft_bench::exchange;
	auto const seed_identity = Identity{.corpus_sha256 = std::string(64, 'c'),
	                                    .case_id = "aggregate-overflow",
	                                    .scope_id = "inverse_only",
	                                    .degree = 0};
	auto encoded = encode(
			Input{ScatteringPair{.identity = seed_identity,
			                     .a = {.offset = 0, .coefficients = {{1.0, 0.0}}},
			                     .b = {.offset = 0, .coefficients = {{0.0, 0.0}}}}});
	REQUIRE(encoded.has_value());

	auto const component_begin = detail::fixed_header_size +
	                             seed_identity.case_id.size() +
	                             seed_identity.scope_id.size();
	encoded->erase(
			encoded->begin() + static_cast<std::ptrdiff_t>(component_begin),
			encoded->end() - static_cast<std::ptrdiff_t>(detail::digest_size));
	auto const write_u64 = [&encoded](std::size_t offset, std::uint64_t value) {
		for (auto index = std::size_t{0}; index < sizeof(value); ++index) {
			auto const shift =
					static_cast<unsigned>((sizeof(value) - 1U - index) * 8U);
			(*encoded)[offset + index] =
					std::byte{static_cast<std::uint8_t>(value >> shift)};
		}
	};
	auto const maximum_count =
			static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
	auto const malformed_identity =
			Identity{.corpus_sha256 = seed_identity.corpus_sha256,
			         .case_id = seed_identity.case_id,
			         .scope_id = seed_identity.scope_id,
			         .degree = std::numeric_limits<std::int64_t>::max() - 1};
	write_u64(52, std::bit_cast<std::uint64_t>(malformed_identity.degree));
	write_u64(60, std::bit_cast<std::uint64_t>(-malformed_identity.degree));
	write_u64(68, maximum_count);
	write_u64(76, 0);
	write_u64(84, maximum_count);
	auto const payload = std::span<std::byte const>{*encoded}.first(
			encoded->size() - detail::digest_size);
	auto const digest = test::nlft_bench::hash::sha256(payload);
	std::ranges::copy(digest, encoded->end() - static_cast<std::ptrdiff_t>(
																								 detail::digest_size));

	auto const preflight = detail::preflight_header(*encoded, malformed_identity);
	REQUIRE_FALSE(preflight.has_value());
	CHECK(preflight.error() == Error::CountOverflow);
	auto const decoded = decode(*encoded, malformed_identity);
	REQUIRE_FALSE(decoded.has_value());
	CHECK(decoded.error() == Error::CountOverflow);
}

TEST_CASE("Common-input identities validate scientific schema fields",
          "[unit][qsp][benchmark][campaign][exchange]") {
	using namespace test::nlft_bench::exchange;
	auto identity = Identity{.corpus_sha256 = std::string(64, 'c'),
	                         .case_id = "case/labels remain data",
	                         .scope_id = "forward_only",
	                         .degree = 0};
	auto input = Input{Gamma{
			.identity = identity, .logical_offset = 0, .coefficients = {{0.0, 0.0}}}};
	REQUIRE(encode(input).has_value());

	auto empty_case = std::get<Gamma>(input);
	empty_case.identity.case_id.clear();
	auto const rejected_case = encode(Input{std::move(empty_case)});
	REQUIRE_FALSE(rejected_case.has_value());
	CHECK(rejected_case.error() == Error::InvalidIdentity);

	auto invalid_scope = std::get<Gamma>(input);
	invalid_scope.identity.scope_id = "unsupported_scope";
	auto const rejected_scope = encode(Input{std::move(invalid_scope)});
	REQUIRE_FALSE(rejected_scope.has_value());
	CHECK(rejected_scope.error() == Error::InvalidIdentity);

	auto invalid_corpus = std::get<Gamma>(input);
	invalid_corpus.identity.corpus_sha256 = "not-a-digest";
	auto const rejected_corpus = encode(Input{std::move(invalid_corpus)});
	REQUIRE_FALSE(rejected_corpus.has_value());
	CHECK(rejected_corpus.error() == Error::InvalidIdentity);
}

TEST_CASE("Common-input files are bounded with explicit no-overwrite policy",
          "[unit][qsp][benchmark][campaign][exchange]") {
	using namespace test::nlft_bench::exchange;
	auto temporary =
			test::support::TempDirectory::create("nlft-exchange-publication");
	REQUIRE(temporary.has_value());
	auto const identity = Identity{.corpus_sha256 = std::string(64, 'd'),
	                               .case_id = "atomic-file",
	                               .scope_id = "forward_only",
	                               .degree = 1};
	auto const value =
			Input{Gamma{.identity = identity,
			            .logical_offset = 0,
			            .coefficients = {{0x1p-3, 0.0}, {-0.0, 0x1p-4}}}};
	auto const path = input_path(temporary->root(), identity);
	auto const published = write_file(path, value);
	REQUIRE(published.has_value());
	auto const before = test::nlft_bench::file_io::read_bounded(path, 4096);
	REQUIRE(before.has_value());

	auto const duplicate = write_file(path, value);
	REQUIRE_FALSE(duplicate.has_value());
	CHECK(duplicate.error() == Error::ExistingOutput);
	auto const unchanged = test::nlft_bench::file_io::read_bounded(path, 4096);
	REQUIRE(unchanged.has_value());
	CHECK(*unchanged == *before);

	{
		auto append = std::ofstream{path, std::ios::binary | std::ios::app};
		REQUIRE(append.is_open());
		append.put('\0');
	}
	auto const trailing = read_file(path, identity);
	REQUIRE_FALSE(trailing.has_value());
	CHECK(trailing.error() == Error::TrailingData);

	auto blocked = temporary->child("blocked");
	REQUIRE(blocked.has_value());
	{
		auto file = std::ofstream{*blocked};
		REQUIRE(file.is_open());
		file << "not-a-directory";
	}
	auto const failed = write_file(*blocked / "child.qnlft", value);
	REQUIRE_FALSE(failed.has_value());
	CHECK(failed.error() == Error::IoFailure);
}

TEST_CASE("Staged files use an explicit atomic overwrite policy",
          "[unit][qsp][benchmark][campaign][exchange]") {
	using test::nlft_bench::file_io::copy_atomic;
	using test::nlft_bench::file_io::Error;
	using test::nlft_bench::file_io::Overwrite;
	auto temporary =
			test::support::TempDirectory::create("nlft-atomic-publication");
	REQUIRE(temporary.has_value());
	auto source = temporary->child("source");
	auto destination = temporary->child("destination");
	REQUIRE(source.has_value());
	REQUIRE(destination.has_value());
	for (auto const& [path, bytes] :
	     std::array{std::pair{*source, std::string{"canonical"}},
	                std::pair{*destination, std::string{"changed"}}}) {
		auto output = std::ofstream{path, std::ios::binary};
		REQUIRE(output.is_open());
		output << bytes;
	}
	auto const conflict = copy_atomic(*source, *destination, Overwrite::No);
	REQUIRE_FALSE(conflict.has_value());
	CHECK(conflict.error() == Error::ExistingOutput);
	REQUIRE(copy_atomic(*source, *destination, Overwrite::Yes).has_value());
	auto const replaced =
			test::nlft_bench::file_io::read_bounded(*destination, 64);
	REQUIRE(replaced.has_value());
	CHECK(std::string{reinterpret_cast<char const*>(replaced->data()),
	                  replaced->size()} == "canonical");
}

TEST_CASE(
		"Exchange file preflight rejects out-of-range counts before allocation",
		"[unit][qsp][benchmark][campaign][exchange]") {
	using namespace test::nlft_bench::exchange;
	auto temporary = test::support::TempDirectory::create("nlft-exchange-counts");
	REQUIRE(temporary.has_value());
	auto const identity = Identity{.corpus_sha256 = std::string(64, 'e'),
	                               .case_id = "out-of-range-count",
	                               .scope_id = "forward_only",
	                               .degree = 0};
	auto encoded = encode(Input{Gamma{.identity = identity,
	                                  .logical_offset = 0,
	                                  .coefficients = {{0.0, 0.0}}}});
	REQUIRE(encoded.has_value());
	std::ranges::fill(encoded->begin() + 68, encoded->begin() + 76,
	                  std::byte{0xff});
	auto path = temporary->child("out-of-range.qnlft");
	REQUIRE(path.has_value());
	{
		auto output = std::ofstream{*path, std::ios::binary};
		REQUIRE(output.is_open());
		output.write(reinterpret_cast<char const*>(encoded->data()),
		             static_cast<std::streamsize>(encoded->size()));
	}
	auto const loaded = read_file(*path, identity);
	REQUIRE_FALSE(loaded.has_value());
	CHECK((loaded.error() == Error::CountOverflow ||
	       loaded.error() == Error::InvalidShape));
}

TEST_CASE("Input evidence is canonical, closed, and bound to live bytes",
          "[unit][qsp][benchmark][campaign][input-bundle]") {
	using namespace test::nlft_bench;
	using namespace test::nlft_bench::input_bundle;
	using namespace test::nlft_bench::exchange;
	auto temporary = test::support::TempDirectory::create("nlft-input-evidence");
	REQUIRE(temporary.has_value());
	auto const identity = Identity{.corpus_sha256 = std::string(64, 'f'),
	                               .case_id = "evidence-case",
	                               .scope_id = "inverse_only",
	                               .degree = 0};
	auto const generator = generator_identity('a');
	auto const input =
			Input{ScatteringPair{.identity = identity,
			                     .a = {.offset = 0, .coefficients = {{1.0, 0.0}}},
			                     .b = {.offset = 0, .coefficients = {{0.0, 0.0}}}}};
	auto const input_hash =
			write_file(input_path(temporary->root(), identity), input);
	REQUIRE(input_hash.has_value());
	auto evidence = Evidence{
			.identity = identity,
			.input_sha256 = *input_hash,
			.reference_sha256 = std::nullopt,
			.reference_authority = std::nullopt,
			.resource_policy =
					CompletionResourceEvidence{
							.policy_id = common_weiss_policy_id(recommended_tolerance(0)),
							.admitted = true,
							.logical_work = 1,
							.work_limit = common_weiss_max_work,
							.workspace_limit_bytes = common_weiss_max_workspace_bytes},
			.expected_failure = std::nullopt,
			.generator = generator};
	REQUIRE(write(temporary->root(), evidence, generator).has_value());
	auto const loaded = load(temporary->root(), identity, generator);
	REQUIRE(loaded.has_value());
	CHECK(loaded->evidence == evidence);
	CHECK(std::holds_alternative<ScatteringPair>(loaded->input));

	auto const duplicate = write(temporary->root(), evidence, generator);
	REQUIRE_FALSE(duplicate.has_value());
	auto wrong_generator = generator;
	wrong_generator.binary_sha256.front() = 'c';
	CHECK_FALSE(read(temporary->root(), identity, wrong_generator).has_value());

	auto invalid_policy = evidence;
	invalid_policy.identity.case_id = "invalid-policy";
	invalid_policy.resource_policy->logical_work = common_weiss_max_work + 1;
	CHECK_FALSE(write(temporary->root(), invalid_policy, generator).has_value());
	auto unpaired_reference = evidence;
	unpaired_reference.identity.case_id = "unpaired-reference";
	unpaired_reference.reference_sha256 = std::string(64, 'c');
	CHECK_FALSE(
			write(temporary->root(), unpaired_reference, generator).has_value());
	auto uppercase = evidence;
	uppercase.identity.case_id = "uppercase";
	uppercase.generator.commit.front() = 'A';
	CHECK_FALSE(write(temporary->root(), uppercase, generator).has_value());

	auto canonical = input_bundle::detail::canonical_json(evidence);
	REQUIRE(canonical.has_value());
	auto const decode_text = [](std::string const& text) {
		return input_bundle::detail::decode_canonical(
				std::as_bytes(std::span{text.data(), text.size()}));
	};
	auto unknown = *canonical;
	unknown.insert(unknown.find('{') + 1, "\"unknown\":0,");
	CHECK_FALSE(decode_text(unknown).has_value());
	auto duplicate_key = *canonical;
	duplicate_key.insert(duplicate_key.find('{') + 1,
	                     "\"schema_version\":\"nlft-input-1\",");
	CHECK_FALSE(decode_text(duplicate_key).has_value());
	auto trailing_json = *canonical + "{}";
	CHECK_FALSE(decode_text(trailing_json).has_value());

	auto null_admission = evidence;
	null_admission.identity.case_id = "null-admission";
	null_admission.resource_policy->admitted = std::nullopt;
	null_admission.resource_policy->logical_work = std::nullopt;
	CHECK_FALSE(write(temporary->root(), null_admission, generator).has_value());
	auto unknown_authority = evidence;
	unknown_authority.identity.case_id = "unknown-authority";
	unknown_authority.reference_sha256 = std::string(64, 'd');
	unknown_authority.reference_authority = "same-api-self-check";
	CHECK_FALSE(
			write(temporary->root(), unknown_authority, generator).has_value());

	auto const published_path = input_path(temporary->root(), identity);
	{
		auto mutation = std::fstream{
				published_path, std::ios::binary | std::ios::in | std::ios::out};
		REQUIRE(mutation.is_open());
		mutation.seekp(20);
		mutation.put('\1');
	}
	CHECK_FALSE(load(temporary->root(), identity, generator).has_value());
	auto replaced = published_path;
	replaced += ".mutated";
	auto filesystem_error = std::error_code{};
	std::filesystem::rename(published_path, replaced, filesystem_error);
	REQUIRE_FALSE(filesystem_error);
	auto different = std::get<ScatteringPair>(input);
	different.b.coefficients.front() = {0x1p-3, 0.0};
	REQUIRE(write_file(published_path, Input{std::move(different)}).has_value());
	CHECK_FALSE(load(temporary->root(), identity, generator).has_value());

	auto wrong_identity = identity;
	wrong_identity.case_id = "wrong-variant";
	auto const wrong_input = Input{Target{
			.identity = wrong_identity, .offset = 0, .coefficients = {{0.0, 0.0}}}};
	auto const wrong_hash =
			write_file(input_path(temporary->root(), wrong_identity), wrong_input);
	REQUIRE(wrong_hash.has_value());
	auto wrong_evidence = evidence;
	wrong_evidence.identity = wrong_identity;
	wrong_evidence.input_sha256 = *wrong_hash;
	REQUIRE(write(temporary->root(), wrong_evidence, generator).has_value());
	CHECK_FALSE(load(temporary->root(), wrong_identity, generator).has_value());
}

TEST_CASE("Input inventory binds the complete ordered case and entry sets",
          "[unit][qsp][benchmark][campaign][input-bundle]") {
	using namespace test::nlft_bench::input_bundle;
	auto temporary = test::support::TempDirectory::create("nlft-input-inventory");
	REQUIRE(temporary.has_value());
	auto const generator = generator_identity('1');
	auto const case_ids = std::vector<std::string>{"alpha", "beta"};
	auto const entry_ids =
			std::vector<std::string>{"alpha|2|inverse_only", "alpha|2|forward_only",
			                         "beta|4|inverse_only", "beta|4|forward_only"};
	auto inventory = Inventory{
			.corpus_sha256 = std::string(64, '3'),
			.ordered_case_ids_sha256 = ordered_identity_sha256(case_ids),
			.ordered_entry_ids_sha256 = ordered_identity_sha256(entry_ids),
			.entry_count = 4,
			.files = {{.path = "case/input.qnlft", .sha256 = std::string(64, '4')}},
			.generator = generator};

	REQUIRE(write_inventory(temporary->root(), inventory, generator, case_ids,
	                        entry_ids)
	            .has_value());
	auto const loaded = read_inventory(temporary->root(), inventory.corpus_sha256,
	                                   generator, case_ids, entry_ids);
	REQUIRE(loaded.has_value());
	CHECK(*loaded == inventory);

	auto wrong_count = inventory;
	++wrong_count.entry_count;
	CHECK_FALSE(validate_inventory(wrong_count, inventory.corpus_sha256,
	                               generator, case_ids, entry_ids)
	                .has_value());
	auto reordered = entry_ids;
	std::ranges::reverse(reordered);
	CHECK_FALSE(validate_inventory(inventory, inventory.corpus_sha256, generator,
	                               case_ids, reordered)
	                .has_value());
	auto wrong_generator = generator;
	wrong_generator.binary_sha256.front() = '4';
	CHECK_FALSE(read_inventory(temporary->root(), inventory.corpus_sha256,
	                           wrong_generator, case_ids, entry_ids)
	                .has_value());

	for (auto const& path :
	     {std::string{"../escape.qnlft"}, std::string{"case\\escape.qnlft"},
	      std::string{"case/control\n.qnlft"},
	      std::string{"case/nul\0.qnlft", 15}}) {
		auto unsafe = inventory;
		unsafe.files.front().path = path;
		CHECK_FALSE(validate_inventory(unsafe, inventory.corpus_sha256, generator,
		                               case_ids, entry_ids)
		                .has_value());
	}
	auto duplicate = inventory;
	duplicate.files.push_back(duplicate.files.front());
	CHECK_FALSE(validate_inventory(duplicate, inventory.corpus_sha256, generator,
	                               case_ids, entry_ids)
	                .has_value());
}

TEST_CASE(
		"Expected-invalid bundles retain target and rejected resource evidence",
		"[unit][qsp][benchmark][campaign][input-bundle]") {
	using namespace test::nlft_bench;
	using namespace test::nlft_bench::exchange;
	using namespace test::nlft_bench::input_bundle;
	auto temporary =
			test::support::TempDirectory::create("nlft-expected-invalid-input");
	REQUIRE(temporary.has_value());
	auto const generator = generator_identity('5');
	auto const identity = Identity{.corpus_sha256 = std::string(64, '7'),
	                               .case_id = "noncontractive",
	                               .scope_id = "inverse_only",
	                               .degree = 1};
	auto const input = Input{Target{.identity = identity,
	                                .offset = 0,
	                                .coefficients = {{2.0, 0.0}, {1.0, 0.0}}}};
	auto const input_hash =
			write_file(input_path(temporary->root(), identity), input);
	REQUIRE(input_hash.has_value());
	auto evidence = Evidence{
			.identity = identity,
			.input_sha256 = *input_hash,
			.reference_sha256 = std::nullopt,
			.reference_authority = std::nullopt,
			.resource_policy =
					CompletionResourceEvidence{
							.policy_id = common_weiss_policy_id(recommended_tolerance(1)),
							.admitted = false,
							.logical_work = std::nullopt,
							.work_limit = common_weiss_max_work,
							.workspace_limit_bytes = common_weiss_max_workspace_bytes},
			.expected_failure = ExpectedFailure{.stage = "admission",
			                                    .code = "InvalidPolynomial",
			                                    .admission = true},
			.generator = generator};
	REQUIRE(write(temporary->root(), evidence, generator).has_value());
	auto const loaded = load(temporary->root(), identity, generator);
	REQUIRE(loaded.has_value());
	CHECK(std::holds_alternative<Target>(loaded->input));
	CHECK(loaded->evidence.resource_policy->admitted == false);
	CHECK(loaded->evidence.expected_failure == evidence.expected_failure);
	auto non_admission = evidence;
	non_admission.identity.case_id = "non-admission";
	non_admission.expected_failure->admission = false;
	CHECK_FALSE(write(temporary->root(), non_admission, generator).has_value());

	auto invalid = evidence;
	invalid.resource_policy->admitted = true;
	invalid.resource_policy->logical_work = 1;
	CHECK_FALSE(input_bundle::detail::validate_shape(invalid, input, std::nullopt)
	                .has_value());
	auto const expected_error = stage_error("admission", "InvalidPolynomial",
	                                        true, evidence.resource_policy);
	auto drifted_error = expected_error;
	--drifted_error.resource_policy->work_limit;
	CHECK(drifted_error != expected_error);
}

TEST_CASE("Full-pipeline timed identity binds solver basis and exact operands",
          "[unit][qsp][benchmark][campaign][input-bundle]") {
	using namespace test::nlft_bench;
	using namespace test::nlft_bench::exchange;
	using namespace test::nlft_bench::input_bundle;
	auto temporary =
			test::support::TempDirectory::create("nlft-solver-input-identity");
	REQUIRE(temporary.has_value());
	auto const generator = generator_identity('8');
	auto identity = Identity{.corpus_sha256 = std::string(64, 'a'),
	                         .case_id = "solver-input",
	                         .scope_id = "full_pipeline_numerical",
	                         .degree = 1};
	auto target =
			SolverTarget{.identity = identity,
			             .basis = SolverBasis::Monomial,
			             .offset = 0,
			             .coefficients = {{0x1p-3, -0.0}, {0x1p-2, 0x1p-4}}};
	auto const encoded = encode(Input{target});
	REQUIRE(encoded.has_value());
	auto const expected_hash = sha256_hex(*encoded);
	REQUIRE(write_file(input_path(temporary->root(), identity), Input{target}) ==
	        expected_hash);
	auto evidence = Evidence{.identity = identity,
	                         .input_sha256 = expected_hash,
	                         .reference_sha256 = std::nullopt,
	                         .reference_authority = std::nullopt,
	                         .resource_policy = std::nullopt,
	                         .expected_failure = std::nullopt,
	                         .generator = generator};
	REQUIRE(write(temporary->root(), evidence, generator).has_value());
	auto const loaded = load(temporary->root(), identity, generator);
	REQUIRE(loaded.has_value());
	auto const* loaded_target = std::get_if<SolverTarget>(&loaded->input);
	REQUIRE(loaded_target != nullptr);
	auto const solver = solver_from_exchange(*loaded_target);
	REQUIRE(solver.has_value());
	CHECK(std::holds_alternative<monomial_poly>(*solver));
	CHECK(loaded->evidence.input_sha256 == expected_hash);

	auto basis_mutation = target;
	basis_mutation.basis = SolverBasis::Laurent;
	basis_mutation.offset = -1;
	auto const basis_bytes = encode(Input{basis_mutation});
	REQUIRE(basis_bytes.has_value());
	CHECK(sha256_hex(*basis_bytes) != expected_hash);
	auto const basis_solver = solver_from_exchange(basis_mutation);
	REQUIRE(basis_solver.has_value());
	CHECK(std::holds_alternative<laurent_poly>(*basis_solver));

	auto operand_mutation = target;
	operand_mutation.coefficients.back() = {0x1.8p-2, 0x1p-4};
	auto const operand_bytes = encode(Input{operand_mutation});
	REQUIRE(operand_bytes.has_value());
	CHECK(sha256_hex(*operand_bytes) != expected_hash);
	auto const operand_solver = solver_from_exchange(operand_mutation);
	REQUIRE(operand_solver.has_value());
	auto const& original_poly = std::get<monomial_poly>(*solver);
	auto const& mutated_poly = std::get<monomial_poly>(*operand_solver);
	CHECK(std::bit_cast<std::uint64_t>(original_poly.coeffs()(1).real()) !=
	      std::bit_cast<std::uint64_t>(mutated_poly.coeffs()(1).real()));
	auto const original_report = run_solver_once(*solver, 1);
	REQUIRE(original_report.has_value());
	CHECK(validate_control_report(*original_report, *solver).has_value());
	CHECK_FALSE(
			validate_control_report(*original_report, *operand_solver).has_value());
}
#endif

#if defined(QSP_NLFT_BENCH_CAMPAIGN_ROWS_PROCESS_TESTS)
TEST_CASE("Successful campaign rows retain raw samples and robust summaries",
          "[unit][qsp][benchmark][campaign]") {
	auto item = small_case("row-success");
	auto context = row_context(true);
	auto row = test::nlft_bench::make_result_row(
			context, item, Scope::ValidatedRoundtrip, std::string(64, 'e'),
			"2026-08-13T12:00:00Z");
	test::nlft_bench::finish_success(row, {140, 80, 130, 100, 90},
	                                 {.completion_error_l2 = 1.0e-12,
	                                  .inlft_error_l2 = 2.0e-12,
	                                  .inlft_error_linf = 3.0e-12,
	                                  .forward_error_linf = 4.0e-12,
	                                  .forward_reference_role = std::nullopt,
	                                  .gamma_count = 3,
	                                  .solver_response_linf = std::nullopt});

	CHECK(row.schema_version == "0.4.0");
	CHECK(row.record_kind == "timing");
	CHECK_FALSE(row.error_code.has_value());
	CHECK(row.implementation_id == "hpx-0.4");
	CHECK(row.build_id == "build-hpx-0.4");
	CHECK(row.scope == "validated_roundtrip");
	CHECK(row.scope_contract_id == "validated_roundtrip");
	CHECK(row.timed_input_sha256 == std::string(64, 'e'));
	CHECK(row.duration_ns == 100);
	CHECK(row.median_ns == 100);
	CHECK(row.mad_ns == 20);
	CHECK(row.duration_samples_ns ==
	      std::vector<std::uint64_t>{140, 80, 130, 100, 90});
	CHECK(row.correctness.gamma_count == 3);
	CHECK(row.correctness.forward_error_linf == 4.0e-12);
	CHECK_FALSE(row.correctness.forward_reference_role.has_value());
	CHECK(row.task_policy.coefficient_cutoff == 2048);
	CHECK(row.task_policy.weiss_pointwise_cutoff == 16384);
	CHECK(row.task_policy.weiss_residual_pair_cutoff == 65536);
	CHECK(test::nlft_bench::timed_stages(Scope::ValidatedRoundtrip) ==
	      std::vector<std::string>{"weiss_completion", "inverse_nlft",
	                               "forward_nlft"});
	CHECK(test::nlft_bench::post_validation_stages(Scope::ValidatedRoundtrip) ==
	      std::vector<std::string>{"validate_completion_certificate",
	                               "check_residual"});
	CHECK(row.build_stamp_sha256 == std::string(64, 'd'));
}

TEST_CASE("Expected-invalid rows remain untimed admission evidence",
          "[unit][qsp][benchmark][campaign]") {
	auto item = small_case("row-invalid");
	auto context = row_context();
	auto row = test::nlft_bench::make_result_row(
			context, item, Scope::InverseOnly, std::string(64, 'f'),
			"2026-08-13T12:00:00Z");
	test::nlft_bench::finish_error(row, "admission", "InvalidPolynomial");

	CHECK(row.status == "error");
	CHECK(row.error_stage == "admission");
	CHECK(row.error_code == "InvalidPolynomial");
	CHECK_FALSE(row.duration_ns.has_value());
	CHECK_FALSE(row.median_ns.has_value());
	CHECK_FALSE(row.mad_ns.has_value());
	CHECK(row.duration_samples_ns.empty());
	CHECK_FALSE(row.correctness.gamma_count.has_value());
	CHECK_FALSE(row.correctness.completion_error_l2.has_value());
	CHECK_FALSE(row.task_policy.coefficient_cutoff.has_value());
	CHECK_FALSE(row.task_policy.weiss_pointwise_cutoff.has_value());
	CHECK_FALSE(row.task_policy.weiss_residual_pair_cutoff.has_value());
	CHECK(row.timed_input_sha256 == std::string(64, 'f'));
	CHECK(std::ranges::find(row.unavailable_evidence, "timed_input_sha256") ==
	      row.unavailable_evidence.end());
}

TEST_CASE("Serialized campaign rows retain every required nullable member",
          "[unit][qsp][benchmark][campaign][serialization]") {
	auto temporary =
			test::support::TempDirectory::create("nlft-campaign-row-json");
	REQUIRE(temporary.has_value());
	auto output = temporary->child("rows.jsonl");
	REQUIRE(output.has_value());

	auto const item = small_case("serialized-row");
	auto const context = row_context();
	auto success = test::nlft_bench::make_result_row(
			context, item, Scope::InverseOnly, std::string(64, 'e'),
			"2026-08-14T12:00:00Z");
	test::nlft_bench::finish_success(success, {80, 90, 100, 130, 140},
	                                 {.completion_error_l2 = 1.0e-12,
	                                  .inlft_error_l2 = 2.0e-12,
	                                  .inlft_error_linf = 3.0e-12,
	                                  .forward_error_linf = 4.0e-12,
	                                  .forward_reference_role = std::nullopt,
	                                  .gamma_count = 3,
	                                  .solver_response_linf = std::nullopt});
	REQUIRE(test::nlft_bench::append_jsonl(*output, success).has_value());

	auto error =
			test::nlft_bench::make_result_row(context, item, Scope::CompletionInverse,
			                                  std::nullopt, "2026-08-14T12:00:01Z");
	test::nlft_bench::finish_error(error, "inverse", "ResourceLimit");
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
	                                            "record_kind",
	                                            "implementation_id",
	                                            "build_id",
	                                            "run_id",
	                                            "corpus",
	                                            "case_id",
	                                            "family",
	                                            "source_basis",
	                                            "degree",
	                                            "scope",
	                                            "scope_contract_id",
	                                            "timed_input_sha256",
	                                            "mode",
	                                            "status",
	                                            "error_stage",
	                                            "error_code",
	                                            "duration_ns",
	                                            "median_ns",
	                                            "mad_ns",
	                                            "warmup_count",
	                                            "sample_count",
	                                            "duration_samples_ns",
	                                            "executor",
	                                            "task_policy",
	                                            "resource_policy",
	                                            "correctness",
	                                            "unavailable_evidence",
	                                            "provenance_sha256",
	                                            "build_stamp_sha256",
	                                            "timestamp_utc"};
	auto const executor_keys = std::set<std::string>{
			"kind",      "hpx_version", "requested_workers", "effective_workers",
			"scheduler", "pool"};
	auto const task_policy_keys = std::set<std::string>{
			"coefficient_cutoff", "weiss_pointwise_cutoff",
			"weiss_residual_pair_cutoff", "workspace_limit_bytes", "submitted_tasks"};
	auto const resource_policy_keys =
			std::set<std::string>{"policy_id", "admitted", "logical_work",
			                      "work_limit", "workspace_limit_bytes"};
	auto const correctness_keys = std::set<std::string>{
			"completion_error_l2", "inlft_error_l2",         "inlft_error_linf",
			"forward_error_linf",  "forward_reference_role", "gamma_count",
			"solver_response_linf"};
	auto const corpus_keys = std::set<std::string>{
			"path", "sha256", "bytes", "schema_version", "profile", "seed"};

	for (auto const* document : {&*success_json, &*error_json}) {
		REQUIRE(document->is_object());
		CHECK(json_keys(*document) == row_keys);
		REQUIRE((*document)["corpus"].is_object());
		CHECK(json_keys((*document)["corpus"]) == corpus_keys);
		REQUIRE((*document)["executor"].is_object());
		CHECK(json_keys((*document)["executor"]) == executor_keys);
		CHECK((*document)["executor"]["requested_workers"].is_null());
		CHECK((*document)["executor"]["scheduler"].is_null());
		CHECK((*document)["executor"]["pool"].is_null());
		REQUIRE((*document)["task_policy"].is_object());
		CHECK(json_keys((*document)["task_policy"]) == task_policy_keys);
		CHECK((*document)["task_policy"]["coefficient_cutoff"].is_null());
		CHECK((*document)["task_policy"]["workspace_limit_bytes"].is_null());
		CHECK((*document)["task_policy"]["submitted_tasks"].is_null());
		REQUIRE((*document)["resource_policy"].is_object());
		CHECK(json_keys((*document)["resource_policy"]) == resource_policy_keys);
		REQUIRE((*document)["correctness"].is_object());
		CHECK(json_keys((*document)["correctness"]) == correctness_keys);
		REQUIRE((*document)["unavailable_evidence"].is_array());
	}

	CHECK((*success_json)["error_stage"].is_null());
	CHECK((*success_json)["error_code"].is_null());
	CHECK((*success_json)["duration_samples_ns"].is_array());
	CHECK((*success_json)["duration_samples_ns"].get_array().size() == 5);
	CHECK((*success_json)["timed_input_sha256"].is_string());
	CHECK((*success_json)["correctness"]["solver_response_linf"].is_null());
	CHECK((*success_json)["correctness"]["forward_reference_role"].is_null());

	CHECK((*error_json)["duration_ns"].is_null());
	CHECK((*error_json)["error_code"].get_string() == "ResourceLimit");
	CHECK((*error_json)["median_ns"].is_null());
	CHECK((*error_json)["mad_ns"].is_null());
	CHECK((*error_json)["duration_samples_ns"].is_array());
	CHECK((*error_json)["duration_samples_ns"].get_array().empty());
	CHECK((*error_json)["timed_input_sha256"].is_null());
	for (auto const& [key, value] : (*error_json)["correctness"].get_object()) {
		static_cast<void>(key);
		CHECK(value.is_null());
	}
}

TEST_CASE("Forward reference roles survive row serialization unchanged",
          "[unit][qsp][benchmark][campaign][serialization][forward]") {
	using test::nlft_bench::ForwardReferenceRole;
	auto const item = small_case("serialized-forward-role");
	auto const context = row_context();

	for (auto const [role, expected] :
	     std::array{std::pair{ForwardReferenceRole::MathematicalOracle,
	                          std::string_view{"mathematical_oracle"}},
	                std::pair{ForwardReferenceRole::RegressionReference,
	                          std::string_view{"regression_reference"}}}) {
		auto row = test::nlft_bench::make_result_row(
				context, item, Scope::ForwardOnly, std::string(64, 'e'),
				"2026-08-14T12:00:00Z");
		test::nlft_bench::finish_success(row, {80, 90, 100, 130, 140},
		                                 {.completion_error_l2 = std::nullopt,
		                                  .inlft_error_l2 = std::nullopt,
		                                  .inlft_error_linf = std::nullopt,
		                                  .forward_error_linf = 0x1p-20,
		                                  .forward_reference_role = role,
		                                  .gamma_count = 3,
		                                  .solver_response_linf = std::nullopt});

		CHECK(row.correctness.forward_reference_role == role);
		auto const encoded = test::nlft_bench::encode_result_row(row);
		REQUIRE(encoded.has_value());
		auto const document = glz::read_json<glz::generic>(*encoded);
		REQUIRE(document.has_value());
		CHECK((*document)["correctness"]["forward_reference_role"].get_string() ==
		      expected);
	}
}

TEST_CASE("Campaign harness describes its compiled numerical backend",
          "[unit][qsp][benchmark][campaign][build]") {
	auto const description = test::nlft_bench::current_build_description();

	CHECK(description.schema_version == "0.4.0");
	CHECK(description.api_generation == "0.4");
	CHECK(description.project_version == "0.4.0");
	CHECK(description.build_identity_sha256.size() == 64);
	CHECK(description.instrumentation_kind == "none");
	CHECK(description.instrumentation_identity_sha256.size() == 64);
	CHECK(description.allocator_identity_sha256 ==
	      "86b451d5c2a3d791713792da3960e528a565007597d61e2fedc964bebcd7dd75");
	REQUIRE(description.cutoffs.has_value());
	CHECK(description.cutoffs->nlft_coefficients == 2048);
	CHECK(description.cutoffs->weiss_pointwise == 16384);
	CHECK(description.cutoffs->weiss_residual_pairs == 65536);
	REQUIRE(description.hpx_version);
	CHECK_FALSE(description.hpx_version->empty());
}

TEST_CASE("Campaign scope stages keep setup and validation outside timing",
          "[unit][qsp][benchmark][campaign]") {
	CHECK(test::nlft_bench::setup_stages(Scope::InverseOnly) ==
	      std::vector<std::string>{"parse_canonicalize",
	                               "prepare_common_scattering_pair"});
	CHECK(test::nlft_bench::timed_stages(Scope::CompletionInverse) ==
	      std::vector<std::string>{"weiss_completion", "inverse_nlft"});
	CHECK(test::nlft_bench::post_validation_stages(Scope::CompletionInverse) ==
	      std::vector<std::string>{"validate_completion_certificate",
	                               "forward_nlft", "check_residual"});
	CHECK(test::nlft_bench::timed_stages(Scope::FullPipeline) ==
	      std::vector<std::string>{"numerical_qsp_graph"});
	CHECK(test::nlft_bench::post_validation_stages(Scope::FullPipeline) ==
	      std::vector<std::string>{"sampled_phase_or_control_action"});
}

TEST_CASE("Dry-run plans are deterministic and are not campaign rows",
          "[unit][qsp][benchmark][campaign]") {
	auto const line = test::nlft_bench::work_plan_line(
			"dry-run", Scope::FullPipeline, SolverRoute::Phases);

	CHECK(line == "dry-run\tfull_pipeline_numerical\tphases");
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
#endif

#if defined(QSP_NLFT_BENCH_CAMPAIGN_SOLVER_CORRECTNESS_TESTS)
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

TEST_CASE("Timed inverse results exclude completed polynomial copies",
          "[unit][qsp][benchmark][campaign][measurement-boundary]") {
	using test::nlft_bench::CompletionState;
	using test::nlft_bench::InverseState;

	CHECK(OwnsTarget<CompletionState>);
	CHECK(OwnsFactor<CompletionState>);
	CHECK(OwnsResourcePolicy<CompletionState>);
	CHECK_FALSE(OwnsTarget<InverseState>);
	CHECK_FALSE(OwnsFactor<InverseState>);
	CHECK_FALSE(OwnsResourcePolicy<InverseState>);
}

TEST_CASE("Timed forward accepts the existing reflection vector by reference",
          "[unit][qsp][benchmark][campaign][measurement-boundary]") {
	using test::nlft_bench::scalar_type;
	using test::nlft_bench::ScatteringState;
	using test::nlft_bench::StageError;
	using expected_signature = std::expected<ScatteringState, StageError> (*)(
			std::vector<scalar_type> const&);

	static_assert(std::same_as<decltype(static_cast<expected_signature>(
																 &test::nlft_bench::forward_from_gamma)),
	                           expected_signature>);
	SUCCEED();
}

TEST_CASE(
		"Forward-only comparisons retain finite errors for both reference roles",
		"[unit][qsp][benchmark][campaign][correctness][forward]") {
	using test::nlft_bench::ForwardReferenceRole;
	using test::nlft_bench::laurent_poly;
	using test::nlft_bench::scalar_type;
	using test::nlft_bench::ScatteringState;
	using test::nlft_bench::frozen_adapter::NeutralPair;

	auto const current_reference = ScatteringState{
			.factor =
					laurent_poly{{scalar_type{1.0, 0.0}, scalar_type{0x1p-2, 0.0}}, 0},
			.target = laurent_poly{{scalar_type{0x1p-3, 0.0}}, 0}};
	auto const current_actual = ScatteringState{
			.factor =
					laurent_poly{{scalar_type{1.0, 0.0}, scalar_type{0x1p-1, 0.0}}, 0},
			.target = laurent_poly{{scalar_type{0x1p-2, 0.0}}, 0}};
	auto const neutral_reference = NeutralPair{
			.a = {.offset = 0,
			      .coefficients = {scalar_type{1.0, 0.0}, scalar_type{0x1p-2, 0.0}}},
			.b = {.offset = 0, .coefficients = {scalar_type{0x1p-3, 0.0}}}};
	auto const neutral_actual = NeutralPair{
			.a = {.offset = 0,
			      .coefficients = {scalar_type{1.0, 0.0}, scalar_type{0x1p-1, 0.0}}},
			.b = {.offset = 0, .coefficients = {scalar_type{0x1p-2, 0.0}}}};

	for (auto const role : {ForwardReferenceRole::MathematicalOracle,
	                        ForwardReferenceRole::RegressionReference}) {
		auto const current = test::nlft_bench::validate_forward_fixture(
				current_reference, current_actual, 4U, role);
		auto const frozen = test::nlft_bench::frozen_adapter::forward_metrics(
				neutral_reference, neutral_actual, 4U, role);

		INFO("role=" << static_cast<int>(role));
		REQUIRE(current.has_value());
		REQUIRE(frozen.has_value());
		REQUIRE(current->forward_error_linf.has_value());
		REQUIRE(frozen->forward_error_linf.has_value());
		CHECK(*current->forward_error_linf == 0x1p-2);
		CHECK(*frozen->forward_error_linf == 0x1p-2);
		CHECK(current->forward_reference_role == role);
		CHECK(frozen->forward_reference_role == role);
		CHECK(current->gamma_count == 4U);
		CHECK(frozen->gamma_count == 4U);
	}
}

TEST_CASE("Forward-only comparisons reject non-finite coefficient differences",
          "[unit][qsp][benchmark][campaign][correctness][forward]") {
	using test::nlft_bench::ForwardReferenceRole;
	using test::nlft_bench::laurent_poly;
	using test::nlft_bench::scalar_type;
	using test::nlft_bench::ScatteringState;
	using test::nlft_bench::frozen_adapter::NeutralPair;

	auto const make_current = [](bool inject, bool factor,
	                             scalar_type bad) -> ScatteringState {
		return ScatteringState{
				.factor =
						laurent_poly{
								{scalar_type{}, inject && factor ? bad : scalar_type{}}, 0},
				.target = laurent_poly{{inject && !factor ? bad : scalar_type{}}, 0}};
	};
	auto const make_neutral = [](bool inject, bool factor,
	                             scalar_type bad) -> NeutralPair {
		return NeutralPair{
				.a = {.offset = 0,
				      .coefficients = {scalar_type{},
				                       inject && factor ? bad : scalar_type{}}},
				.b = {.offset = 0,
				      .coefficients = {inject && !factor ? bad : scalar_type{}}}};
	};
	auto const nonfinite =
			std::array{scalar_type{std::numeric_limits<double>::quiet_NaN(), 0.0},
			           scalar_type{0.0, std::numeric_limits<double>::infinity()}};

	for (auto const role : {ForwardReferenceRole::MathematicalOracle,
	                        ForwardReferenceRole::RegressionReference}) {
		for (auto const corrupt_reference : {false, true}) {
			for (auto const factor : {false, true}) {
				for (auto const bad : nonfinite) {
					auto const current = test::nlft_bench::validate_forward_fixture(
							make_current(corrupt_reference, factor, bad),
							make_current(!corrupt_reference, factor, bad), 2U, role);
					auto const frozen = test::nlft_bench::frozen_adapter::forward_metrics(
							make_neutral(corrupt_reference, factor, bad),
							make_neutral(!corrupt_reference, factor, bad), 2U, role);

					INFO("role=" << static_cast<int>(role)
					             << " reference=" << corrupt_reference
					             << " component=" << (factor ? "factor/a" : "target/b"));
					REQUIRE_FALSE(current.has_value());
					CHECK(current.error().stage == "validation");
					CHECK(current.error().code == "forward_fixture_nonfinite");
					REQUIRE_FALSE(frozen.has_value());
					CHECK(frozen.error() == "neutral forward validation failed");
				}
			}
		}
	}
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

TEST_CASE("Completion retains its exact common-policy resource evidence",
          "[unit][qsp][benchmark][campaign][resource]") {
	auto item = small_case("resource-evidence");
	auto poly = test::nlft_bench::build_case_polynomial(item, "canonical");
	REQUIRE(poly);
	auto target = test::nlft_bench::prepare_target(*poly, item.degree);
	REQUIRE(target);
	auto completion = test::nlft_bench::complete_target(*target);
	REQUIRE(completion);

	check_completion_resource_evidence(*completion);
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
			test::nlft_bench::api::phase_validation_tolerance(*phases));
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
	REQUIRE(test::nlft_bench::validate_control_report(*preprocessed_controls,
	                                                  *monomial_control_poly));
	CHECK_FALSE(test::nlft_bench::validate_control_response(
			preprocessed_controls->controls().gates, *control_poly, 5.0e-8));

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
#endif

#if defined(QSP_NLFT_BENCH_CAMPAIGN_ROWS_PROCESS_TESTS)
TEST_CASE("Unexpected invalid-case stages retain an untimed diagnostic row",
          "[unit][qsp][benchmark][campaign][admission]") {
	auto item = small_case("unexpected-stage");
	auto context = row_context();
	auto row = test::nlft_bench::make_result_row(
			context, item, Scope::InverseOnly, std::nullopt, "2026-08-13T12:00:00Z");

	CHECK(test::nlft_bench::finish_expected_invalid(
			row, {.stage = "completion",
			      .code = "ConvergenceFailure",
			      .is_admission = false,
			      .resource_policy = std::nullopt}));
	CHECK(row.status == "error");
	CHECK(row.error_stage == "completion");
	CHECK_FALSE(row.duration_ns.has_value());
}

TEST_CASE("RSS child mode is one-shot and rejects timing controls",
          "[unit][qsp][benchmark][campaign][process]") {
	using test::nlft_bench::process::MeasurementKind;
	using test::nlft_bench::process::ObservationRole;
	using test::nlft_bench::process::RequestShape;

	auto const valid = RequestShape{.kind = MeasurementKind::Rss,
	                                .case_selected = true,
	                                .scope_selected = true,
	                                .observation_role = ObservationRole::Case,
	                                .child_evidence_output = true,
	                                .environment_sha256 = true,
	                                .timing_output = false,
	                                .warmup_count = false,
	                                .sample_count = false,
	                                .dry_run = false};
	CHECK(test::nlft_bench::process::validate_request(valid).has_value());

	auto changed = [valid](auto member, auto value) {
		auto result = valid;
		result.*member = value;
		return result;
	};
	for (auto invalid : {
					 changed(&RequestShape::timing_output, true),
					 changed(&RequestShape::warmup_count, true),
					 changed(&RequestShape::sample_count, true),
					 changed(&RequestShape::dry_run, true),
					 changed(&RequestShape::case_selected, false),
					 changed(&RequestShape::scope_selected, false),
					 changed(&RequestShape::observation_role,
					         std::optional<ObservationRole>{}),
					 changed(&RequestShape::child_evidence_output, false),
					 changed(&RequestShape::environment_sha256, false),
			 }) {
		CHECK_FALSE(test::nlft_bench::process::validate_request(invalid));
	}
}

TEST_CASE("Timing mode preserves its sampling contract",
          "[unit][qsp][benchmark][campaign][process]") {
	using test::nlft_bench::process::MeasurementKind;
	using test::nlft_bench::process::RequestShape;

	auto const valid = RequestShape{.kind = MeasurementKind::Timing,
	                                .case_selected = false,
	                                .scope_selected = false,
	                                .observation_role = std::nullopt,
	                                .child_evidence_output = false,
	                                .environment_sha256 = false,
	                                .timing_output = true,
	                                .warmup_count = true,
	                                .sample_count = true,
	                                .dry_run = false};
	CHECK(test::nlft_bench::process::validate_request(valid).has_value());
	auto with_role = valid;
	with_role.observation_role =
			test::nlft_bench::process::ObservationRole::Control;
	CHECK_FALSE(test::nlft_bench::process::validate_request(with_role));
	auto with_child_output = valid;
	with_child_output.child_evidence_output = true;
	CHECK_FALSE(test::nlft_bench::process::validate_request(with_child_output));
	auto with_environment_identity = valid;
	with_environment_identity.environment_sha256 = true;
	CHECK_FALSE(
			test::nlft_bench::process::validate_request(with_environment_identity));
}

TEST_CASE("RSS child evidence is canonical, exact, and contains no timing data",
          "[unit][qsp][benchmark][campaign][process]") {
	using namespace test::nlft_bench;
	auto evidence = process::ChildEvidence{
			.observation_role = "case",
			.implementation_id = "candidate",
			.build_id = "candidate-release",
			.run_id = "rss-sequenced",
			.case_id = "fixture",
			.scope_id = "inverse_only",
			.timed_input_sha256 = std::string(64, 'a'),
			.input_inventory_sha256 = std::string(64, 'b'),
			.environment_sha256 = std::string(64, 'c'),
			.executor = {.kind = "sequenced",
			             .hpx_version = std::nullopt,
			             .requested_workers = std::nullopt,
			             .observed_workers = 1,
			             .scheduler = std::nullopt,
			             .pool = std::nullopt},
			.affinity = {.kind = "cpu-set", .cpus = {2, 4}},
			.setup_status = "ok",
			.execution_count = 1,
			.validation_count = 1,
			.correctness = {.passed = true,
			                .error_stage = std::nullopt,
			                .error_code = std::nullopt,
			                .evidence = {.completion_error_l2 = 1.0e-14,
			                             .inlft_error_l2 = std::nullopt,
			                             .inlft_error_linf = std::nullopt,
			                             .forward_error_linf = std::nullopt,
			                             .forward_reference_role = std::nullopt,
			                             .gamma_count = 8,
			                             .solver_response_linf = std::nullopt}},
			.unavailable_evidence = {}};
	process::refresh_unavailable_evidence(evidence);
	auto encoded = process::encode_child_evidence(evidence);
	REQUIRE(encoded);
	CHECK(encoded->back() == '\n');
	CHECK(encoded->find("steady_clock") == std::string::npos);
	CHECK(encoded->find("duration") == std::string::npos);
	CHECK(encoded->find("peak_rss") == std::string::npos);

	auto decoded = process::decode_child_evidence(*encoded);
	REQUIRE(decoded);
	CHECK(*decoded == evidence);
	auto hpx = evidence;
	hpx.run_id = "rss-hpx-2";
	hpx.executor = {.kind = "hpx",
	                .hpx_version = "1.11.0",
	                .requested_workers = 2,
	                .observed_workers = 2,
	                .scheduler = "local-priority-fifo",
	                .pool = "default"};
	process::refresh_unavailable_evidence(hpx);
	CHECK(process::validate_child_evidence(hpx));
	for (auto const role : {ForwardReferenceRole::MathematicalOracle,
	                        ForwardReferenceRole::RegressionReference}) {
		auto forward = evidence;
		forward.scope_id = "forward_only";
		forward.correctness.evidence.forward_error_linf = 0x1p-20;
		forward.correctness.evidence.forward_reference_role = role;
		process::refresh_unavailable_evidence(forward);
		auto const forward_encoded = process::encode_child_evidence(forward);
		REQUIRE(forward_encoded.has_value());
		auto const forward_decoded =
				process::decode_child_evidence(*forward_encoded);
		REQUIRE(forward_decoded.has_value());
		CHECK(forward_decoded->correctness.evidence.forward_reference_role == role);
	}

	auto control = evidence;
	control.observation_role = "control";
	control.execution_count = 0;
	control.validation_count = 0;
	control.correctness = {};
	process::refresh_unavailable_evidence(control);
	REQUIRE(process::validate_child_evidence(control));
	auto controls_with_metrics =
			std::array{control, control, control, control, control, control, control};
	controls_with_metrics[0].correctness.evidence.completion_error_l2 = 0.0;
	controls_with_metrics[1].correctness.evidence.inlft_error_l2 = 0.0;
	controls_with_metrics[2].correctness.evidence.inlft_error_linf = 0.0;
	controls_with_metrics[3].correctness.evidence.forward_error_linf = 0.0;
	controls_with_metrics[4].correctness.evidence.forward_reference_role =
			ForwardReferenceRole::MathematicalOracle;
	controls_with_metrics[5].correctness.evidence.gamma_count = 0;
	controls_with_metrics[6].correctness.evidence.solver_response_linf = 0.0;
	std::ranges::for_each(controls_with_metrics, [](auto& invalid) {
		process::refresh_unavailable_evidence(invalid);
		CHECK_FALSE(process::validate_child_evidence(invalid));
	});

	auto nonfinite = std::array{evidence, evidence, evidence, evidence, evidence};
	for (auto* metric :
	     {&nonfinite[0].correctness.evidence.completion_error_l2,
	      &nonfinite[1].correctness.evidence.inlft_error_l2,
	      &nonfinite[2].correctness.evidence.inlft_error_linf,
	      &nonfinite[3].correctness.evidence.forward_error_linf,
	      &nonfinite[4].correctness.evidence.solver_response_linf}) {
		*metric = std::numeric_limits<double>::infinity();
	}
	std::ranges::for_each(nonfinite, [](auto& invalid) {
		process::refresh_unavailable_evidence(invalid);
		CHECK_FALSE(process::validate_child_evidence(invalid));
	});
	auto negative = evidence;
	negative.correctness.evidence.inlft_error_linf = -1.0;
	process::refresh_unavailable_evidence(negative);
	CHECK_FALSE(process::validate_child_evidence(negative));
	auto wrong_affinity = evidence;
	wrong_affinity.affinity.kind = "sched_getaffinity";
	process::refresh_unavailable_evidence(wrong_affinity);
	CHECK_FALSE(process::validate_child_evidence(wrong_affinity));
	auto unordered_affinity = evidence;
	unordered_affinity.affinity.cpus = {4, 2};
	process::refresh_unavailable_evidence(unordered_affinity);
	CHECK_FALSE(process::validate_child_evidence(unordered_affinity));
	auto duplicate_affinity = evidence;
	duplicate_affinity.affinity.cpus = {2, 2};
	process::refresh_unavailable_evidence(duplicate_affinity);
	CHECK_FALSE(process::validate_child_evidence(duplicate_affinity));
	auto missing_gamma = evidence;
	missing_gamma.correctness.evidence.gamma_count = std::nullopt;
	process::refresh_unavailable_evidence(missing_gamma);
	CHECK_FALSE(process::validate_child_evidence(missing_gamma));
	auto empty_failure = evidence;
	empty_failure.correctness.passed = false;
	empty_failure.correctness.error_stage = "";
	empty_failure.correctness.error_code = "";
	process::refresh_unavailable_evidence(empty_failure);
	CHECK_FALSE(process::validate_child_evidence(empty_failure));
}

TEST_CASE("RSS executor setup reports the initialized team",
          "[unit][qsp][benchmark][campaign][process]") {
	auto const requested =
			test::nlft_bench::ExecutorEvidence{.kind = "sequenced",
			                                   .hpx_version = std::nullopt,
			                                   .requested_workers = std::nullopt,
			                                   .effective_workers = 1,
			                                   .scheduler = std::nullopt,
			                                   .pool = std::nullopt};
	auto observed = test::nlft_bench::process::initialize_executor(requested);
	REQUIRE(observed);
	CHECK(observed->kind == "sequenced");
	CHECK(observed->observed_workers == 1);
}
#endif
