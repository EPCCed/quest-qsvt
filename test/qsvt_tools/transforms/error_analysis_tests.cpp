#include <backend/quest_diagnostics.hpp>
#include <error_analysis.hpp>
#include <qsvt.hpp>
#include <standard_qsvt.hpp>

#include <circuit/circuit.hpp>

#include "backend/quest/diagnostic_estimator.hpp"
#include "backend/quest/diagnostic_prepared_map.hpp"
#include "backend/quest/diagnostic_random.hpp"
#include "backend/quest/diagnostic_telemetry.hpp"
#include "standard_premise_classifier.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <cmath>
#include <concepts>
#include <expected>
#include <limits>
#include <optional>
#include <random>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace {

using qsvt_tools::GQSVTTransform;
using qsvt_tools::QSVTTransform;
using qsvt_tools::analysis::BlockEncodingGuarantee;
using qsvt_tools::analysis::EmpiricalTransformEvidence;
using qsvt_tools::analysis::ErrorBudget;
using qsvt_tools::analysis::ErrorEstimationOptions;
using qsvt_tools::analysis::GuaranteeError;
using qsvt_tools::analysis::TransformErrorReport;
using qsvt_tools::analysis::TransformReference;
using qsvt_tools::analysis::ValidationEvidence;
using qsvt_tools::backend::quest::QuESTExecutor;

using StandardEstimate = auto (*)(QSVTTransform const&, ErrorBudget)
		-> std::expected<TransformErrorReport, GuaranteeError>;
using GeneralizedEstimate = auto (*)(GQSVTTransform const&, ErrorBudget)
		-> std::expected<TransformErrorReport, GuaranteeError>;
using StandardDiagnostic = auto (*)(QSVTTransform const&,
                                    QuESTExecutor const&,
                                    TransformReference const&,
                                    ErrorEstimationOptions const&)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError>;
using GeneralizedDiagnostic = auto (*)(GQSVTTransform const&,
                                       QuESTExecutor const&,
                                       TransformReference const&,
                                       ErrorEstimationOptions const&)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError>;

static_assert(std::same_as<decltype(&qsvt_tools::analysis::estimate_standard),
                           StandardEstimate>);
static_assert(
		std::same_as<decltype(&qsvt_tools::analysis::estimate_generalized),
                 GeneralizedEstimate>);
static_assert(
		std::same_as<decltype(static_cast<StandardDiagnostic>(
										 &qsvt_tools::analysis::estimate_empirical_transform)),
                 StandardDiagnostic>);
static_assert(
		std::same_as<decltype(static_cast<GeneralizedDiagnostic>(
										 &qsvt_tools::analysis::estimate_empirical_transform)),
                 GeneralizedDiagnostic>);

template <class... Arguments>
concept EmpiricallyEstimable = requires(Arguments&&... arguments) {
	qsvt_tools::analysis::estimate_empirical_transform(
			std::forward<Arguments>(arguments)...);
};

static_assert(!EmpiricallyEstimable<qsvt_tools::circuit::UnitaryCircuit const&,
                                    TransformReference const&,
                                    ErrorEstimationOptions const&>);

auto exact_product_left() -> BlockEncodingGuarantee {
	return {
			.alpha = 2.0,
			.block_error = 1.0 / 8.0,
			.full_oracle_error = 1.0 / 64.0,
			.provenance = "A",
			.validation =
					{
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
							.observed_unitarity_defect = 7.0 / 64.0,
							.observed_isometry_defect = 5.0 / 128.0,
							.observed_oracle_hermiticity_defect = 3.0 / 256.0,
							.hermiticity_tolerance = 1.0 / 1024.0,
							.assumptions = {"A assumption"},
							.provenance = {"A evidence"},
					},
	};
}

auto exact_product_right() -> BlockEncodingGuarantee {
	auto result = exact_product_left();
	result.alpha = 3.0;
	result.block_error = 1.0 / 16.0;
	result.full_oracle_error = 3.0 / 128.0;
	result.provenance = "B";
	result.validation.reference_contractive = false;
	result.validation.observed_unitarity_defect = 9.0 / 64.0;
	result.validation.observed_isometry_defect = 7.0 / 128.0;
	result.validation.observed_oracle_hermiticity_defect = 5.0 / 256.0;
	result.validation.hermiticity_tolerance = 3.0 / 1024.0;
	result.validation.assumptions = {"B assumption"};
	result.validation.provenance = {"B evidence"};
	return result;
}

auto complete_standard_guarantee() -> BlockEncodingGuarantee {
	auto result = BlockEncodingGuarantee{
			.alpha = 8.0,
			.block_error = 1.0 / 32.0,
			.full_oracle_error = 1.0 / 128.0,
			.provenance = "independently validated source",
			.validation = {.normalization_semantics = true,
	                   .absolute_block_error_semantics = true},
	};
	result.validation.reference_contractive = true;
	result.validation.encoding_contractive = true;
	result.validation.projected_unitary_subspaces = true;
	result.validation.standard_route_and_extraction = true;
	result.validation.degree_matches_phase_sequence = true;
	result.validation.phase_response_linked = true;
	result.validation.polynomial_has_required_parity = true;
	result.validation.qsp_completion = true;
	result.validation.finite_certificate_data = true;
	result.validation.observed_unitarity_defect = 1.0 / 1024.0;
	result.validation.assumptions = {"source assumption"};
	result.validation.provenance = {"source evidence"};
	return result;
}

auto standard_transform(BlockEncodingGuarantee guarantee,
                        std::size_t degree = 3U) -> qsvt_tools::QSVTTransform {
	auto column = Eigen::MatrixXcd::Zero(2, 1).eval();
	column(0, 0) = 1.0;
	auto source = qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
			.U = Eigen::Matrix2cd::Identity(),
			.PiL = column,
			.PiR = column,
			.alpha = guarantee.alpha,
	};
	auto encoding =
			qsvt_tools::encoding::from_block_encoding(source, std::move(guarantee));
	REQUIRE(encoding.has_value());
	auto raw = std::vector<double>(degree + 1U);
	for (std::size_t index = 0; index < raw.size(); ++index) {
		raw[index] = 0.11 * static_cast<double>(index + 1U);
	}
	auto phases = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
	REQUIRE(phases.has_value());
	auto transform = qsvt_tools::create_qsvt_transform(*encoding, *phases);
	REQUIRE(transform.has_value());
	return std::move(*transform);
}

