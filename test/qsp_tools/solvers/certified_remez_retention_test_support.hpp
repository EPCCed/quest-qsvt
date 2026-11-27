#pragma once

#include <qsp_approximation_synthesis.hpp>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cmath>

namespace approximation_retention_test {
namespace app = qsp_tools::approximation;
namespace solvers = qsp_tools::solvers;
namespace remez = qsp_tools::remez;

struct CountedQuadratic final {
	std::atomic_size_t& calls;
	template <typename Scalar>
	auto operator()(Scalar const& x) const -> Scalar {
		calls.fetch_add(1, std::memory_order_relaxed);
		return Scalar{x * x / Scalar{4}};
	}
};

template <qsp_tools::execution::QSPExecutor Executor>
void check_retention(Executor const& executor) {
	auto isolation = qsp_tools::critical_point::RootIsolationConfig<double>::create(
			{.max_work_items = 0});
	REQUIRE(isolation);
	auto remez_options = remez::RemezOptions<double>{};
	remez_options.max_iterations = 1;
	remez_options.root_isolation = *isolation;
	auto config = remez::RemezConfig<double>::create(remez_options);
	REQUIRE(config);
	auto method = app::CertifiedRemez<double>{*config};
	auto request = app::FixedDegreeRequest<double>::create({.degree = 0});
	REQUIRE(request);
	auto calls = std::atomic_size_t{};
	auto target = CountedQuadratic{calls};
	auto candidate = method.construct_candidate(executor, target, *request);
	REQUIRE(candidate);
	REQUIRE(candidate->termination() == remez::RemezTermination::StationaryIsolationIncomplete);
	CHECK(std::abs(candidate->polynomial().evaluate(0) - 0.25) < 1e-12);
	calls.store(0);
	auto options = solvers::ApproximationSynthesisOptions<double>{};
	options.retain_approximation_on_failure = true;
	// If synthesis were incorrectly started, this independent inverse limit
	// would return a different typed stage failure.
	options.pipeline.nlft.max_resident_bytes = 1;
	auto retained = [&] {
		auto result = solvers::run_function_qsp(executor, method, target, *request, options);
		REQUIRE_FALSE(result.synthesis);
		auto const* failure = std::get_if<app::Failure>(&result.synthesis.error());
		REQUIRE(failure);
		CHECK(failure->code == app::FailureCode::nonconvergence);
		CHECK(failure->termination == remez::RemezTermination::StationaryIsolationIncomplete);
		CHECK(calls.load() > 0);
		CHECK(result.approximation.has_value());
		return result.approximation;
	}();
	if (retained) {
		REQUIRE(retained->coefficients().size() == 1);
		CHECK(std::abs(retained->coefficients()[0] - 0.25) < 1e-12);
		CHECK(std::abs(retained->evaluate(0) - 0.25) < 1e-12);
		CHECK(retained->method() == method.name);
		CHECK(retained->optimizer_termination() ==
		      remez::RemezTermination::StationaryIsolationIncomplete);
		CHECK_FALSE(retained->minimax_proof_kind());
		REQUIRE(retained->error().uniform_upper_bound);
		CHECK(retained->error().uniform_upper_bound->value > 0.2);
		CHECK(retained->error().uniform_upper_bound->value == candidate->upper_bound());
		REQUIRE(retained->error().minimax_gap);
		CHECK(retained->error().minimax_gap->upper_bound == candidate->gap());
		CHECK_FALSE(retained->error().sampled_maximum);
		REQUIRE(retained->completion_failure());
		CHECK(retained->completion_failure()->code == app::FailureCode::nonconvergence);
		CHECK(retained->completion_failure()->termination == retained->optimizer_termination());
	}

	options.retain_approximation_on_failure = false;
	auto omitted = solvers::run_function_qsp(executor, method, target, *request, options);
	REQUIRE_FALSE(omitted.synthesis);
	CHECK_FALSE(omitted.approximation);
	auto const* failure = std::get_if<app::Failure>(&omitted.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->code == app::FailureCode::nonconvergence);
	CHECK(failure->termination == remez::RemezTermination::StationaryIsolationIncomplete);

	// Ordinary fixed approximation and the certified constructor still require
	// convergence even though convenience composition can retain a candidate.
	auto fixed = app::approximate(executor, method, target, *request);
	REQUIRE_FALSE(fixed);
	CHECK(fixed.error().code == app::FailureCode::nonconvergence);
	auto direct = method(executor, target, *request);
	REQUIRE_FALSE(direct);
	CHECK(direct.error().code == app::FailureCode::nonconvergence);

	auto bytes = app::result_storage_bytes(*request, method.name);
	REQUIRE(bytes);
	REQUIRE(*bytes > 0);
	options.retain_approximation_on_failure = true;
	options.max_retained_approximation_bytes = *bytes - 1;
	calls.store(0);
	auto denied = solvers::run_function_qsp(executor, method, target, *request, options);
	REQUIRE_FALSE(denied.synthesis);
	CHECK_FALSE(denied.approximation);
	failure = std::get_if<app::Failure>(&denied.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->code == app::FailureCode::resource_limit);
	CHECK(failure->requested_bytes == *bytes);
	CHECK(failure->available_bytes == *bytes - 1);
	CHECK(calls.load() == 0);
}
}  // namespace approximation_retention_test
