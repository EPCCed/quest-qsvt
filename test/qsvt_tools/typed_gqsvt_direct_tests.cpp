#include <qsvt.hpp>

#include <circuit/expression.hpp>
#include <circuit/recording.hpp>
#include <circuit/stats.hpp>
#include <gates/gates.hpp>
#include <qsp_solver.hpp>
#include <transforms/projected_encoding_factory_access.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <Eigen/Core>
#include <expected>
#include <limits>
#include <memory>
#include <numbers>
#include <ranges>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using qsp_tools::solvers::GQSPControlSequence;
using qsvt_tools::GQSVTControlAdmissionError;
using qsvt_tools::GQSVTControls;
using qsvt_tools::GQSVTLayout;
using qsvt_tools::GQSVTParity;
using qsvt_tools::GQSVTPostselection;
using qsvt_tools::GQSVTStrategy;
using qsvt_tools::GQSVTTransform;
using qsvt_tools::LogicalSubspaceLayout;
using qsvt_tools::PostselectionContract;
using qsvt_tools::TransformBuildError;
using qsvt_tools::circuit::UnitaryCircuit;
using qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit;

using ControlAdmission =
		std::expected<GQSVTControls, GQSVTControlAdmissionError>;
using TransformResult = std::expected<GQSVTTransform, TransformBuildError>;

template <typename T>
concept DirectControlInput = requires(T const& value) {
	{ GQSVTControls::direct(value) } -> std::same_as<ControlAdmission>;
};

template <typename T>
concept CallerSelectedControlTolerance = requires(T const& value) {
	{ GQSVTControls::direct(value, 1.0) } -> std::same_as<ControlAdmission>;
};

template <typename Transform>
concept ReadOnlyDirectTransform = requires(Transform const& transform) {
	{ transform.circuit() } -> std::same_as<UnitaryCircuit const&>;
	{
		transform.layout()
	} -> std::same_as<std::shared_ptr<GQSVTLayout const> const&>;
	{ transform.route() } -> std::same_as<GQSVTStrategy>;
	{ transform.parity() } -> std::same_as<GQSVTParity>;
	{ transform.normalization() } -> std::same_as<double>;
	{ transform.postselection() } -> std::same_as<PostselectionContract const&>;
	{
		transform.guarantee()
	} -> std::same_as<qsvt_tools::analysis::BlockEncodingGuarantee const&>;
};

static_assert(DirectControlInput<GQSPControlSequence<double>>);
static_assert(!CallerSelectedControlTolerance<GQSPControlSequence<double>>);
static_assert(!DirectControlInput<std::vector<Eigen::Matrix2cd>>);
static_assert(!DirectControlInput<Eigen::Matrix2cd>);
static_assert(ReadOnlyDirectTransform<GQSVTTransform>);
static_assert(!std::default_initializable<GQSVTControls>);
static_assert(!std::is_aggregate_v<GQSVTControls>);
static_assert(std::is_nothrow_move_constructible_v<GQSVTControls>);
static_assert(std::is_nothrow_move_assignable_v<GQSVTControls>);
static_assert(!std::default_initializable<GQSVTLayout>);
static_assert(!std::is_aggregate_v<GQSVTLayout>);
static_assert(!std::default_initializable<PostselectionContract>);
static_assert(!std::is_aggregate_v<PostselectionContract>);
static_assert(!std::default_initializable<GQSVTTransform>);
static_assert(!std::is_aggregate_v<GQSVTTransform>);
static_assert(std::is_nothrow_move_constructible_v<GQSVTTransform>);
static_assert(std::is_nothrow_move_assignable_v<GQSVTTransform>);

auto scalar_hermitian_encoding(double value, double alpha = 1.0)
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> {
	auto const normalized = value / alpha;
	auto const complement = std::sqrt(1.0 - normalized * normalized);
	auto oracle =
			(Eigen::Matrix2cd{} << normalized, complement, complement, -normalized)
					.finished();
	Eigen::MatrixXcd isometry = Eigen::MatrixXcd::Zero(2, 1);
	isometry(0, 0) = 1.0;
	return {.U = std::move(oracle),
	        .PiL = isometry,
	        .PiR = std::move(isometry),
	        .alpha = alpha};
}

