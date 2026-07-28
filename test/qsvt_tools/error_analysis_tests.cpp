#include "error_analysis.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <limits>

namespace {
using namespace qsvt_tools::analysis;
using Catch::Matchers::WithinAbs;

auto theorem_evidence() -> ValidationEvidence {
	return ValidationEvidence{
			.finite_matrices = true,
			.power_of_two_dimensions = true,
			.unitary_controls = true,
			.controls_disjoint = true,
			.normalized_isometries = true,
			.route_contract = true,
			.postselection_layout = true,
			.polynomial_has_required_parity = true,
			.qsvt_bounded = true,
			.reference_contractive = true,
			.encoding_contractive = true,
	};
}
}  // namespace

TEST_CASE(
		"block-encoding guarantees propagate product and hermitianization errors",
		"[qsvt][error-analysis]") {
	auto lhs = BlockEncodingGuarantee{
			.alpha = 2.0, .block_error = 0.1, .provenance = "A"};
	auto rhs = BlockEncodingGuarantee{
			.alpha = 3.0, .block_error = 0.2, .provenance = "B"};

	auto multiplied = product(lhs, rhs);
	REQUIRE(multiplied.has_value());
	CHECK_THAT(multiplied->alpha, WithinAbs(6.0, 1e-15));
	CHECK_THAT(multiplied->block_error, WithinAbs(0.7, 1e-15));
	CHECK_FALSE(multiplied->full_oracle_error.has_value());

	auto dilated = hermitianize(*multiplied);
	REQUIRE(dilated.has_value());
	CHECK_THAT(dilated->alpha, WithinAbs(6.0, 1e-15));
	CHECK_THAT(dilated->block_error, WithinAbs(0.7, 1e-15));
}

TEST_CASE(
		"standard error report emits theorem bound only with recorded premises",
		"[qsvt][error-analysis]") {
	auto guarantee = BlockEncodingGuarantee{
			.alpha = 2.0,
			.block_error = 0.02,
			.full_oracle_error = 0.001,
			.provenance = "fixture",
			.validation = theorem_evidence(),
	};
	auto report = estimate_standard(guarantee, 5,
	                                ErrorBudget{.polynomial_approximation = 0.1,
	                                            .phase_synthesis = 0.01,
	                                            .execution = 0.001});
	REQUIRE(report.has_value());
	CHECK(report->status == CertificationStatus::Certified);
	REQUIRE(report->qsvt_robustness_bound.has_value());
	CHECK_THAT(*report->qsvt_robustness_bound, WithinAbs(2.0, 1e-15));
	REQUIRE(report->oracle_query_telescoping_bound.has_value());
	CHECK_THAT(*report->oracle_query_telescoping_bound, WithinAbs(0.005, 1e-15));
	CHECK_THAT(report->budget.encoding, WithinAbs(2.005, 1e-15));

	guarantee.validation.qsvt_bounded = false;
	auto withheld = estimate_standard(guarantee, 5);
	REQUIRE(withheld.has_value());
	CHECK(withheld->status == CertificationStatus::Uncertified);
	CHECK_FALSE(withheld->qsvt_robustness_bound.has_value());
}

TEST_CASE(
		"generalized propagation preserves known budgets but remains uncertified",
		"[qsvt][error-analysis]") {
	auto guarantee = BlockEncodingGuarantee{
			.alpha = 1.0,
			.block_error = 1e-4,
			.full_oracle_error = 2e-5,
			.provenance = "generalized-fixture",
	};
	auto report =
			estimate_generalized(guarantee, 7, TransformRoute::Multiplication,
	                         ErrorBudget{.polynomial_approximation = 3e-4});
	REQUIRE(report.has_value());
	CHECK(report->status == CertificationStatus::Uncertified);
	REQUIRE(report->oracle_query_telescoping_bound.has_value());
	CHECK_THAT(*report->oracle_query_telescoping_bound, WithinAbs(1.4e-4, 1e-15));
}

TEST_CASE(
		"error reports reject invalid guarantees, defects, and budget entries",
		"[qsvt][error-analysis][validation]") {
	auto const unmeasured = BlockEncodingGuarantee{};
	CHECK_FALSE(unmeasured.validation.observed_unitarity_defect.has_value());
	CHECK_FALSE(unmeasured.validation.observed_isometry_defect.has_value());
	CHECK_FALSE(
			unmeasured.validation.observed_oracle_hermiticity_defect.has_value());
	CHECK_FALSE(unmeasured.validation.hermiticity_tolerance.has_value());

	auto invalid_alpha = BlockEncodingGuarantee{.alpha = 0.0};
	CHECK(validate(invalid_alpha) ==
	      std::unexpected(GuaranteeError::InvalidNormalization));

	auto invalid_defect = BlockEncodingGuarantee{};
	invalid_defect.validation.observed_unitarity_defect = -1.0;
	CHECK(validate(invalid_defect) ==
	      std::unexpected(GuaranteeError::InvalidError));

	auto invalid_hermiticity_defect = BlockEncodingGuarantee{};
	invalid_hermiticity_defect.validation.observed_oracle_hermiticity_defect =
			-1.0;
	CHECK(validate(invalid_hermiticity_defect) ==
	      std::unexpected(GuaranteeError::InvalidError));

	auto invalid_hermiticity_tolerance = BlockEncodingGuarantee{};
	invalid_hermiticity_tolerance.validation.hermiticity_tolerance =
			std::numeric_limits<double>::infinity();
	CHECK(validate(invalid_hermiticity_tolerance) ==
	      std::unexpected(GuaranteeError::InvalidError));

	auto valid = BlockEncodingGuarantee{};
	CHECK_FALSE(estimate_standard(valid, 2, ErrorBudget{.encoding = -1.0}));
	CHECK_FALSE(estimate_generalized(
			valid, 2, TransformRoute::Hermitianized,
			ErrorBudget{.phase_synthesis = std::numeric_limits<double>::infinity()}));
}

TEST_CASE("empirical diagnostics report observations rather than certificates",
          "[qsvt][error-analysis]") {
	qsvt_tools::circuit::Circuit const identity;
	auto const layout = qsvt_tools::circuit::LogicalSubspaceLayout{
			.query_qubits = {0},
			.isometry = Eigen::Matrix2cd::Identity(),
	};
	auto const reference =
			TransformReference{DenseReferenceOperator{Eigen::Matrix2cd::Identity()}};

	auto dense = estimate_empirical_transform(
			identity, layout, layout, reference, TransformRoute::Standard,
			ErrorEstimationOptions{.enabled = true});
	REQUIRE(dense.has_value());
	CHECK_THAT(dense->observed_error, WithinAbs(0.0, 1e-15));
	CHECK(dense->method == EmpiricalMethod::DenseSpectralNorm);
	CHECK_FALSE(dense->certified_upper_bound);

	auto randomized = estimate_empirical_transform(
			identity, layout, layout, reference, TransformRoute::Standard,
			ErrorEstimationOptions{.enabled = true,
	                           .dense_dimension_limit = 1,
	                           .probes = 2,
	                           .power_iterations = 2,
	                           .seed = 17});
	REQUIRE(randomized.has_value());
	CHECK_THAT(randomized->observed_error, WithinAbs(0.0, 1e-15));
	CHECK(randomized->method == EmpiricalMethod::RandomizedPowerIteration);
	CHECK(randomized->seed == 17);
	CHECK_FALSE(randomized->certified_upper_bound);
}
