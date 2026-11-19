#include <qsp_solver.hpp>

#include <hpx/modules/executors.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;

namespace {

enum class ApproximationFault : std::uint8_t { BadAllocation, LengthError };

template <ApproximationFault Fault>
struct ThrowingMoveCertifiedFunction final {
	ThrowingMoveCertifiedFunction() = default;
	ThrowingMoveCertifiedFunction(ThrowingMoveCertifiedFunction const&) = default;
	ThrowingMoveCertifiedFunction(ThrowingMoveCertifiedFunction&&) {
		if constexpr (Fault == ApproximationFault::BadAllocation) {
			throw std::bad_alloc{};
		} else {
			throw std::length_error{"synthetic target sealing failure"};
		}
	}

	template <typename Value>
	[[nodiscard]] auto operator()(Value const& value) const -> Value {
		return value;
	}
};

template <ApproximationFault Fault>
struct ThrowingEvaluationCertifiedFunction final {
	template <typename Value>
	[[nodiscard]] auto operator()(Value const&) const -> Value {
		if constexpr (Fault == ApproximationFault::BadAllocation) {
			throw std::bad_alloc{};
		} else {
			throw std::length_error{"synthetic Remez dispatch failure"};
		}
	}
};

static_assert(remez::CertifyingRemezFunction<
							ThrowingMoveCertifiedFunction<ApproximationFault::BadAllocation>,
							double>);
static_assert(
		remez::CertifyingRemezFunction<
				ThrowingEvaluationCertifiedFunction<ApproximationFault::LengthError>,
				double>);

}  // namespace

TEST_CASE("QSP approximation returns the complete Remez report",
          "[unit][qsp_solver][remez][evidence]") {
	auto const exact_constant = []<typename Scalar>(Scalar) {
		return Scalar{1.0};
	};
	auto options = PipelineOptions<double>{};
	options.retention.source = true;
	auto request = make_function_phase_request<double>(
			exact_constant, 0, critical_point::interval_t<double>{-1.0, 1.0},
			options);
	REQUIRE(request.has_value());

	auto result =
			run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));

	REQUIRE_FALSE(result.has_value());
	// The exact unit target lets us inspect certified approximation evidence even
	// though the downstream completion stage cannot certify a strict margin.
	CHECK(result.error().code() == PipelineFailureCode::convergence_failure);
	auto const& partial = result.error().available_evidence();
	REQUIRE(partial);
	REQUIRE(partial->source);
	auto const* source =
			std::get_if<FunctionSourceEvidence<double>>(&*partial->source);
	REQUIRE(source != nullptr);
	auto const& approximation = source->approximation;
	CHECK(approximation.termination() == remez::RemezTermination::Certified);
	CHECK(approximation.proof_kind() ==
	      remez::RemezProofKind::ExactZeroGlobalBound);
	CHECK_THAT(approximation.polynomial().evaluate(0.25),
	           Catch::Matchers::WithinAbs(1.0, 1e-12));
}

TEST_CASE("QSP approximation validates and propagates its workspace cap",
          "[unit][qsp_solver][remez][resource][configuration]") {
	auto const exact_constant = []<typename Scalar>(Scalar) {
		return Scalar{1.0};
	};

	SECTION("a zero shared resource cap is invalid configuration") {
		auto options = PipelineOptions<double>{};
		options.remez.max_workspace_bytes = 0;

		auto request = make_function_phase_request<double>(
				exact_constant, 0, critical_point::interval_t<double>{-1.0, 1.0},
				options);

		REQUIRE_FALSE(request.has_value());
		CHECK(request.error().location() ==
		      PipelineFailureLocation{.stage = PipelineStage::validation,
		                              .index = 0});
		CHECK(request.error().code() == PipelineFailureCode::invalid_configuration);
		auto const* cause =
				std::get_if<PipelineRequestFailure>(&request.error().cause());
		REQUIRE(cause != nullptr);
		CHECK(*cause == PipelineRequestFailure::invalid_stage_policy);
	}

	SECTION("one byte below the degree-one alternation workspace is rejected") {
		constexpr auto reference_count = std::size_t{3};
		constexpr auto workspace_requirement =
				(reference_count * reference_count + 2U * reference_count) *
				sizeof(double);
		static_assert(workspace_requirement == 120);
		auto options = PipelineOptions<double>{};
		options.remez.max_workspace_bytes = workspace_requirement - 1U;
		auto request = make_function_phase_request<double>(
				exact_constant, 1, critical_point::interval_t<double>{-1.0, 1.0},
				options);
		REQUIRE(request.has_value());

		auto result =
				run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));

		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().location() ==
		      PipelineFailureLocation{.stage = PipelineStage::approximation,
		                              .index = 0});
		CHECK(result.error().code() == PipelineFailureCode::approximation_failure);
		auto const* failure = std::get_if<PipelineApproximationFailure<double>>(
				&result.error().cause());
		REQUIRE(failure != nullptr);
		REQUIRE(failure->cause);
		CHECK(*failure->cause == remez::RemezFailure::ResourceLimit);
		CHECK_FALSE(failure->report);
	}
}

TEST_CASE("QSP approximation seals allocation failures in its expected result",
          "[unit][qsp_solver][remez][resource]") {
	auto check_sealing = []<ApproximationFault Fault>() {
		auto function = ThrowingMoveCertifiedFunction<Fault>{};
		using RequestResult =
				decltype(make_function_phase_request<double>(function, 1));
		auto result = std::optional<RequestResult>{};
		REQUIRE_NOTHROW(
				result.emplace(make_function_phase_request<double>(function, 1)));
		REQUIRE(result.has_value());
		REQUIRE_FALSE(result->has_value());
		CHECK(result->error().location() ==
		      PipelineFailureLocation{.stage = PipelineStage::validation,
		                              .index = 0});
		CHECK(result->error().code() == PipelineFailureCode::resource_limit);
		auto const* cause =
				std::get_if<PipelineRequestFailure>(&result->error().cause());
		REQUIRE(cause != nullptr);
		CHECK(*cause == PipelineRequestFailure::allocation_failure);
	};
	auto check_dispatch = []<ApproximationFault Fault>() {
		auto function = ThrowingEvaluationCertifiedFunction<Fault>{};
		auto request = make_function_phase_request<double>(function, 1);
		REQUIRE(request.has_value());
		auto result = std::optional<PipelineResult<double>>{};
		REQUIRE_NOTHROW(result.emplace(
				run_qsp(hpx::execution::sequenced_executor{}, std::move(*request))));
		REQUIRE(result.has_value());
		REQUIRE_FALSE(result->has_value());
		CHECK(result->error().location() ==
		      PipelineFailureLocation{.stage = PipelineStage::approximation,
		                              .index = 0});
		CHECK(result->error().code() == PipelineFailureCode::resource_limit);
		auto const* failure =
				std::get_if<PipelineInfrastructureFailure>(&result->error().cause());
		REQUIRE(failure != nullptr);
		if constexpr (Fault == ApproximationFault::BadAllocation) {
			CHECK(failure->kind ==
			      PipelineInfrastructureFailureKind::allocation_failure);
		} else {
			CHECK(failure->kind == PipelineInfrastructureFailureKind::length_error);
		}
	};

	check_sealing.template operator()<ApproximationFault::BadAllocation>();
	check_sealing.template operator()<ApproximationFault::LengthError>();
	check_dispatch.template operator()<ApproximationFault::BadAllocation>();
	check_dispatch.template operator()<ApproximationFault::LengthError>();
}