auto nonhermitian_encoding()
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> {
	auto oracle = (Eigen::Matrix2cd{} << 0.0, 1.0, -1.0, 0.0).finished();
	Eigen::MatrixXcd isometry = Eigen::MatrixXcd::Zero(2, 1);
	isometry(0, 0) = 1.0;
	return {.U = std::move(oracle),
	        .PiL = isometry,
	        .PiR = std::move(isometry),
	        .alpha = 1.0};
}

auto ni_controls(std::span<double const> psi, std::span<double const> phi)
		-> GQSPControlSequence<double> {
	auto controls =
			qsp_tools::solvers::make_gqsp_control_sequence<double>(psi, phi);
	REQUIRE(controls.has_value());
	return std::move(*controls);
}

auto direct_controls(std::span<double const> psi, std::span<double const> phi)
		-> GQSVTControls {
	auto admitted = GQSVTControls::direct(ni_controls(psi, phi));
	REQUIRE(admitted.has_value());
	return std::move(*admitted);
}

auto make_encoding(
		qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> const& source)
		-> ProjectedUnitaryEncodingCircuit {
	auto encoding = qsvt_tools::encoding::from_block_encoding(source);
	REQUIRE(encoding.has_value());
	return std::move(*encoding);
}

auto conditional_projected_encoding() -> ProjectedUnitaryEncodingCircuit {
	using qsvt_tools::circuit::Control;
	using qsvt_tools::circuit::Qubit;

	auto unitary =
			qsvt_tools::circuit::make_unitary(Eigen::Matrix4cd::Identity().eval());
	REQUIRE(unitary.has_value());
	auto frozen = qsvt_tools::circuit::freeze(
			qsvt_tools::circuit::gate(qsvt_tools::gates::DenseUnitary{
					std::vector{Qubit{0U}, Qubit{1U}}, *unitary}),
			qsvt_tools::circuit::RegisterShape{2U});
	REQUIRE(frozen.has_value());

	auto isometry_matrix = Eigen::MatrixXcd::Zero(2, 1).eval();
	isometry_matrix(0, 0) = 1.0;
	auto isometry = qsvt_tools::circuit::make_isometry(isometry_matrix);
	REQUIRE(isometry.has_value());
	auto projector = qsvt_tools::circuit::make_projector(
			qsvt_tools::circuit::CoordinateProjector{.dimension = 2U,
	                                             .basis_indices = {0U}});
	REQUIRE(projector.has_value());
	constexpr auto raw_controls = std::array{Control{Qubit{0U}, true}};
	auto ancillas = qsvt_tools::circuit::Controls::make(raw_controls);
	REQUIRE(ancillas.has_value());

	auto layout =
			qsvt_tools::encoding::detail::ProjectedEncodingFactoryAccess::layout(
					std::move(*ancillas), std::vector{Qubit{1U}}, *isometry, *projector);
	auto subspace =
			qsvt_tools::encoding::detail::ProjectedEncodingFactoryAccess::subspace(
					std::move(layout), *projector);
	auto right = subspace;
	auto guarantee =
			std::make_shared<qsvt_tools::analysis::BlockEncodingGuarantee const>(
					qsvt_tools::analysis::BlockEncodingGuarantee{
							.alpha = 1.0,
							.provenance = "conditional projected encoding test fixture",
					});
	return qsvt_tools::encoding::detail::ProjectedEncodingFactoryAccess::encoding(
			std::move(*frozen), std::move(subspace), std::move(right), 1.0, 2U, true,
			0.0, 0.0, std::move(guarantee));
}

auto direct_transform(
		ProjectedUnitaryEncodingCircuit const& encoding,
		GQSVTControls const& controls,
		GQSVTPostselection postselection = GQSVTPostselection::None,
		GQSVTStrategy strategy = GQSVTStrategy::DirectHermitian)
		-> TransformResult {
	return qsvt_tools::create_gqsvt_transform(encoding, controls, postselection,
	                                          strategy);
}

auto rotation_matrix(double theta, double phi, double lambda)
		-> Eigen::Matrix2cd {
	auto constexpr imaginary = std::complex<double>{0.0, 1.0};
	return (Eigen::Matrix2cd{}
	            << std::exp(imaginary * (phi + lambda)) * std::cos(theta),
	        std::exp(imaginary * phi) * std::sin(theta),
	        std::exp(imaginary * lambda) * std::sin(theta), -std::cos(theta))
	    .finished();
}