auto zero_standard_transform(std::size_t output_dimension,
                             std::size_t input_dimension)
		-> qsvt_tools::QSVTTransform {
	auto const offset = std::max(output_dimension, input_dimension);
	auto const ambient_dimension = std::bit_ceil(offset + input_dimension);
	auto unitary =
			Eigen::MatrixXcd::Identity(static_cast<Eigen::Index>(ambient_dimension),
	                               static_cast<Eigen::Index>(ambient_dimension))
					.eval();
	for (std::size_t column = 0; column < input_dimension; ++column) {
		auto const target = offset + column;
		unitary(static_cast<Eigen::Index>(column),
		        static_cast<Eigen::Index>(column)) = 0.0;
		unitary(static_cast<Eigen::Index>(target),
		        static_cast<Eigen::Index>(target)) = 0.0;
		unitary(static_cast<Eigen::Index>(target),
		        static_cast<Eigen::Index>(column)) = 1.0;
		unitary(static_cast<Eigen::Index>(column),
		        static_cast<Eigen::Index>(target)) = 1.0;
	}
	auto left =
			Eigen::MatrixXcd::Zero(static_cast<Eigen::Index>(ambient_dimension),
	                           static_cast<Eigen::Index>(output_dimension))
					.eval();
	left.topRows(static_cast<Eigen::Index>(output_dimension)).setIdentity();
	auto right =
			Eigen::MatrixXcd::Zero(static_cast<Eigen::Index>(ambient_dimension),
	                           static_cast<Eigen::Index>(input_dimension))
					.eval();
	right.topRows(static_cast<Eigen::Index>(input_dimension)).setIdentity();

	auto guarantee = complete_standard_guarantee();
	guarantee.alpha = 1.0;
	guarantee.block_error = 0.0;
	guarantee.full_oracle_error = 0.0;
	auto source = qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
			.U = std::move(unitary),
			.PiL = std::move(left),
			.PiR = std::move(right),
			.alpha = 1.0,
	};
	auto encoding =
			qsvt_tools::encoding::from_block_encoding(source, std::move(guarantee));
	REQUIRE(encoding.has_value());
	constexpr auto raw = std::array{0.11, -0.23};
	auto phases = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
	REQUIRE(phases.has_value());
	auto transform = qsvt_tools::create_qsvt_transform(*encoding, *phases);
	REQUIRE(transform.has_value());
	return std::move(*transform);
}

auto generalized_source(BlockEncodingGuarantee guarantee, bool hermitian)
		-> qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit {
	auto left = Eigen::MatrixXcd::Zero(2, 1).eval();
	left(0, 0) = 1.0;
	auto right = left;
	auto unitary = Eigen::Matrix2cd::Identity().eval();
	if (!hermitian) {
		right.setZero();
		right(1, 0) = 1.0;
		unitary << 0.0, 1.0, 1.0, 0.0;
	}
	auto source = qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
			.U = unitary,
			.PiL = left,
			.PiR = right,
			.alpha = guarantee.alpha,
	};
	auto encoding =
			qsvt_tools::encoding::from_block_encoding(source, std::move(guarantee));
	REQUIRE(encoding.has_value());
	return std::move(*encoding);
}

auto identity_controls(qsvt_tools::GQSVTParity parity, std::size_t degree = 1U)
		-> qsvt_tools::GQSVTControls {
	auto gates =
			degree == 0U
					? std::vector{(Eigen::Matrix2cd{} << 0.0, -1.0, 1.0, 0.0).finished()}
					: std::vector<Eigen::Matrix2cd>(degree + 1U,
	                                        Eigen::Matrix2cd::Identity());
	auto sequence = qsp_tools::solvers::GQSPControlSequence<double>{
			.gates = std::move(gates)};
	auto controls =
			parity == qsvt_tools::GQSVTParity::None
					? qsvt_tools::GQSVTControls::direct(std::move(sequence))
			: parity == qsvt_tools::GQSVTParity::Odd
					? qsvt_tools::GQSVTControls::reduced_odd(std::move(sequence))
					: qsvt_tools::GQSVTControls::reduced_even(std::move(sequence));
	REQUIRE(controls.has_value());
	return std::move(*controls);
}

auto generalized_transform(qsvt_tools::GQSVTStrategy route,
                           qsvt_tools::GQSVTParity parity,
                           std::size_t degree = 1U)
		-> qsvt_tools::GQSVTTransform {
	auto guarantee = complete_standard_guarantee();
	guarantee.alpha = 2.0;
	guarantee.block_error = 1.0 / 16.0;
	guarantee.full_oracle_error = 1.0 / 128.0;
	auto encoding =
			generalized_source(std::move(guarantee),
	                       route == qsvt_tools::GQSVTStrategy::DirectHermitian);
	auto controls =
			identity_controls(route == qsvt_tools::GQSVTStrategy::Multiplication
	                          ? parity
	                          : qsvt_tools::GQSVTParity::None,
	                      degree);
	auto request = parity == qsvt_tools::GQSVTParity::Odd
	                   ? qsvt_tools::GQSVTPostselection::Odd
	               : parity == qsvt_tools::GQSVTParity::Even
	                   ? qsvt_tools::GQSVTPostselection::Even
	                   : qsvt_tools::GQSVTPostselection::None;
	auto transform =
			qsvt_tools::create_gqsvt_transform(encoding, controls, request, route);
	REQUIRE(transform.has_value());
	return std::move(*transform);
}

auto exact_staged_multiplication_transform() -> qsvt_tools::GQSVTTransform {
	auto constexpr inverse_sqrt_two = 0.707106781186547524400844362104849;
	auto left = Eigen::MatrixXcd::Constant(2, 1, inverse_sqrt_two).eval();
	auto right = Eigen::MatrixXcd::Zero(2, 1).eval();
	right(0, 0) = inverse_sqrt_two;
	right(1, 0) = std::complex<double>{0.0, inverse_sqrt_two};
	auto source = qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
			.U = Eigen::Matrix2cd::Identity(),
			.PiL = std::move(left),
			.PiR = std::move(right),
			.alpha = 1.0,
	};
	auto encoding = qsvt_tools::encoding::from_block_encoding(source);
	REQUIRE(encoding.has_value());
	auto sequence = qsp_tools::solvers::GQSPControlSequence<double>{
			.gates = {Eigen::Matrix2cd::Identity(), Eigen::Matrix2cd::Identity()}};
	auto controls = qsvt_tools::GQSVTControls::reduced_odd(std::move(sequence));
	REQUIRE(controls.has_value());
	auto transform = qsvt_tools::create_gqsvt_transform(
			*encoding, *controls, qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Multiplication);
	REQUIRE(transform.has_value());
	return std::move(*transform);
}

}  // namespace

