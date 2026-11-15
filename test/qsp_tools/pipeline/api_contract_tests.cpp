#include "test_support.hpp"

#include <hpx/modules/executors.hpp>
#include <hpx/modules/futures.hpp>

#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>
#include <variant>

namespace {

using qsp_pipeline_test::CertifiedConstant;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Polynomial;
using qsp_pipeline_test::Real;
using qsp_pipeline_test::Result;
using qsp_pipeline_test::Scalar;

static_assert(qsp_tools::solvers::PipelineReal<float>);
static_assert(qsp_tools::solvers::PipelineReal<double>);
static_assert(qsp_tools::solvers::PipelineReal<long double>);
static_assert(!qsp_tools::solvers::PipelineReal<int>);
static_assert(!std::same_as<qsp_tools::solvers::PhaseSynthesisResult<Real>,
                            qsp_tools::solvers::ControlSynthesisResult<Real>>);

TEST_CASE("Chebyshev-to-Laurent indices remain representable at int limits",
          "[unit][qsp][pipeline][preparation][index]") {
	constexpr auto maximum_degree = std::numeric_limits<int>::max() - 1;
	constexpr auto indices =
			qsp_tools::solvers::detail::chebyshev_to_laurent_indices(maximum_degree,
			                                                         maximum_degree);

	STATIC_REQUIRE(indices.has_value());
	STATIC_REQUIRE(indices->first == maximum_degree);
	STATIC_REQUIRE(indices->second == 0);
	STATIC_REQUIRE_FALSE(qsp_tools::solvers::detail::chebyshev_to_laurent_indices(
													 maximum_degree, -1)
	                         .has_value());
}

class MoveOnlyCertifiedConstant final {
 public:
	explicit MoveOnlyCertifiedConstant(std::shared_ptr<int> lifetime)
			: lifetime_{std::move(lifetime)} {}
	MoveOnlyCertifiedConstant(MoveOnlyCertifiedConstant const&) = delete;
	auto operator=(MoveOnlyCertifiedConstant const&)
			-> MoveOnlyCertifiedConstant& = delete;
	MoveOnlyCertifiedConstant(MoveOnlyCertifiedConstant&&) noexcept = default;
	auto operator=(MoveOnlyCertifiedConstant&&) noexcept
			-> MoveOnlyCertifiedConstant& = default;

	template <typename Value>
	[[nodiscard]] auto operator()(Value const&) const -> Value {
		return Value{0.25};
	}

 private:
	std::shared_ptr<int> lifetime_;
};

struct PointOnly final {
	[[nodiscard]] auto operator()(Real value) const -> Real { return value; }
};

template <typename Function>
concept FunctionPhaseRequestable = requires(Function&& function) {
	qsp_tools::solvers::make_function_phase_request<Real>(
			std::forward<Function>(function), 0,
			qsp_tools::critical_point::interval_t<Real>{-1.0, 1.0}, Options{});
};

static_assert(FunctionPhaseRequestable<CertifiedConstant>);
static_assert(FunctionPhaseRequestable<CertifiedConstant&>);
static_assert(FunctionPhaseRequestable<MoveOnlyCertifiedConstant>);
static_assert(!FunctionPhaseRequestable<MoveOnlyCertifiedConstant&>);
static_assert(!FunctionPhaseRequestable<PointOnly>);

static_assert(requires(Polynomial polynomial, Options options) {
	{
		qsp_tools::solvers::make_polynomial_phase_request(std::move(polynomial),
		                                                  options)
	};
	{
		qsp_tools::solvers::make_polynomial_control_request(std::move(polynomial),
		                                                    options)
	};
});

TEST_CASE("Unified QSP requests expose executor-first submit and run roots",
          "[unit][qsp][pipeline][api]") {
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.0, 0.0}, Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(request.has_value());

	static_assert(std::same_as<decltype(qsp_tools::solvers::submit_qsp(
																 hpx::execution::sequenced_executor{},
																 std::move(*request))),
	                           hpx::future<Result>>);

	auto second = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.0, 0.0}, Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(second.has_value());
	static_assert(std::same_as<decltype(qsp_tools::solvers::run_qsp(
																 hpx::execution::sequenced_executor{},
																 std::move(*second))),
	                           Result>);
}

TEST_CASE("QSP function requests decay-own move-only certifying callables",
          "[unit][qsp][pipeline][api][ownership]") {
	auto lifetime = std::make_shared<int>(17);
	auto request = qsp_tools::solvers::make_function_phase_request<Real>(
			MoveOnlyCertifiedConstant{lifetime}, 0,
			qsp_tools::critical_point::interval_t<Real>{-1.0, 1.0}, Options{});
	REQUIRE(request.has_value());
	CHECK(lifetime.use_count() == 2);
}

TEST_CASE("QSP polynomial requests materialize owned coefficients",
          "[unit][qsp][pipeline][api][ownership]") {
	auto polynomial = Polynomial{{Scalar{0.125, 0.0}, Scalar{0.25, 0.0}}, 0};
	auto request =
			qsp_tools::solvers::make_polynomial_phase_request(polynomial, Options{});
	REQUIRE(request.has_value());

	polynomial = Polynomial{{Scalar{0.5, 0.0}}, 0};
	CHECK(request->polynomial().coeffs_dense()(0) == Scalar{0.125, 0.0});
	CHECK(request->polynomial().coeffs_dense()(1) == Scalar{0.25, 0.0});
}