auto require_rotation(
		qsvt_tools::circuit::RecordedInstruction const& instruction,
		qsvt_tools::circuit::Qubit response) -> Eigen::Matrix2cd {
	REQUIRE(instruction.gate == "gqsvt_rotation");
	REQUIRE(instruction.targets == std::vector{response});
	REQUIRE(instruction.controls.empty());
	REQUIRE(instruction.scalars.size() == 3U);
	return rotation_matrix(instruction.scalars[0], instruction.scalars[1],
	                       instruction.scalars[2]);
}

template <typename T>
void self_move_assign(T& value) {
	auto& alias = value;
	value = std::move(alias);
}

}  // namespace

TEST_CASE("typed direct GQSVT aggregate publishes immutable route metadata",
          "[qsvt_transforms][typed][gqsvt][direct][api]") {
	auto encoding = make_encoding(scalar_hermitian_encoding(0.37, 1.25));
	constexpr auto psi = std::array{0.23, -0.41};
	constexpr auto phi = std::array{0.37, -0.29};
	auto controls = direct_controls(psi, phi);

	auto direct = direct_transform(encoding, controls);
	auto automatic = direct_transform(
			encoding, controls, GQSVTPostselection::None, GQSVTStrategy::Auto);
	REQUIRE(direct.has_value());
	REQUIRE(automatic.has_value());

	for (auto const* transform : {&*direct, &*automatic}) {
		CHECK(transform->route() == GQSVTStrategy::DirectHermitian);
		CHECK(transform->parity() == GQSVTParity::None);
		CHECK(transform->normalization() == Catch::Approx(1.25));
		CHECK(transform->circuit().shape().qubits == encoding.num_qubits() + 1U);
		REQUIRE(transform->layout());
		CHECK(std::ranges::equal(transform->layout()->query(),
		                         std::array{qsvt_tools::circuit::Qubit{1U}}));
		CHECK(transform->layout()->input() == transform->postselection().input());
		CHECK_FALSE(transform->layout()->output().has_value());
		CHECK_FALSE(transform->postselection().output().has_value());
		CHECK(transform->postselection().requested() == GQSVTPostselection::None);
		CHECK(std::ranges::equal(transform->layout()->input()->ancillas().values(),
		                         std::array{qsvt_tools::circuit::Control{
																 qsvt_tools::circuit::Qubit{0U}, false}}));
		CHECK(transform->guarantee().alpha == Catch::Approx(1.25));
		CHECK(transform->guarantee().validation.unitary_controls);
		CHECK(transform->guarantee().validation.route_contract);
		CHECK(transform->guarantee().validation.postselection_layout);
		CHECK_FALSE(
				transform->guarantee().validation.polynomial_has_required_parity);
	}
}

TEST_CASE("typed direct and Auto GQSVT preserve the source guarantee",
          "[qsvt_transforms][typed][gqsvt][direct][guarantee]") {
	auto source = scalar_hermitian_encoding(0.37, 1.25);
	auto source_guarantee = qsvt_tools::analysis::BlockEncodingGuarantee{
			.alpha = 1.25,
			.block_error = 0.125,
			.full_oracle_error = 0.0625,
			.provenance = "caller-certified direct source",
			.validation =
					{
							.polynomial_has_required_parity = true,
							.qsvt_bounded = true,
							.reference_contractive = true,
							.observed_unitarity_defect = 0.03125,
							.observed_isometry_defect = 0.015625,
							.observed_oracle_hermiticity_defect = 0.0,
							.hermiticity_tolerance = 2e-13,
							.assumptions = {"caller direct premise"},
							.provenance = {"independent direct source audit"},
					},
	};
	auto encoding = qsvt_tools::encoding::from_block_encoding(
			source, std::move(source_guarantee));
	REQUIRE(encoding.has_value());
	constexpr auto psi = std::array{0.23, -0.41};
	constexpr auto phi = std::array{0.37, -0.29};
	auto controls = direct_controls(psi, phi);

	for (auto const strategy :
	     {GQSVTStrategy::DirectHermitian, GQSVTStrategy::Auto}) {
		CAPTURE(static_cast<int>(strategy));
		auto transform = direct_transform(*encoding, controls,
		                                  GQSVTPostselection::None, strategy);
		REQUIRE(transform.has_value());
		auto const& guarantee = transform->guarantee();
		CHECK(guarantee.alpha == Catch::Approx(1.25));
		CHECK(guarantee.block_error == Catch::Approx(0.125));
		REQUIRE(guarantee.full_oracle_error.has_value());
		CHECK(*guarantee.full_oracle_error == Catch::Approx(0.0625));
		CHECK(guarantee.provenance.find("caller-certified direct source") !=
		      std::string::npos);
		CHECK(guarantee.validation.observed_unitarity_defect == 0.03125);
		CHECK(guarantee.validation.observed_isometry_defect == 0.015625);
		CHECK(guarantee.validation.observed_oracle_hermiticity_defect == 0.0);
		CHECK(guarantee.validation.hermiticity_tolerance == 2e-13);
		CHECK(std::ranges::find(guarantee.validation.assumptions,
		                        "caller direct premise") !=
		      guarantee.validation.assumptions.end());
		CHECK(std::ranges::find(guarantee.validation.provenance,
		                        "independent direct source audit") !=
		      guarantee.validation.provenance.end());
		CHECK(std::ranges::any_of(
				guarantee.validation.provenance, [](std::string const& evidence) {
					return evidence.find("Suenderhauf") != std::string::npos;
				}));
		CHECK_FALSE(guarantee.validation.polynomial_has_required_parity);
		CHECK_FALSE(guarantee.validation.qsvt_bounded);
		CHECK_FALSE(guarantee.validation.reference_contractive);
	}
}