TEST_CASE("guarantee validation rejects each malformed numeric field",
          "[error-analysis][validation]") {
	auto const invalid_values =
			std::array{-1.0, std::numeric_limits<double>::infinity(),
	               std::numeric_limits<double>::quiet_NaN()};

	for (auto const value : invalid_values) {
		CAPTURE(value);
		auto block = BlockEncodingGuarantee{};
		block.block_error = value;
		CHECK(qsvt_tools::analysis::validate(block) ==
		      std::unexpected(GuaranteeError::InvalidError));

		auto eta = BlockEncodingGuarantee{};
		eta.full_oracle_error = value;
		CHECK(qsvt_tools::analysis::validate(eta) ==
		      std::unexpected(GuaranteeError::InvalidError));

		for (auto const field : std::views::iota(0, 4)) {
			auto observed = BlockEncodingGuarantee{};
			switch (field) {
				case 0:
					observed.validation.observed_unitarity_defect = value;
					break;
				case 1:
					observed.validation.observed_isometry_defect = value;
					break;
				case 2:
					observed.validation.observed_oracle_hermiticity_defect = value;
					break;
				case 3:
					observed.validation.hermiticity_tolerance = value;
					break;
				default:
					break;
			}
			CHECK(qsvt_tools::analysis::validate(observed) ==
			      std::unexpected(GuaranteeError::InvalidError));
		}
	}

	for (auto const alpha : {0.0, -1.0, std::numeric_limits<double>::infinity(),
	                         std::numeric_limits<double>::quiet_NaN()}) {
		auto guarantee = BlockEncodingGuarantee{.alpha = alpha};
		CHECK(qsvt_tools::analysis::validate(guarantee) ==
		      std::unexpected(GuaranteeError::InvalidNormalization));
	}
	CHECK(qsvt_tools::analysis::validate(BlockEncodingGuarantee{}).has_value());
}

TEST_CASE("budgets validate every entry and reject an overflowing total",
          "[error-analysis][validation]") {
	for (auto const field : std::views::iota(0, 4)) {
		auto budget = ErrorBudget{};
		auto const invalid =
				field % 2 == 0 ? -1.0 : std::numeric_limits<double>::infinity();
		switch (field) {
			case 0:
				budget.polynomial_approximation = invalid;
				break;
			case 1:
				budget.phase_synthesis = invalid;
				break;
			case 2:
				budget.encoding = invalid;
				break;
			case 3:
				budget.execution = invalid;
				break;
			default:
				break;
		}
		CHECK(qsvt_tools::analysis::validate(budget) ==
		      std::unexpected(GuaranteeError::InvalidBudget));
	}

	auto const maximum = std::numeric_limits<double>::max();
	auto const overflow = ErrorBudget{.polynomial_approximation = 0.75 * maximum,
	                                  .phase_synthesis = 0.75 * maximum};
	CHECK(overflow.total() ==
	      std::unexpected(GuaranteeError::ArithmeticOverflow));
	CHECK(ErrorBudget{.polynomial_approximation = 1.0 / 8.0,
	                  .phase_synthesis = 1.0 / 16.0,
	                  .encoding = 1.0 / 32.0,
	                  .execution = 1.0 / 32.0}
	          .total() == 0.25);
}

TEST_CASE(
		"product guarantees use exact block arithmetic and conjunctive evidence",
		"[error-analysis][propagation]") {
	auto product = qsvt_tools::analysis::product(exact_product_left(),
	                                             exact_product_right());
	REQUIRE(product.has_value());
	CHECK(product->alpha == 6.0);
	CHECK(product->block_error == 0.5);
	CHECK(product->full_oracle_error == 5.0 / 128.0);
	CHECK(product->provenance == "product(A,B)");
	CHECK_FALSE(product->validation.reference_contractive);
	CHECK(product->validation.encoding_contractive);
	CHECK_FALSE(product->validation.observed_unitarity_defect.has_value());
	CHECK_FALSE(product->validation.observed_isometry_defect.has_value());
	CHECK_FALSE(
			product->validation.observed_oracle_hermiticity_defect.has_value());
	CHECK_FALSE(product->validation.hermiticity_tolerance.has_value());
	CHECK(product->validation.assumptions ==
	      std::vector<std::string>{"A assumption", "B assumption"});
	CHECK(product->validation.provenance ==
	      std::vector<std::string>{"A evidence", "B evidence"});

	auto self_product =
			qsvt_tools::analysis::product(exact_product_left(), exact_product_left());
	REQUIRE(self_product.has_value());
	CHECK(self_product->validation.observed_unitarity_defect == 7.0 / 64.0);
	CHECK(self_product->validation.observed_isometry_defect == 5.0 / 128.0);
	CHECK(self_product->validation.observed_oracle_hermiticity_defect ==
	      3.0 / 256.0);
	CHECK(self_product->validation.hermiticity_tolerance == 1.0 / 1024.0);

	auto missing = exact_product_right();
	missing.full_oracle_error.reset();
	REQUIRE(qsvt_tools::analysis::product(exact_product_left(), missing));
	CHECK_FALSE(qsvt_tools::analysis::product(exact_product_left(), missing)
	                ->full_oracle_error.has_value());
	auto zero_left = exact_product_left();
	auto zero_right = exact_product_right();
	zero_left.full_oracle_error = 0.0;
	zero_right.full_oracle_error = 0.0;
	CHECK(
			qsvt_tools::analysis::product(zero_left, zero_right)->full_oracle_error ==
			0.0);
}

TEST_CASE(
		"product and hermitianization reject finite-input arithmetic overflow",
		"[error-analysis][propagation][validation]") {
	auto left =
			BlockEncodingGuarantee{.alpha = std::numeric_limits<double>::max()};
	auto right = BlockEncodingGuarantee{.alpha = 2.0};
	CHECK(qsvt_tools::analysis::product(left, right) ==
	      std::unexpected(GuaranteeError::ArithmeticOverflow));

	left = {.alpha = std::numeric_limits<double>::max() / 4.0,
	        .block_error = 0.0};
	right = {.alpha = 1.0, .block_error = 8.0};
	CHECK(qsvt_tools::analysis::product(left, right) ==
	      std::unexpected(GuaranteeError::ArithmeticOverflow));

	left = {.alpha = 1.0,
	        .block_error = 0.75 * std::numeric_limits<double>::max()};
	right = left;
	CHECK(qsvt_tools::analysis::product(left, right) ==
	      std::unexpected(GuaranteeError::ArithmeticOverflow));
}

TEST_CASE("product guarantees require a representable positive normalization",
          "[error-analysis][propagation][range]") {
	SECTION("a positive product that rounds to zero is rejected") {
		for (auto const factors :
		     {std::array{1e-200, 1e-200},
		      std::array{std::numeric_limits<double>::denorm_min(), 0.5}}) {
			CAPTURE(factors[0], factors[1]);
			auto const result = qsvt_tools::analysis::product(
					BlockEncodingGuarantee{.alpha = factors[0]},
					BlockEncodingGuarantee{.alpha = factors[1]});
			CHECK(result == std::unexpected(GuaranteeError::ArithmeticOverflow));
		}
	}

	SECTION("representable boundaries preserve exact zero errors") {
		for (auto const alpha : {std::numeric_limits<double>::denorm_min(),
		                         std::numeric_limits<double>::min(),
		                         std::numeric_limits<double>::max()}) {
			CAPTURE(alpha);
			auto const result = qsvt_tools::analysis::product(
					BlockEncodingGuarantee{.alpha = alpha}, BlockEncodingGuarantee{});
			REQUIRE(result.has_value());
			CHECK(result->alpha == alpha);
			CHECK(result->block_error == 0.0);
			CHECK(qsvt_tools::analysis::validate(*result).has_value());
		}
	}
}

