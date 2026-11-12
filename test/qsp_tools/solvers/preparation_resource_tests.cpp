#include "solver_test_support.hpp"

#include <hpx/modules/executors.hpp>

#include <Eigen/Core>

#include <catch2/catch_test_macros.hpp>

#include <complex>
#include <cstddef>
#include <expected>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>
#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

namespace {

template <typename Polynomial>
[[nodiscard]] auto run_typed_phase(Polynomial polynomial,
                                   Options options = {}) -> Result {
	auto request =
			make_polynomial_phase_request(std::move(polynomial), std::move(options));
	if (!request) {
		return std::unexpected(std::move(request.error()));
	}
	return run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
}

template <polynomial::Basis BasisValue>
[[nodiscard]] auto four_coefficient_target()
		-> polynomial::Polynomial<Scalar, BasisValue> {
	return polynomial::Polynomial<Scalar, BasisValue>{
			Eigen::VectorX<Scalar>::Constant(4, Scalar{0.125, 0.0}), 0};
}

auto check_preparation_limit(Result const& result,
                             PipelineInfrastructureFailureKind kind,
                             std::size_t requested,
                             std::size_t available) -> void {
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().location() ==
	      (PipelineFailureLocation{.stage = PipelineStage::materialization,
	                               .index = 0}));
	CHECK(result.error().code() == PipelineFailureCode::resource_limit);
	auto const* cause =
			std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
	REQUIRE(cause != nullptr);
	CHECK(cause->kind == kind);
	CHECK(cause->requested == requested);
	CHECK(cause->available == available);
	// A materialization failure has not yet produced a source snapshot or run
	// the basis-conversion preparation node.
	CHECK_FALSE(result.error().available_evidence());
}

class LengthErrorCertifiedFunction final {
 public:
	LengthErrorCertifiedFunction() = default;
	LengthErrorCertifiedFunction(LengthErrorCertifiedFunction const&) = default;
	LengthErrorCertifiedFunction(LengthErrorCertifiedFunction&&) {
		throw std::length_error{"synthetic request ownership overflow"};
	}

	template <typename Value>
	[[nodiscard]] auto operator()(Value const& value) const -> Value {
		return value;
	}
};

static_assert(
		remez::CertifyingRemezFunction<LengthErrorCertifiedFunction, Real>);

}  // namespace

TEST_CASE("Classic preprocessing enforces resource caps before conversion",
          "[unit][qsp_solver][resource][conversion][preflight]") {
	constexpr auto count = std::size_t{4};
	constexpr auto square = count * count;
	constexpr auto workspace_requirement =
			(square + std::size_t{7} * count) * sizeof(Scalar) +
			count * sizeof(Eigen::VectorXcd);
	constexpr auto direct_workspace_requirement =
			std::size_t{7} * count * sizeof(Scalar);
	constexpr auto work_requirement =
			std::size_t{8} * square * count + std::size_t{16} * square;

	SECTION("coefficient count") {
		auto options = Options{};
		options.preparation.max_coefficients = count - 1U;
		auto result = run_typed_phase(
				four_coefficient_target<polynomial::Basis::Monomial>(), options);
		check_preparation_limit(
				result, PipelineInfrastructureFailureKind::coefficient_limit, count,
				count - 1U);
	}
	SECTION("workspace") {
		auto options = Options{};
		options.preparation.max_workspace_bytes = workspace_requirement - 1U;
		auto result = run_typed_phase(
				four_coefficient_target<polynomial::Basis::Monomial>(), options);
		check_preparation_limit(
				result, PipelineInfrastructureFailureKind::workspace_limit,
				workspace_requirement, workspace_requirement - 1U);
	}
	SECTION("work") {
		auto options = Options{};
		options.preparation.max_work = work_requirement - 1U;
		auto result = run_typed_phase(
				four_coefficient_target<polynomial::Basis::Monomial>(), options);
		check_preparation_limit(result,
		                        PipelineInfrastructureFailureKind::work_limit,
		                        work_requirement, work_requirement - 1U);
	}
	SECTION("direct Chebyshev workspace") {
		auto options = Options{};
		options.preparation.max_workspace_bytes = direct_workspace_requirement - 1U;
		auto result = run_typed_phase(
				four_coefficient_target<polynomial::Basis::Chebyshev>(), options);
		check_preparation_limit(
				result, PipelineInfrastructureFailureKind::workspace_limit,
				direct_workspace_requirement, direct_workspace_requirement - 1U);
	}
	SECTION("orthogonal small-system work") {
		auto options = Options{};
		options.preparation.max_work = work_requirement - 1U;
		auto result = run_typed_phase(
				four_coefficient_target<polynomial::Basis::Hermite>(), options);
		check_preparation_limit(result,
		                        PipelineInfrastructureFailureKind::work_limit,
		                        work_requirement, work_requirement - 1U);
	}
}