TEST_CASE(
		"typed direct GQSVT emits the exact open-controlled walk and Ni controls",
		"[qsvt_transforms][typed][gqsvt][direct][structure]") {
	auto encoding = make_encoding(scalar_hermitian_encoding(-0.31));
	constexpr auto psi = std::array{0.23, -0.41, 0.17};
	constexpr auto phi = std::array{0.37, -0.29, 0.61};
	auto sequence = ni_controls(psi, phi);
	auto admitted = GQSVTControls::direct(sequence);
	REQUIRE(admitted.has_value());
	auto transform = direct_transform(encoding, *admitted);
	REQUIRE(transform.has_value());

	auto recording = qsvt_tools::circuit::record(transform->circuit());
	REQUIRE(recording.has_value());
	auto const instructions = recording->instructions();
	// Three controls, two U/R_Pi walks, and the final K deabsorption rotation.
	REQUIRE(instructions.size() == 8U);

	// Ni's algebraic G0 D G1 D G2 K product is emitted in reverse physical
	// order for column-state execution: K, raw G2, W, G1, W, G0.
	auto const k = require_rotation(instructions[0], {0U});
	auto const final_raw = require_rotation(instructions[1], {0U});
	CHECK((final_raw * k).isApprox(sequence.gates[2], 2e-12));
	CHECK(k.isApprox((Eigen::Matrix2cd{} << 0.0, -1.0, 1.0, 0.0).finished(),
	                 2e-12));
	for (std::size_t round = 0U; round < 2U; ++round) {
		auto const base = 2U + 3U * round;
		CHECK(instructions[base].gate == "dense_unitary");
		CHECK(instructions[base].targets ==
		      std::vector{qsvt_tools::circuit::Qubit{1U}});
		CHECK(instructions[base].controls ==
		      std::vector{qsvt_tools::circuit::Control{
							qsvt_tools::circuit::Qubit{0U}, false}});
		CHECK(instructions[base + 1U].gate == "projector_reflection");
		CHECK(instructions[base + 1U].targets ==
		      std::vector{qsvt_tools::circuit::Qubit{1U}});
		CHECK(instructions[base + 1U].controls ==
		      std::vector{qsvt_tools::circuit::Control{
							qsvt_tools::circuit::Qubit{0U}, false}});
	}

	auto const middle = require_rotation(instructions[4], {0U});
	CHECK(middle.isApprox(sequence.gates[1], 2e-12));
	auto const first = require_rotation(instructions[7], {0U});
	CHECK(first.isApprox(sequence.gates[0], 2e-12));
}

TEST_CASE("typed direct GQSVT preserves tiny nonzero Ni control phase",
          "[qsvt_transforms][typed][gqsvt][direct][admission][phase]") {
	constexpr auto psi = std::array{5e-11};
	constexpr auto phi = std::array{1.1};
	auto sequence = ni_controls(psi, phi);
	auto admitted = GQSVTControls::direct(sequence);
	REQUIRE(admitted.has_value());
	REQUIRE(admitted->factors().size() == 1U);

	auto const& factor = admitted->factors().front();
	CHECK(factor.phi == Catch::Approx(phi.front()).margin(1e-12));
	auto const k = (Eigen::Matrix2cd{} << 0.0, -1.0, 1.0, 0.0).finished();
	auto const reconstructed =
			(rotation_matrix(factor.theta, factor.phi, factor.lambda) * k).eval();
	CHECK(reconstructed.isApprox(sequence.gates.front(), 1e-12));
}