TEST_CASE(
		"hermitianization preserves every source field except derivation "
		"provenance",
		"[error-analysis][propagation]") {
	auto source = BlockEncodingGuarantee{
			.alpha = 8.0,
			.block_error = 3.0 / 32.0,
			.full_oracle_error = 5.0 / 256.0,
			.provenance = "source",
			.validation =
					{
							.finite_matrices = true,
							.power_of_two_dimensions = false,
							.unitary_controls = true,
							.controls_disjoint = false,
							.normalized_isometries = true,
							.route_contract = false,
							.postselection_layout = true,
							.polynomial_has_required_parity = false,
							.qsvt_bounded = true,
							.reference_contractive = false,
							.encoding_contractive = true,
							.observed_unitarity_defect = 1.0 / 512.0,
							.observed_isometry_defect = 3.0 / 1024.0,
							.observed_oracle_hermiticity_defect = 7.0 / 2048.0,
							.hermiticity_tolerance = 1.0 / 4096.0,
							.assumptions = {"first", "second"},
							.provenance = {"evidence one", "evidence two"},
					},
	};
	auto result = qsvt_tools::analysis::hermitianize(source);
	REQUIRE(result.has_value());
	CHECK(result->alpha == 8.0);
	CHECK(result->block_error == 3.0 / 32.0);
	CHECK(result->full_oracle_error == 5.0 / 256.0);
	CHECK(result->provenance == "hermitianization(source)");
	CHECK(result->validation.finite_matrices ==
	      source.validation.finite_matrices);
	CHECK(result->validation.power_of_two_dimensions ==
	      source.validation.power_of_two_dimensions);
	CHECK(result->validation.unitary_controls ==
	      source.validation.unitary_controls);
	CHECK(result->validation.controls_disjoint ==
	      source.validation.controls_disjoint);
	CHECK(result->validation.normalized_isometries ==
	      source.validation.normalized_isometries);
	CHECK(result->validation.route_contract == source.validation.route_contract);
	CHECK(result->validation.postselection_layout ==
	      source.validation.postselection_layout);
	CHECK(result->validation.polynomial_has_required_parity ==
	      source.validation.polynomial_has_required_parity);
	CHECK(result->validation.qsvt_bounded == source.validation.qsvt_bounded);
	CHECK(result->validation.reference_contractive ==
	      source.validation.reference_contractive);
	CHECK(result->validation.encoding_contractive ==
	      source.validation.encoding_contractive);
	CHECK(result->validation.observed_unitarity_defect ==
	      source.validation.observed_unitarity_defect);
	CHECK(result->validation.observed_isometry_defect ==
	      source.validation.observed_isometry_defect);
	CHECK(result->validation.observed_oracle_hermiticity_defect ==
	      source.validation.observed_oracle_hermiticity_defect);
	CHECK(result->validation.hermiticity_tolerance ==
	      source.validation.hermiticity_tolerance);
	CHECK(result->validation.assumptions == source.validation.assumptions);
	CHECK(result->validation.provenance == source.validation.provenance);
}

TEST_CASE(
		"standard estimates preserve admitted evidence and use exact theorem "
		"arithmetic",
		"[error-analysis][standard]") {
	auto transform = standard_transform(complete_standard_guarantee());
	CHECK(transform.source_guarantee().block_error == 1.0 / 32.0);
	CHECK(transform.source_guarantee().full_oracle_error == 1.0 / 128.0);
	CHECK(transform.source_guarantee().validation.observed_unitarity_defect ==
	      1.0 / 1024.0);
	REQUIRE_FALSE(transform.source_guarantee().validation.assumptions.empty());
	CHECK(transform.source_guarantee().validation.assumptions.front() ==
	      "source assumption");

	auto report = qsvt_tools::analysis::estimate_standard(
			transform, {.polynomial_approximation = 1.0 / 64.0,
	                .phase_synthesis = 1.0 / 128.0,
	                .encoding = 1.0 / 256.0,
	                .execution = 3.0 / 256.0});
	REQUIRE(report.has_value());
	CHECK(report->status == qsvt_tools::analysis::CertificationStatus::Certified);
	CHECK(report->route == qsvt_tools::analysis::TransformRoute::Standard);
	CHECK(report->query_count == 3U);
	CHECK(report->qsvt_robustness_bound == 3.0 / 4.0);
	CHECK(report->oracle_query_telescoping_bound == 3.0 / 128.0);
	CHECK(report->budget.encoding == 199.0 / 256.0);
	CHECK(report->budget.total() == 13.0 / 16.0);
	CHECK(report->missing_premises.empty());
}

TEST_CASE("standard robustness retains representable extreme-scale bounds",
          "[error-analysis][standard][range]") {
	auto guarantee = complete_standard_guarantee();
	guarantee.full_oracle_error = 0.0;

	SECTION("a tiny ratio still has a representable square-root bound") {
		guarantee.alpha = 1e300;
		guarantee.block_error = 1e-100;
		auto const report = qsvt_tools::analysis::estimate_standard(
				standard_transform(guarantee));
		REQUIRE(report.has_value());
		REQUIRE(report->qsvt_robustness_bound.has_value());
		// Degree three gives 12 * 10^-200 without forming 10^-400.
		CHECK(std::abs(*report->qsvt_robustness_bound / 1.2e-199 - 1.0) < 1e-14);
		CHECK(report->budget.encoding == *report->qsvt_robustness_bound);
	}

	SECTION("exact binary-scale references cover both ends of the range") {
		struct Fixture final {
			double alpha;
			double block_error;
			double expected;
		};
		// sqrt(2^-2080) * 12 = 1.5 * 2^-1037 (subnormal), while
		// sqrt(2^2040) * 12 = 1.5 * 2^1023 (near the finite upper limit).
		for (auto const fixture :
		     {Fixture{0x1p+1020, 0x1p-1060, 0x1.8p-1037},
		      Fixture{0x1p-1020, 0x1p+1020, 0x1.8p+1023}}) {
			CAPTURE(fixture.alpha, fixture.block_error, fixture.expected);
			guarantee.alpha = fixture.alpha;
			guarantee.block_error = fixture.block_error;
			auto const report = qsvt_tools::analysis::estimate_standard(
					standard_transform(guarantee));
			REQUIRE(report.has_value());
			CHECK(report->qsvt_robustness_bound == fixture.expected);
			CHECK(report->budget.encoding == fixture.expected);
		}
	}

	SECTION("an unrepresentable final bound still fails") {
		guarantee.alpha = 0x1p-1020;
		guarantee.block_error = 0x1p+1022;
		CHECK(qsvt_tools::analysis::estimate_standard(standard_transform(guarantee)) ==
		      std::unexpected(GuaranteeError::ArithmeticOverflow));
	}

	SECTION("zero degree remains exact even when the ratio would overflow") {
		guarantee.alpha = std::numeric_limits<double>::denorm_min();
		guarantee.block_error = std::numeric_limits<double>::max();
		auto const report = qsvt_tools::analysis::estimate_standard(
				standard_transform(guarantee, 0U));
		REQUIRE(report.has_value());
		CHECK(report->qsvt_robustness_bound == 0.0);
		CHECK(report->budget.encoding == 0.0);
	}

	SECTION("exact zero error stays zero at either normalization boundary") {
		guarantee.block_error = 0.0;
		for (auto const alpha : {std::numeric_limits<double>::denorm_min(),
		                         std::numeric_limits<double>::max()}) {
			CAPTURE(alpha);
			guarantee.alpha = alpha;
			auto const report = qsvt_tools::analysis::estimate_standard(
					standard_transform(guarantee));
			REQUIRE(report.has_value());
			CHECK(report->qsvt_robustness_bound == 0.0);
			CHECK(report->budget.encoding == 0.0);
		}
	}
}