TEST_CASE("Polynomial coefficient admission precedes source snapshotting",
          "[unit][qsp][pipeline][resources][materialization]") {
	auto options = Options{};
	options.preparation.max_coefficients = 1U;
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.0, 0.0}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().location() ==
	      qsp_tools::solvers::PipelineFailureLocation{
						.stage = qsp_tools::solvers::PipelineStage::materialization,
						.index = 0});
	CHECK(result.error().code() ==
	      qsp_tools::solvers::PipelineFailureCode::resource_limit);
	auto const* cause =
			std::get_if<qsp_tools::solvers::PipelineInfrastructureFailure>(
					&result.error().cause());
	REQUIRE(cause != nullptr);
	CHECK(
			cause->kind ==
			qsp_tools::solvers::PipelineInfrastructureFailureKind::coefficient_limit);
}

TEST_CASE(
		"Retention ownership is allocated before production and publication shares "
		"payloads",
		"[unit][qsp][pipeline][evidence][retention][allocation]") {
	using namespace qsp_tools::solvers;
	using Source = PipelineSourceEvidence<Real>;
	using Completion = qsp_tools::weiss::CompletionReport<Scalar>;
	auto calls = std::size_t{};
	auto fail_at = std::numeric_limits<std::size_t>::max();
	auto allocate =
			[&]<typename Value, typename... Arguments>(Arguments&&... arguments) {
				if (++calls == fail_at) {
					throw std::bad_alloc{};
				}
				return std::make_shared<Value>(std::forward<Arguments>(arguments)...);
			};
	auto retention = detail::PipelineRetentionState<Real>{
			.policy = {
					.source = true, .normalized_target = true, .completion = true}};
	auto capped = retention;
	capped.policy.max_bytes = 0;
	fail_at = 1U;
	auto rejected_cap = detail::reserve_pipeline_artifact<Source>(
			capped, true, 4096U * sizeof(Scalar), allocate);
	REQUIRE_FALSE(rejected_cap.has_value());
	CHECK(calls == 0U);
	CHECK(std::get<PipelineInfrastructureFailure>(rejected_cap.error().cause)
	          .kind == PipelineInfrastructureFailureKind::retention_limit);
	fail_at = std::numeric_limits<std::size_t>::max();
	auto reserved = detail::reserve_pipeline_artifact<Source>(
			retention, true, 4096U * sizeof(Scalar), allocate);
	REQUIRE(reserved.has_value());
	CHECK(calls == 2U);

	// The producing allocation is moved into the already admitted owner.
	auto coefficients =
			Eigen::VectorX<Scalar>::Constant(4096, Scalar{0.125, 0.0}).eval();
	auto const* original_payload = coefficients.data();
	auto source = reserved->commit(Source{PolynomialSourceSnapshot<Real>{
			.basis = qsp_tools::polynomial::Basis::Chebyshev,
			.coefficients = std::move(coefficients),
			.offset = 0,
			.parameters = {}}});
	reserved->state.evidence->source = source;
	auto const& snapshot = std::get<PolynomialSourceSnapshot<Real>>(*source);
	CHECK(snapshot.coefficients.data() == original_payload);
	auto const committed = reserved->state.evidence;

	for (auto const allocation : {1U, 2U}) {
		auto const before = calls;
		fail_at = before + allocation;
		auto rejected = detail::reserve_pipeline_artifact<Completion>(
				reserved->state, true, 4096U * sizeof(Scalar), allocate);
		REQUIRE_FALSE(rejected.has_value());
		CHECK(calls == fail_at);
		auto const* cause =
				std::get_if<PipelineInfrastructureFailure>(&rejected.error().cause);
		REQUIRE(cause);
		CHECK(cause->kind ==
		      PipelineInfrastructureFailureKind::retention_allocation_failure);
		CHECK(rejected.error().evidence == committed);
		CHECK_FALSE(committed->completion);
	}

	// No ownership allocation remains available while the failure is published.
	fail_at = calls + 1U;
	auto const before_publication = calls;
	auto failure = detail::stage_failure<Real>(
			PipelineFailureCode::resource_limit,
			qsp_tools::nlft::Error::ResourceLimit, committed);
	auto published = detail::public_failure<Real>(
			detail::graph::IndexedFailure<detail::PipelineStageFailure<Real>>{
					{.stage = detail::graph::StageId::inverse_nlft, .index = 0},
					std::move(failure)});
	CHECK(calls == before_publication);
	CHECK(published.available_evidence() == committed);
	CHECK(published.available_evidence()->source == source);
	CHECK(std::get<PolynomialSourceSnapshot<Real>>(
						*published.available_evidence()->source)
	          .coefficients.data() == original_payload);
	CHECK(snapshot.coefficients(4095) == Scalar{0.125, 0.0});
}

TEST_CASE(
		"Function requests do not promise a bounded approximation-history "
		"retention policy",
		"[unit][qsp][pipeline][api][retention]") {
	auto options = Options{};
	options.retention.source = true;
	auto request = qsp_tools::solvers::make_function_phase_request<Real>(
			CertifiedConstant{}, 0,
			qsp_tools::critical_point::interval_t<Real>{-1.0, 1.0}, options);
	REQUIRE_FALSE(request.has_value());
	CHECK(request.error().location().stage ==
	      qsp_tools::solvers::PipelineStage::validation);
	CHECK(request.error().code() ==
	      qsp_tools::solvers::PipelineFailureCode::invalid_configuration);
	CHECK(std::get<qsp_tools::solvers::PipelineRequestFailure>(
						request.error().cause()) ==
	      qsp_tools::solvers::PipelineRequestFailure::invalid_stage_policy);
}

}  // namespace