TEST_CASE(
		"typed direct GQSVT rejects controls outside the admitted Ni contract",
		"[qsvt_transforms][typed][gqsvt][direct][admission]") {
	SECTION("empty") {
		auto result = GQSVTControls::direct(GQSPControlSequence<double>{});
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code ==
		      qsvt_tools::GQSVTControlAdmissionErrorCode::empty_sequence);
	}

	SECTION("non-finite") {
		auto sequence =
				GQSPControlSequence<double>{.gates = {Eigen::Matrix2cd::Identity()}};
		sequence.gates.front()(0, 1) =
				std::complex<double>{std::numeric_limits<double>::quiet_NaN(), 0.0};
		auto result = GQSVTControls::direct(std::move(sequence));
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code ==
		      qsvt_tools::GQSVTControlAdmissionErrorCode::non_finite_control);
	}

	SECTION("non-unitary") {
		auto matrix = Eigen::Matrix2cd::Identity().eval();
		matrix(0, 0) = 2.0;
		auto result = GQSVTControls::direct(
				GQSPControlSequence<double>{.gates = {std::move(matrix)}});
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code ==
		      qsvt_tools::GQSVTControlAdmissionErrorCode::non_unitary_control);
	}

	SECTION("unitary outside the Ni convention") {
		auto result = GQSVTControls::direct(GQSPControlSequence<double>{
				.gates = {(Eigen::Matrix2cd{} << 1.0, 0.0, 0.0,
		               std::complex<double>{0.0, 1.0})
		                  .finished()}});
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code == qsvt_tools::GQSVTControlAdmissionErrorCode::
		                                 unsupported_control_convention);
	}
}