TEST_CASE("standard robustness rounds the smallest positive bound outward",
          "[error-analysis][standard][range][outward]") {
	auto guarantee = complete_standard_guarantee();
	guarantee.alpha = std::numeric_limits<double>::max();
	guarantee.block_error = std::numeric_limits<double>::denorm_min();
	guarantee.full_oracle_error = 0.0;
	auto const report = qsvt_tools::analysis::estimate_standard(
			standard_transform(guarantee));
	REQUIRE(report.has_value());
	REQUIRE(report->qsvt_robustness_bound.has_value());

	// DBL_MAX = 2^1024 * (1 - 2^-53), so the degree-three bound is
	// (12 * 2^-1049) / sqrt(1 - 2^-53), strictly above 12 * 2^-1049.
	// Its excess is less than one subnormal step: the next double is the
	// smallest representable upper bound, independently of the evaluation path.
	constexpr auto smallest_upper_bound = 0x0.0000018000001p-1022;
	CHECK(*report->qsvt_robustness_bound >= smallest_upper_bound);
	CHECK(report->budget.encoding == *report->qsvt_robustness_bound);
}

TEST_CASE("standard robustness accepts the largest finite upper bound",
          "[error-analysis][standard][range][outward]") {
	auto guarantee = complete_standard_guarantee();
	guarantee.alpha = 0x1p-1074;
	guarantee.block_error = 0x1.c71c71c71c71ap+966;
	guarantee.full_oracle_error = 0.0;
	auto const report = qsvt_tools::analysis::estimate_standard(
			standard_transform(guarantee));
	REQUIRE(report.has_value());

	// In units of 2^971, the exact degree-three bound is sqrt(T), where
	// N = 0x1c71c71c71c71a and T = 9*N*2^50. Exact integer comparisons give
	// T - (2^53 - 2)^2 = 11258999068426236 > 0 and
	// (2^53 - 1)^2 - T = 6755399441055745 > 0.
	// Thus DBL_MAX is the smallest representable upper bound; an intermediate
	// outward rounding to infinity must not discard this finite result.
	CHECK(report->qsvt_robustness_bound == std::numeric_limits<double>::max());
	CHECK(report->budget.encoding == std::numeric_limits<double>::max());
}

TEST_CASE("standard robustness rejects the adjacent unrepresentable upper bound",
          "[error-analysis][standard][range][outward]") {
	auto guarantee = complete_standard_guarantee();
	guarantee.alpha = 0x1p-1074;
	guarantee.block_error = std::nextafter(
			0x1.c71c71c71c71ap+966, std::numeric_limits<double>::infinity());
	guarantee.full_oracle_error = 0.0;

	// Raising the preceding fixture's significand from N to N+1 gives
	// 9*(N+1)*2^50 - (2^53 - 1)^2 = 3377699720527871 > 0.
	// Its exact robustness exceeds DBL_MAX, so saturation would be unsound.
	CHECK(qsvt_tools::analysis::estimate_standard(standard_transform(guarantee)) ==
	      std::unexpected(GuaranteeError::ArithmeticOverflow));
}

TEST_CASE("standard estimates enumerate every missing theorem premise",
          "[error-analysis][standard]") {
	using Premise = qsvt_tools::analysis::StandardPremise;
	struct Fixture final {
		Premise premise;
		bool ValidationEvidence::* field;
	};
	constexpr auto fixtures = std::array{
			Fixture{Premise::NormalizationSemantics,
	            &ValidationEvidence::normalization_semantics},
			Fixture{Premise::AbsoluteBlockErrorSemantics,
	            &ValidationEvidence::absolute_block_error_semantics},
			Fixture{Premise::ReferenceContractive,
	            &ValidationEvidence::reference_contractive},
			Fixture{Premise::EncodingContractive,
	            &ValidationEvidence::encoding_contractive},
			Fixture{Premise::ProjectedUnitarySubspaces,
	            &ValidationEvidence::projected_unitary_subspaces},
			Fixture{Premise::StandardRouteAndExtraction,
	            &ValidationEvidence::standard_route_and_extraction},
			Fixture{Premise::DegreeMatchesPhaseSequence,
	            &ValidationEvidence::degree_matches_phase_sequence},
			Fixture{Premise::PhaseResponseLinked,
	            &ValidationEvidence::phase_response_linked},
			Fixture{Premise::RequiredParity,
	            &ValidationEvidence::polynomial_has_required_parity},
			Fixture{Premise::QSPCompletion, &ValidationEvidence::qsp_completion},
			Fixture{Premise::FiniteCertificateData,
	            &ValidationEvidence::finite_certificate_data},
	};

	for (auto const fixture : fixtures) {
		auto evidence = complete_standard_guarantee().validation;
		evidence.*(fixture.field) = false;
		CAPTURE(static_cast<int>(fixture.premise));
		CHECK(qsvt_tools::analysis::detail::missing_standard_premises(evidence) ==
		      std::vector{fixture.premise});
	}

	auto all_missing = complete_standard_guarantee().validation;
	for (auto const fixture : fixtures) {
		all_missing.*(fixture.field) = false;
	}
	CHECK(qsvt_tools::analysis::detail::missing_standard_premises(all_missing) ==
	      std::vector{Premise::NormalizationSemantics,
	                  Premise::AbsoluteBlockErrorSemantics,
	                  Premise::ReferenceContractive, Premise::EncodingContractive,
	                  Premise::ProjectedUnitarySubspaces,
	                  Premise::StandardRouteAndExtraction,
	                  Premise::DegreeMatchesPhaseSequence,
	                  Premise::PhaseResponseLinked, Premise::RequiredParity,
	                  Premise::QSPCompletion, Premise::FiniteCertificateData});

	// The three source-level premises remain independently mutable through the
	// public admitted-transform path; construction-derived premises are covered
	// through the source-private classifier above.
	auto incomplete = complete_standard_guarantee();
	incomplete.validation.normalization_semantics = false;
	incomplete.validation.absolute_block_error_semantics = false;
	incomplete.validation.reference_contractive = false;
	auto report = qsvt_tools::analysis::estimate_standard(
			standard_transform(std::move(incomplete)));
	REQUIRE(report.has_value());
	CHECK(report->status ==
	      qsvt_tools::analysis::CertificationStatus::Uncertified);
	CHECK_FALSE(report->qsvt_robustness_bound.has_value());
	CHECK(report->missing_premises ==
	      std::vector{Premise::NormalizationSemantics,
	                  Premise::AbsoluteBlockErrorSemantics,
	                  Premise::ReferenceContractive});
}