TEST_CASE("Expected QSP endpoints translate length allocation failures",
          "[unit][qsp_solver][resource][allocation]") {
	auto request = make_function_phase_request<Real>(
			LengthErrorCertifiedFunction{}, 1);

	REQUIRE_FALSE(request.has_value());
	CHECK(request.error().location() ==
	      (PipelineFailureLocation{.stage = PipelineStage::validation, .index = 0}));
	CHECK(request.error().code() == PipelineFailureCode::resource_limit);
	auto const* cause =
			std::get_if<PipelineRequestFailure>(&request.error().cause());
	REQUIRE(cause != nullptr);
	CHECK(*cause == PipelineRequestFailure::allocation_failure);
}

TEST_CASE("Dense Laurent target admission precedes its bounded allocator",
          "[unit][qsp_solver][resource][support][allocation]") {
	auto allocations = std::size_t{};
	auto allocated_count = Eigen::Index{};
	auto allocate = [&](Eigen::Index count) -> Eigen::VectorX<Scalar> {
		++allocations;
		allocated_count = count;
		// The seam cannot allocate a large object even if admission regresses.
		if (count > 33) {
			throw std::bad_alloc{};
		}
		return Eigen::VectorX<Scalar>::Zero(count);
	};
	auto const prepare = [&](Laurent const& input, Options options) {
		return qsp_tools::solvers::detail::prepare_retained_target<
				PipelineRoute::controls, Real>(input, {}, options, {}, false, allocate);
	};
	auto input = Laurent{Eigen::VectorX<Scalar>::Constant(1, Scalar{0.25, 0.0}), 32};
	auto options = Options{};

	SECTION("coefficient cap") {
		options.preparation.max_coefficients = 32U;
		auto result = prepare(input, options);
		REQUIRE_FALSE(result.has_value());
		CHECK(std::get<PipelineInfrastructureFailure>(result.error().cause).kind ==
		      PipelineInfrastructureFailureKind::coefficient_limit);
		CHECK(allocations == 0U);
	}
	SECTION("byte cap") {
		options.preparation.max_workspace_bytes = 231U * sizeof(Scalar) - 1U;
		auto result = prepare(input, options);
		REQUIRE_FALSE(result.has_value());
		CHECK(std::get<PipelineInfrastructureFailure>(result.error().cause).kind ==
		      PipelineInfrastructureFailureKind::workspace_limit);
		CHECK(allocations == 0U);
	}
	SECTION("work cap") {
		options.preparation.max_work = 263U;
		auto result = prepare(input, options);
		REQUIRE_FALSE(result.has_value());
		CHECK(std::get<PipelineInfrastructureFailure>(result.error().cause).kind ==
		      PipelineInfrastructureFailureKind::work_limit);
		CHECK(allocations == 0U);
	}
	SECTION("admitted size is the allocated size") {
		options.preparation = {.max_coefficients = 33U,
		                       .max_workspace_bytes = 231U * sizeof(Scalar),
		                       .max_work = 264U};
		auto result = prepare(input, options);
		REQUIRE(result.has_value());
		CHECK(allocations == 1U);
		CHECK(allocated_count == 33);
		CHECK(result->target.size() == 33);
		CHECK(result->target.coeffs_dense().head(32).isZero());
		CHECK(result->target.at(32) == Scalar{0.25, 0.0});
	}
	SECTION("unrepresentable dense count is not an exhausted cap") {
		input = Laurent{Eigen::VectorX<Scalar>::Constant(1, Scalar{0.25, 0.0}),
		                std::numeric_limits<int>::max()};
		options.preparation = {
				.max_coefficients = std::numeric_limits<std::size_t>::max(),
				.max_workspace_bytes = std::numeric_limits<std::size_t>::max(),
				.max_work = std::numeric_limits<std::size_t>::max()};
		auto result = prepare(input, options);
		REQUIRE_FALSE(result.has_value());
		CHECK(std::get<PipelineInfrastructureFailure>(result.error().cause).kind ==
		      PipelineInfrastructureFailureKind::index_overflow);
		CHECK(allocations == 0U);
	}
	SECTION("zero target ignores its unused extreme offset") {
		input = Laurent{Eigen::VectorX<Scalar>::Zero(1),
		                std::numeric_limits<int>::min()};
		auto result = prepare(input, options);
		REQUIRE(result.has_value());
		CHECK(allocations == 1U);
		CHECK(allocated_count == 1);
		CHECK(result->target.offset() == 0);
		CHECK(result->target.size() == 1);
		CHECK(result->target.at(0) == Scalar{});
	}
}