TEST_CASE("typed direct GQSVT rejects route and projection mismatches",
          "[qsvt_transforms][typed][gqsvt][direct][route]") {
	constexpr auto psi = std::array{0.23, -0.41};
	constexpr auto phi = std::array{0.37, -0.29};
	auto sequence = ni_controls(psi, phi);
	auto direct = GQSVTControls::direct(sequence);
	auto reduced_odd = GQSVTControls::reduced_odd(sequence);
	auto reduced_even = GQSVTControls::reduced_even(std::move(sequence));
	REQUIRE(direct.has_value());
	REQUIRE(reduced_odd.has_value());
	REQUIRE(reduced_even.has_value());
	auto hermitian = make_encoding(scalar_hermitian_encoding(0.37));
	auto nonhermitian = make_encoding(nonhermitian_encoding());

	for (auto const postselection :
	     {GQSVTPostselection::Odd, GQSVTPostselection::Even}) {
		auto result = direct_transform(hermitian, *direct, postselection);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code ==
		      qsvt_tools::TransformBuildErrorCode::invalid_route_contract);
	}
	for (auto const* reduced : {&*reduced_odd, &*reduced_even}) {
		auto result = direct_transform(hermitian, *reduced);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code ==
		      qsvt_tools::TransformBuildErrorCode::invalid_route_contract);
	}
	auto hermitianized =
			direct_transform(hermitian, *direct, GQSVTPostselection::None,
	                     GQSVTStrategy::Hermitianized);
	REQUIRE(hermitianized.has_value());
	CHECK(hermitianized->route() == GQSVTStrategy::Hermitianized);
	auto multiplication =
			direct_transform(hermitian, *direct, GQSVTPostselection::None,
	                     GQSVTStrategy::Multiplication);
	REQUIRE_FALSE(multiplication.has_value());
	CHECK(multiplication.error().code ==
	      qsvt_tools::TransformBuildErrorCode::invalid_route_contract);

	auto automatic = direct_transform(
			nonhermitian, *direct, GQSVTPostselection::None, GQSVTStrategy::Auto);
	REQUIRE(automatic.has_value());
	CHECK(automatic->route() == GQSVTStrategy::Hermitianized);
	auto forced_direct =
			direct_transform(nonhermitian, *direct, GQSVTPostselection::None,
	                     GQSVTStrategy::DirectHermitian);
	REQUIRE_FALSE(forced_direct.has_value());
	CHECK((forced_direct.error().code ==
	           qsvt_tools::TransformBuildErrorCode::unsupported_route ||
	       forced_direct.error().code ==
	           qsvt_tools::TransformBuildErrorCode::invalid_encoding));

	SECTION("loose encoding tolerance cannot relax the direct theorem") {
		auto isometry = Eigen::MatrixXcd::Zero(2, 1).eval();
		isometry(0, 0) = 1.0;
		auto source = qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
				.U = (Eigen::Matrix2cd{} << std::complex<double>{0.0, 1.0}, 0.0, 0.0,
		          std::complex<double>{0.0, -1.0})
		             .finished(),
				.PiL = isometry,
				.PiR = std::move(isometry),
				.alpha = 1.0,
		};
		auto loosely_admitted =
				qsvt_tools::encoding::from_block_encoding(source, 2.0);
		REQUIRE(loosely_admitted.has_value());
		REQUIRE(loosely_admitted->projected_hermitian());

		auto result = direct_transform(*loosely_admitted, *direct);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code ==
		      qsvt_tools::TransformBuildErrorCode::invalid_route_contract);
	}

	SECTION(
			"direct route caps loose admission and preserves stricter rejection") {
		auto phase_encoding = [](double phase, double tolerance) {
			auto isometry = Eigen::MatrixXcd::Zero(2, 1).eval();
			isometry(0, 0) = 1.0;
			auto const imaginary = std::complex<double>{0.0, 1.0};
			auto source = qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
					.U = (Eigen::Matrix2cd{} << std::exp(imaginary * phase), 0.0, 0.0,
			          std::exp(-imaginary * phase))
			             .finished(),
					.PiL = isometry,
					.PiR = std::move(isometry),
					.alpha = 1.0,
			};
			return qsvt_tools::encoding::from_block_encoding(source, tolerance);
		};

		constexpr auto below_route_phase = 2e-13;
		auto admitted = phase_encoding(below_route_phase, 1e-12);
		REQUIRE(admitted.has_value());
		REQUIRE(admitted->projected_hermitian());
		CHECK(admitted->observed_oracle_hermiticity_defect() ==
		      Catch::Approx(2.0 * std::sin(below_route_phase)).margin(1e-18));
		auto accepted = direct_transform(*admitted, *direct);
		REQUIRE(accepted.has_value());
		CHECK(accepted->guarantee().block_error == 0.0);
		CHECK_FALSE(accepted->guarantee().full_oracle_error.has_value());
		REQUIRE(accepted->guarantee()
		            .validation.observed_oracle_hermiticity_defect.has_value());
		CHECK(
				*accepted->guarantee().validation.observed_oracle_hermiticity_defect ==
				Catch::Approx(admitted->observed_oracle_hermiticity_defect()));
		REQUIRE(accepted->guarantee().validation.hermiticity_tolerance.has_value());
		CHECK(*accepted->guarantee().validation.hermiticity_tolerance ==
		      Catch::Approx(admitted->hermiticity_tolerance()));

		auto stricter = phase_encoding(below_route_phase, 0.0);
		REQUIRE(stricter.has_value());
		REQUIRE_FALSE(stricter->projected_hermitian());
		auto stricter_result = direct_transform(*stricter, *direct);
		REQUIRE_FALSE(stricter_result.has_value());
		CHECK(stricter_result.error().code ==
		      qsvt_tools::TransformBuildErrorCode::unsupported_route);

		constexpr auto above_route_phase = 8e-13;
		auto loose = phase_encoding(above_route_phase, 2.0);
		REQUIRE(loose.has_value());
		REQUIRE(loose->projected_hermitian());
		CHECK(loose->observed_oracle_hermiticity_defect() > 1e-12);
		auto loose_result = direct_transform(*loose, *direct);
		REQUIRE_FALSE(loose_result.has_value());
		CHECK(loose_result.error().code ==
		      qsvt_tools::TransformBuildErrorCode::invalid_route_contract);
	}

	SECTION("projected-Hermitian admission retains nonshared subspaces") {
		auto left = Eigen::MatrixXcd::Zero(2, 1).eval();
		left(0, 0) = 1.0;
		auto right = Eigen::MatrixXcd::Zero(2, 1).eval();
		right(1, 0) = 1.0;
		auto source = qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
				.U = Eigen::Matrix2cd::Identity().eval(),
				.PiL = std::move(left),
				.PiR = std::move(right),
				.alpha = 1.0,
		};
		auto nonshared = qsvt_tools::encoding::from_block_encoding(source, 1.0);
		REQUIRE(nonshared.has_value());
		REQUIRE(nonshared->projected_hermitian());
		REQUIRE(nonshared->left().layout() != nonshared->right().layout());
		auto result = direct_transform(*nonshared, *direct);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code ==
		      qsvt_tools::TransformBuildErrorCode::invalid_route_contract);
		auto automatic = direct_transform(
				*nonshared, *direct, GQSVTPostselection::None, GQSVTStrategy::Auto);
		REQUIRE(automatic.has_value());
		CHECK(automatic->route() == GQSVTStrategy::Hermitianized);
	}

	SECTION("source ancilla predicates are rejected") {
		auto conditional = conditional_projected_encoding();
		REQUIRE_FALSE(conditional.left().layout()->ancillas().empty());
		auto result = direct_transform(conditional, *direct);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code ==
		      qsvt_tools::TransformBuildErrorCode::invalid_route_contract);
	}
}