TEST_CASE("SVD polynomial references retain even nullspace semantics",
          "[error-analysis][reference]") {
	auto source = Eigen::MatrixXcd::Zero(1, 2).eval();
	source(0, 0) = 0.6;
	auto even = qsvt_tools::analysis::reference_operator(
			qsvt_tools::analysis::SVDPolynomialReference{
					.normalized_source = source,
					.polynomial =
							[](double value) {
								return std::complex<double>{0.25 + 0.5 * value * value};
							},
					.parity = qsvt_tools::GQSVTParity::Even});
	REQUIRE(even.has_value());
	REQUIRE(even->rows() == 2);
	REQUIRE(even->cols() == 2);
	CHECK(std::abs((*even)(0, 0) - 0.43) < 1e-13);
	CHECK(std::abs((*even)(1, 1) - 0.25) < 1e-13);
	CHECK(std::abs((*even)(0, 1)) < 1e-13);

	auto odd = qsvt_tools::analysis::reference_operator(
			qsvt_tools::analysis::SVDPolynomialReference{
					.normalized_source = source,
					.polynomial =
							[](double value) { return std::complex<double>{0.5 * value}; },
					.parity = qsvt_tools::GQSVTParity::Odd});
	REQUIRE(odd.has_value());
	REQUIRE(odd->rows() == 1);
	REQUIRE(odd->cols() == 2);
	CHECK(std::abs((*odd)(0, 0) - 0.3) < 1e-13);
	CHECK(std::abs((*odd)(0, 1)) < 1e-13);
}

TEST_CASE("reference builders reject malformed inputs",
          "[error-analysis][reference][validation]") {
	auto nonfinite = Eigen::MatrixXcd::Ones(1, 1).eval();
	nonfinite(0, 0) = std::numeric_limits<double>::infinity();
	CHECK(qsvt_tools::analysis::reference_operator(
						qsvt_tools::analysis::DenseReferenceOperator{nonfinite}) ==
	      std::unexpected(GuaranteeError::InvalidReference));
	CHECK(qsvt_tools::analysis::reference_operator(
						qsvt_tools::analysis::SVDPolynomialReference{
								.normalized_source = Eigen::MatrixXcd::Ones(1, 1),
								.polynomial = {},
								.parity = qsvt_tools::GQSVTParity::Odd}) ==
	      std::unexpected(GuaranteeError::InvalidReference));
	CHECK(qsvt_tools::analysis::reference_operator(
						qsvt_tools::analysis::SVDPolynomialReference{
								.normalized_source = Eigen::MatrixXcd::Ones(1, 1),
								.polynomial = [](double) { return 1.0; },
								.parity = qsvt_tools::GQSVTParity::None}) ==
	      std::unexpected(GuaranteeError::UnsupportedReference));
}

TEST_CASE("generalized reports use semantic route query counts",
          "[error-analysis][generalized]") {
	struct Expected final {
		qsvt_tools::GQSVTStrategy strategy;
		qsvt_tools::GQSVTParity parity;
		std::size_t degree;
		qsvt_tools::analysis::TransformRoute route;
		std::size_t queries;
	};
	for (auto const fixture : std::array{
					 Expected{qsvt_tools::GQSVTStrategy::DirectHermitian,
	                  qsvt_tools::GQSVTParity::None, 0U,
	                  qsvt_tools::analysis::TransformRoute::DirectHermitian, 0U},
					 Expected{qsvt_tools::GQSVTStrategy::DirectHermitian,
	                  qsvt_tools::GQSVTParity::None, 3U,
	                  qsvt_tools::analysis::TransformRoute::DirectHermitian, 3U},
					 Expected{qsvt_tools::GQSVTStrategy::Hermitianized,
	                  qsvt_tools::GQSVTParity::Odd, 0U,
	                  qsvt_tools::analysis::TransformRoute::Hermitianized, 0U},
					 Expected{qsvt_tools::GQSVTStrategy::Hermitianized,
	                  qsvt_tools::GQSVTParity::Odd, 3U,
	                  qsvt_tools::analysis::TransformRoute::Hermitianized, 3U},
					 Expected{qsvt_tools::GQSVTStrategy::Multiplication,
	                  qsvt_tools::GQSVTParity::Even, 0U,
	                  qsvt_tools::analysis::TransformRoute::Multiplication, 0U},
					 Expected{qsvt_tools::GQSVTStrategy::Multiplication,
	                  qsvt_tools::GQSVTParity::Odd, 0U,
	                  qsvt_tools::analysis::TransformRoute::Multiplication, 1U},
					 Expected{qsvt_tools::GQSVTStrategy::Multiplication,
	                  qsvt_tools::GQSVTParity::Even, 3U,
	                  qsvt_tools::analysis::TransformRoute::Multiplication, 6U},
					 Expected{qsvt_tools::GQSVTStrategy::Multiplication,
	                  qsvt_tools::GQSVTParity::Odd, 3U,
	                  qsvt_tools::analysis::TransformRoute::Multiplication,
	                  7U}}) {
		auto transform =
				generalized_transform(fixture.strategy, fixture.parity, fixture.degree);
		auto report = qsvt_tools::analysis::estimate_generalized(transform);
		REQUIRE(report.has_value());
		CAPTURE(static_cast<int>(fixture.strategy),
		        static_cast<int>(fixture.parity), fixture.degree);
		CHECK(report->route == fixture.route);
		CHECK(report->parity == fixture.parity);
		CHECK(report->status ==
		      qsvt_tools::analysis::CertificationStatus::Uncertified);
		CHECK(report->query_count == fixture.queries);
		CHECK(report->oracle_query_telescoping_bound ==
		      static_cast<double>(fixture.queries) / 128.0);
		if (fixture.strategy == qsvt_tools::GQSVTStrategy::Hermitianized) {
			auto const expected = qsvt_tools::SourceQueryCounts{
					.forward = fixture.degree, .adjoint = fixture.degree};
			CHECK(transform.source_queries() == expected);
		}
		CHECK_FALSE(report->qsvt_robustness_bound.has_value());
		CHECK(report->intermediate_encoding.has_value() ==
		      (fixture.route ==
		       qsvt_tools::analysis::TransformRoute::Multiplication));
	}
}

TEST_CASE("standard reports use exact degree query counts at zero and three",
          "[error-analysis][standard][queries]") {
	for (auto const degree : {std::size_t{0U}, std::size_t{3U}}) {
		auto report = qsvt_tools::analysis::estimate_standard(
				standard_transform(complete_standard_guarantee(), degree));
		REQUIRE(report.has_value());
		CAPTURE(degree);
		CHECK(report->query_count == degree);
		CHECK(report->oracle_query_telescoping_bound ==
		      static_cast<double>(degree) / 128.0);
	}
}

TEST_CASE("empirical diagnostics are opt-in and validate reference contracts",
          "[error-analysis][diagnostics]") {
	auto transform = standard_transform(complete_standard_guarantee());
	auto const dense =
			TransformReference{qsvt_tools::analysis::DenseReferenceOperator{
					Eigen::MatrixXcd::Zero(1, 1)}};
	CHECK(qsvt_tools::analysis::estimate_empirical_transform(
						transform, QuESTExecutor{}, dense, {}) ==
	      std::unexpected(GuaranteeError::DiagnosticsDisabled));
	CHECK(qsvt_tools::analysis::estimate_empirical_transform(
						transform, QuESTExecutor{}, dense,
						ErrorEstimationOptions{.enabled = true,
	                                 .dense_dimension_limit = 65}) ==
	      std::unexpected(GuaranteeError::InvalidOptions));
	CHECK(qsvt_tools::analysis::estimate_empirical_transform(
						transform, QuESTExecutor{},
						TransformReference{qsvt_tools::analysis::DenseReferenceOperator{
								Eigen::MatrixXcd::Zero(2, 1)}},
						ErrorEstimationOptions{.enabled = true}) ==
	      std::unexpected(GuaranteeError::DimensionMismatch));
	CHECK(qsvt_tools::analysis::estimate_empirical_transform(
						transform, QuESTExecutor{},
						TransformReference{qsvt_tools::analysis::SVDPolynomialReference{
								.normalized_source = Eigen::MatrixXcd::Zero(1, 1),
								.polynomial =
										[](double value) {
											return std::complex<double>{value * value};
										},
								.parity = qsvt_tools::GQSVTParity::Even}},
						ErrorEstimationOptions{.enabled = true}) ==
	      std::unexpected(GuaranteeError::UnsupportedReference));
}

TEST_CASE("dense and randomized diagnostics report reproducible observations",
          "[error-analysis][diagnostics]") {
	auto transform = standard_transform(complete_standard_guarantee());
	auto const reference =
			TransformReference{qsvt_tools::analysis::DenseReferenceOperator{
					Eigen::MatrixXcd::Zero(1, 1)}};
	auto dense = qsvt_tools::analysis::estimate_empirical_transform(
			transform, QuESTExecutor{}, reference,
			ErrorEstimationOptions{.enabled = true});
	REQUIRE(dense.has_value());
	CHECK(dense->method ==
	      qsvt_tools::analysis::EmpiricalMethod::DenseSpectralNorm);
	CHECK(dense->route == qsvt_tools::analysis::TransformRoute::Standard);
	CHECK_FALSE(dense->certified_upper_bound);
	CHECK(std::isfinite(dense->observed_error));

	auto const options = ErrorEstimationOptions{
			.enabled = true,
			.dense_dimension_limit = 0,
			.probes = 5,
			.power_iterations = 2,
			.seed = 0x1234U,
	};
	auto first = qsvt_tools::analysis::estimate_empirical_transform(
			transform, QuESTExecutor{}, reference, options);
	auto second = qsvt_tools::analysis::estimate_empirical_transform(
			transform, QuESTExecutor{}, reference, options);
	REQUIRE(first.has_value());
	REQUIRE(second.has_value());
	CHECK(*first == *second);
	CHECK(first->method ==
	      qsvt_tools::analysis::EmpiricalMethod::RandomizedPowerIteration);
	CHECK(first->seed == 0x1234U);
	CHECK(first->probes == 5U);
	CHECK(first->iterations == 2U);
	CHECK_FALSE(first->certified_upper_bound);
}

TEST_CASE("dense diagnostics distinguish spectral and Frobenius norms",
          "[error-analysis][diagnostics][independent]") {
	auto transform = zero_standard_transform(2U, 2U);
	auto error = Eigen::Matrix2cd::Zero().eval();
	error(0, 0) = 3.0 / 5.0;
	error(1, 1) = 4.0 / 5.0;
	auto evidence = qsvt_tools::analysis::estimate_empirical_transform(
			transform, QuESTExecutor{},
			TransformReference{qsvt_tools::analysis::DenseReferenceOperator{-error}},
			ErrorEstimationOptions{.enabled = true});
	REQUIRE(evidence.has_value());
	CHECK(evidence->method ==
	      qsvt_tools::analysis::EmpiricalMethod::DenseSpectralNorm);
	CHECK(std::abs(evidence->observed_error - 4.0 / 5.0) < 2e-12);
	CHECK(std::abs(error.norm() - 1.0) < 2e-12);
}

TEST_CASE("complex Rademacher sampling has a portable seed contract",
          "[error-analysis][diagnostics][random][independent]") {
	auto engine = std::mt19937_64{0x51535654U};
	constexpr auto expected = std::array{
			std::pair{1, 1},   std::pair{-1, -1}, std::pair{-1, 1}, std::pair{1, -1},
			std::pair{-1, -1}, std::pair{-1, -1}, std::pair{-1, 1}, std::pair{-1, -1},
	};
	for (auto const& [real, imaginary] : expected) {
		auto const sampled =
				qsvt_tools::analysis::detail::complex_rademacher(engine);
		CHECK((sampled.real() > 0.0 ? 1 : -1) == real);
		CHECK((sampled.imag() > 0.0 ? 1 : -1) == imaginary);
	}

	auto transform = zero_standard_transform(1U, 2U);
	auto error = Eigen::MatrixXcd::Zero(1, 2).eval();
	error << 3.0 / (4.0 * std::sqrt(5.0)), 6.0 / (4.0 * std::sqrt(5.0));
	for (auto const [seed, expected_error] : std::array{
					 std::pair{std::uint64_t{0x51535654U}, 3.0 / (4.0 * std::sqrt(10.0))},
					 std::pair{std::uint64_t{1U}, 3.0 / (4.0 * std::sqrt(2.0))}}) {
		auto evidence = qsvt_tools::analysis::estimate_empirical_transform(
				transform, QuESTExecutor{},
				TransformReference{
						qsvt_tools::analysis::DenseReferenceOperator{-error}},
				ErrorEstimationOptions{
						.enabled = true,
						.dense_dimension_limit = 0,
						.probes = 1,
						.power_iterations = 1,
						.seed = seed,
				});
		REQUIRE(evidence.has_value());
		CAPTURE(seed);
		CHECK(std::abs(evidence->observed_error - expected_error) < 2e-12);
	}
}

TEST_CASE("rectangular randomized power iteration reaches a rank-one norm",
          "[error-analysis][diagnostics][random][independent]") {
	auto error = Eigen::MatrixXcd::Zero(66, 65).eval();
	error(0, 1) = 3.0 / 4.0;
	auto evidence =
			qsvt_tools::analysis::detail::estimate_randomized_operator_error(
					qsvt_tools::analysis::detail::OperatorErrorAction{
							.input_dimension = 65,
							.output_dimension = 66,
							.forward = [&error](Eigen::VectorXcd const& input)
									-> std::expected<Eigen::VectorXcd, GuaranteeError> {
								return (error * input).eval();
							},
							.adjoint = [&error](Eigen::VectorXcd const& input)
									-> std::expected<Eigen::VectorXcd, GuaranteeError> {
								return (error.adjoint() * input).eval();
							},
					},
					ErrorEstimationOptions{
							.enabled = true,
							.probes = 1,
							.power_iterations = 2,
							.seed = 0x51535654U,
					},
					qsvt_tools::analysis::TransformRoute::Standard);
	REQUIRE(evidence.has_value());
	CHECK(evidence->method ==
	      qsvt_tools::analysis::EmpiricalMethod::RandomizedPowerIteration);
	CHECK(std::abs(evidence->observed_error - 3.0 / 4.0) < 2e-12);
}