TEST_CASE("typed direct GQSVT metadata identity survives copies and moves",
          "[qsvt_transforms][typed][gqsvt][direct][metadata]") {
	auto encoding = make_encoding(scalar_hermitian_encoding(0.37));
	constexpr auto psi = std::array{0.23, -0.41};
	constexpr auto phi = std::array{0.37, -0.29};
	auto controls = direct_controls(psi, phi);
	auto transform = direct_transform(encoding, controls);
	REQUIRE(transform.has_value());

	auto copy = *transform;
	auto moved = std::move(copy);
	CHECK(moved.layout() == transform->layout());
	CHECK(moved.layout()->input() == transform->layout()->input());
	CHECK(moved.postselection().input() == transform->postselection().input());
	CHECK(std::addressof(moved.guarantee()) ==
	      std::addressof(transform->guarantee()));
	CHECK(moved.circuit().shape() == transform->circuit().shape());
}

TEST_CASE("typed GQSVT controls retain immutable storage after moves",
          "[qsvt_transforms][typed][gqsvt][direct][controls][move]") {
	auto encoding = make_encoding(scalar_hermitian_encoding(0.37));
	constexpr auto psi = std::array{0.23, -0.41};
	constexpr auto phi = std::array{0.37, -0.29};
	auto controls = direct_controls(psi, phi);
	auto const* original_sequence = std::addressof(controls.sequence());
	auto const* original_factors = controls.factors().data();

	auto moved = std::move(controls);
	REQUIRE(std::addressof(moved.sequence()) == original_sequence);
	REQUIRE(std::addressof(controls.sequence()) == original_sequence);
	REQUIRE(moved.factors().data() == original_factors);
	REQUIRE(controls.factors().data() == original_factors);
	REQUIRE_FALSE(controls.sequence().gates.empty());
	REQUIRE_FALSE(controls.factors().empty());

	auto reused = direct_transform(encoding, controls);
	auto destination = direct_controls(psi, phi);
	destination = std::move(controls);
	auto assigned = direct_transform(encoding, destination);
	REQUIRE(reused.has_value());
	REQUIRE(assigned.has_value());
	REQUIRE_FALSE(controls.sequence().gates.empty());

	self_move_assign(controls);
	CHECK(std::addressof(controls.sequence()) == original_sequence);
	CHECK(direct_transform(encoding, controls).has_value());
}

TEST_CASE("typed direct GQSVT retains one degree-independent dense oracle",
          "[qsvt_transforms][typed][gqsvt][direct][storage]") {
	auto encoding = make_encoding(scalar_hermitian_encoding(0.37));
	auto build = [&](std::size_t count) {
		auto psi = std::vector<double>(count, 0.23);
		auto phi = std::vector<double>(count, 0.37);
		auto controls = direct_controls(psi, phi);
		auto transform = direct_transform(encoding, controls);
		REQUIRE(transform.has_value());
		return qsvt_tools::circuit::storage_stats(transform->circuit());
	};

	auto const degree_one = build(2U);
	auto const degree_sixty_four = build(65U);
	CHECK(degree_one.unique_unitary_payload_count == 1U);
	CHECK(degree_sixty_four.unique_unitary_payload_count == 1U);
	CHECK(degree_sixty_four.unique_unitary_payload_bytes ==
	      degree_one.unique_unitary_payload_bytes);
	CHECK(degree_sixty_four.logical_gate_count > degree_one.logical_gate_count);
}