TEST_CASE(
		"odd multiplication diagnostics execute and reverse the complete stage "
		"pipeline",
		"[error-analysis][diagnostics][staged]") {
	auto transform = generalized_transform(
			qsvt_tools::GQSVTStrategy::Multiplication, qsvt_tools::GQSVTParity::Odd);
	REQUIRE(transform.postselection().continuation().has_value());
	auto const reference =
			TransformReference{qsvt_tools::analysis::DenseReferenceOperator{
					Eigen::MatrixXcd::Zero(1, 1)}};
	auto exact = qsvt_tools::analysis::estimate_empirical_transform(
			transform, QuESTExecutor{}, reference,
			ErrorEstimationOptions{.enabled = true});
	REQUIRE(exact.has_value());
	CHECK(exact->route == qsvt_tools::analysis::TransformRoute::Multiplication);
	CHECK(exact->method ==
	      qsvt_tools::analysis::EmpiricalMethod::DenseSpectralNorm);

	auto randomized = qsvt_tools::analysis::estimate_empirical_transform(
			transform, QuESTExecutor{}, reference,
			ErrorEstimationOptions{.enabled = true,
	                           .dense_dimension_limit = 0,
	                           .probes = 3,
	                           .power_iterations = 2,
	                           .seed = 99});
	REQUIRE(randomized.has_value());
	CHECK(randomized->method ==
	      qsvt_tools::analysis::EmpiricalMethod::RandomizedPowerIteration);
	CHECK(randomized->observed_error == exact->observed_error);
	CHECK_FALSE(randomized->certified_upper_bound);

	CHECK(qsvt_tools::analysis::estimate_empirical_transform(
						transform, QuESTExecutor{}, reference,
						ErrorEstimationOptions{.enabled = true,
	                                 .dense_dimension_limit = 0,
	                                 .probes = 0,
	                                 .power_iterations = 2}) ==
	      std::unexpected(GuaranteeError::InvalidOptions));
}

TEST_CASE("staged odd diagnostics preserve exact complex forward and adjoint",
          "[error-analysis][diagnostics][staged][independent]") {
	auto transform = exact_staged_multiplication_transform();
	auto input = Eigen::VectorXcd::Ones(1).eval();
	auto forward = qsvt_tools::analysis::detail::apply_prepared_logical_map(
			transform, QuESTExecutor{}, input,
			qsvt_tools::analysis::detail::LogicalMapOrientation::Forward);
	auto adjoint = qsvt_tools::analysis::detail::apply_prepared_logical_map(
			transform, QuESTExecutor{}, input,
			qsvt_tools::analysis::detail::LogicalMapOrientation::Adjoint);
	REQUIRE(forward.has_value());
	REQUIRE(adjoint.has_value());
	CHECK(std::abs((*forward)(0) - std::complex<double>{0.25, 0.25}) < 2e-12);
	CHECK(std::abs((*adjoint)(0) - std::complex<double>{0.25, -0.25}) < 2e-12);

	auto randomized = qsvt_tools::analysis::estimate_empirical_transform(
			transform, QuESTExecutor{},
			TransformReference{qsvt_tools::analysis::DenseReferenceOperator{
					Eigen::MatrixXcd::Zero(1, 1)}},
			ErrorEstimationOptions{
					.enabled = true,
					.dense_dimension_limit = 0,
					.probes = 1,
					.power_iterations = 1,
					.seed = 0x51535654U,
			});
	REQUIRE(randomized.has_value());
	CHECK(std::abs(randomized->observed_error - 1.0 / (2.0 * std::sqrt(2.0))) <
	      2e-12);
}

TEST_CASE("diagnostics reuse prepared resources and clean every failure path",
          "[error-analysis][diagnostics][resources][independent]") {
	using Failure = qsvt_tools::analysis::detail::DiagnosticFailurePoint;
	using Telemetry = qsvt_tools::analysis::detail::DiagnosticTelemetry;
	auto transform = exact_staged_multiplication_transform();
	auto const reference =
			TransformReference{qsvt_tools::analysis::DenseReferenceOperator{
					Eigen::MatrixXcd::Zero(1, 1)}};
	auto const options = ErrorEstimationOptions{
			.enabled = true,
			.dense_dimension_limit = 0,
			.probes = 3,
			.power_iterations = 2,
			.seed = 0x51535654U,
	};

	auto telemetry = Telemetry{};
	auto evidence =
			qsvt_tools::analysis::detail::estimate_empirical_transform_observed(
					transform, QuESTExecutor{}, reference, options, telemetry);
	REQUIRE(evidence.has_value());
	CHECK(telemetry.programs_prepared == 1U);
	CHECK(telemetry.bridges_prepared == 1U);
	CHECK(telemetry.maps_created == 1U);
	CHECK(telemetry.maps_destroyed == 1U);
	CHECK(telemetry.quregs_created == 1U);
	CHECK(telemetry.quregs_destroyed == 1U);
	CHECK(telemetry.forward_applications == 6U);
	CHECK(telemetry.adjoint_applications == 6U);
	CHECK(telemetry.main_forward_executions == 6U);
	CHECK(telemetry.continuation_forward_executions == 6U);
	CHECK(telemetry.bridge_forward_executions == 6U);
	CHECK(telemetry.continuation_adjoint_executions == 6U);
	CHECK(telemetry.bridge_adjoint_executions == 6U);
	CHECK(telemetry.main_adjoint_executions == 6U);

	constexpr auto failures = std::array{
			Failure::Preparation,         Failure::BridgePreparation,
			Failure::MainForward,         Failure::BridgeForward,
			Failure::ContinuationForward, Failure::ContinuationAdjoint,
			Failure::BridgeAdjoint,       Failure::MainAdjoint,
			Failure::ReferenceForward,    Failure::ReferenceAdjoint,
	};
	for (auto const failure : failures) {
		auto failed_telemetry = Telemetry{};
		auto result =
				qsvt_tools::analysis::detail::estimate_empirical_transform_observed(
						transform, QuESTExecutor{}, reference, options, failed_telemetry,
						failure);
		CAPTURE(static_cast<int>(failure));
		CHECK_FALSE(result.has_value());
		CHECK(failed_telemetry.maps_created == failed_telemetry.maps_destroyed);
		CHECK(failed_telemetry.quregs_created == failed_telemetry.quregs_destroyed);
		CHECK(failed_telemetry.programs_prepared <= 1U);
		CHECK(failed_telemetry.bridges_prepared <= 1U);
	}
}
