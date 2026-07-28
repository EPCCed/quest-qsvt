#include <qsvt.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/recording.hpp>
#include <circuit/stats.hpp>
#include <qsp_solver.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <complex>
#include <cstddef>
#include <Eigen/Core>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using qsp_tools::solvers::GQSPControlSequence;
using qsvt_tools::GQSVTControls;
using qsvt_tools::GQSVTParity;
using qsvt_tools::GQSVTPostselection;
using qsvt_tools::GQSVTStrategy;
using qsvt_tools::TransformBuildErrorCode;
using qsvt_tools::analysis::BlockEncodingGuarantee;
using qsvt_tools::block_encoding::BlockEncoding;
using qsvt_tools::circuit::Control;
using qsvt_tools::circuit::Qubit;
using qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit;

auto square_nonhermitian_source() -> BlockEncoding<Eigen::MatrixXcd> {
	auto oracle = (Eigen::Matrix2cd{} << 0.0, 1.0, -1.0, 0.0).finished();
	auto isometry = Eigen::MatrixXcd::Zero(2, 1).eval();
	isometry(0, 0) = 1.0;
	return {.U = std::move(oracle),
	        .PiL = isometry,
	        .PiR = std::move(isometry),
	        .alpha = 1.0};
}

auto rectangular_source() -> BlockEncoding<Eigen::MatrixXcd> {
	auto left = Eigen::MatrixXcd::Zero(4, 2).eval();
	left(0, 0) = 1.0;
	left(1, 1) = 1.0;
	auto right = Eigen::MatrixXcd::Zero(4, 1).eval();
	right(0, 0) = 1.0;
	return {.U = Eigen::Matrix4cd::Identity(),
	        .PiL = std::move(left),
	        .PiR = std::move(right),
	        .alpha = 1.0};
}

auto direct_controls(std::span<double const> psi, std::span<double const> phi)
		-> GQSVTControls {
	auto sequence =
			qsp_tools::solvers::make_gqsp_control_sequence<double>(psi, phi);
	REQUIRE(sequence.has_value());
	auto admitted = GQSVTControls::direct(std::move(*sequence));
	REQUIRE(admitted.has_value());
	return std::move(*admitted);
}

auto controls() -> GQSVTControls {
	constexpr auto psi = std::array{0.23, -0.41};
	constexpr auto phi = std::array{0.37, -0.29};
	return direct_controls(psi, phi);
}

auto admitted(BlockEncoding<Eigen::MatrixXcd> const& source,
              BlockEncodingGuarantee guarantee = {})
		-> ProjectedUnitaryEncodingCircuit {
	guarantee.alpha = source.alpha;
	if (guarantee.provenance.empty()) {
		guarantee.provenance = "test source certificate";
	}
	auto encoding =
			qsvt_tools::encoding::from_block_encoding(source, std::move(guarantee));
	REQUIRE(encoding.has_value());
	return std::move(*encoding);
}

auto expected_controls(std::initializer_list<Control> values)
		-> std::vector<Control> {
	return {values};
}

template <std::ranges::input_range Left, std::ranges::input_range Right>
auto same_range(Left&& left, Right&& right) -> bool {
	return std::ranges::equal(left, right);
}

auto expected_j_bar(ProjectedUnitaryEncodingCircuit const& encoding)
		-> Eigen::MatrixXcd {
	auto const rows = encoding.left().isometry()->value().rows();
	auto const left_columns = encoding.left().isometry()->value().cols();
	auto const right_columns = encoding.right().isometry()->value().cols();
	auto result =
			Eigen::MatrixXcd::Zero(2 * rows, left_columns + right_columns).eval();
	result.block(0, 0, rows, left_columns) = encoding.left().isometry()->value();
	result.block(rows, left_columns, rows, right_columns) =
			encoding.right().isometry()->value();
	return result;
}

void check_same_dense_payloads(
		qsvt_tools::circuit::CircuitStorageStats const& actual,
		qsvt_tools::circuit::CircuitStorageStats const& expected) {
	CHECK(actual.unique_unitary_payload_count ==
	      expected.unique_unitary_payload_count);
	CHECK(actual.unique_unitary_payload_bytes ==
	      expected.unique_unitary_payload_bytes);
	CHECK(actual.unique_isometry_payload_count ==
	      expected.unique_isometry_payload_count);
	CHECK(actual.unique_isometry_payload_bytes ==
	      expected.unique_isometry_payload_bytes);
	CHECK(actual.unique_dense_projector_payload_count ==
	      expected.unique_dense_projector_payload_count);
	CHECK(actual.unique_dense_projector_payload_bytes ==
	      expected.unique_dense_projector_payload_bytes);
	CHECK(actual.total_unique_payload_bytes ==
	      expected.total_unique_payload_bytes);
}

}  // namespace

TEST_CASE("typed hermitianized GQSVT resolves explicit and Auto routes",
          "[qsvt_transforms][typed][gqsvt][hermitianized][route]") {
	auto sequence = controls();
	for (auto source : {square_nonhermitian_source(), rectangular_source()}) {
		auto encoding = admitted(source);
		REQUIRE_FALSE(encoding.projected_hermitian());
		for (auto request : {GQSVTPostselection::None, GQSVTPostselection::Odd,
		                     GQSVTPostselection::Even}) {
			CAPTURE(static_cast<int>(request), source.PiL.cols(), source.PiR.cols());
			for (auto strategy :
			     {GQSVTStrategy::Hermitianized, GQSVTStrategy::Auto}) {
				auto transform = qsvt_tools::create_gqsvt_transform(encoding, sequence,
				                                                    request, strategy);
				REQUIRE(transform.has_value());
				CHECK(transform->route() == GQSVTStrategy::Hermitianized);
				CHECK(transform->parity() ==
				      (request == GQSVTPostselection::Odd    ? GQSVTParity::Odd
				       : request == GQSVTPostselection::Even ? GQSVTParity::Even
				                                             : GQSVTParity::None));
				CHECK(transform->circuit().shape().qubits ==
				      encoding.num_qubits() + 2U);
			}
		}
	}
}

TEST_CASE("hermitianized and Auto GQSVT reject unknown postselection values",
          "[qsvt_transforms][typed][gqsvt][hermitianized][rejection]") {
	auto encoding = admitted(square_nonhermitian_source());
	auto sequence = controls();
	constexpr auto invalid = static_cast<GQSVTPostselection>(255U);

	for (auto const strategy :
	     {GQSVTStrategy::Hermitianized, GQSVTStrategy::Auto}) {
		CAPTURE(static_cast<int>(strategy));
		auto result = qsvt_tools::create_gqsvt_transform(encoding, sequence,
		                                                 invalid, strategy);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code ==
		      TransformBuildErrorCode::invalid_route_contract);
		CHECK(result.error().detail.find("postselection") != std::string::npos);
	}
}

TEST_CASE("hermitianized layouts publish the exact C20 C24 and C25 isometries",
          "[qsvt_transforms][typed][gqsvt][hermitianized][layout]") {
	auto source = rectangular_source();
	auto encoding = admitted(source);
	auto sequence = controls();

	auto odd = qsvt_tools::create_gqsvt_transform(encoding, sequence,
	                                              GQSVTPostselection::Odd,
	                                              GQSVTStrategy::Hermitianized);
	auto even = qsvt_tools::create_gqsvt_transform(encoding, sequence,
	                                               GQSVTPostselection::Even,
	                                               GQSVTStrategy::Hermitianized);
	auto full = qsvt_tools::create_gqsvt_transform(encoding, sequence,
	                                               GQSVTPostselection::None,
	                                               GQSVTStrategy::Hermitianized);
	REQUIRE(odd.has_value());
	REQUIRE(even.has_value());
	REQUIRE(full.has_value());

	auto const shifted_source = std::vector{Qubit{2U}, Qubit{3U}};
	CHECK(same_range(odd->layout()->query(), shifted_source));
	CHECK(same_range(odd->layout()->input()->query(), shifted_source));
	CHECK(odd->layout()->input()->isometry() == encoding.right().isometry());
	CHECK(same_range(odd->layout()->input()->ancillas().values(),
	                 expected_controls(
											 {Control{Qubit{0U}, false}, Control{Qubit{1U}, true}})));
	REQUIRE(odd->layout()->output().has_value());
	CHECK((*odd->layout()->output())->isometry() == encoding.left().isometry());
	CHECK(same_range((*odd->layout()->output())->ancillas().values(),
	                 expected_controls({Control{Qubit{0U}, false},
	                                    Control{Qubit{1U}, false}})));

	REQUIRE(even->layout()->output().has_value());
	CHECK(even->layout()->input() == *even->layout()->output());
	CHECK(even->layout()->input()->isometry() == encoding.right().isometry());

	CHECK(same_range(full->layout()->query(), shifted_source));
	CHECK(same_range(full->layout()->input()->ancillas().values(),
	                 expected_controls({Control{Qubit{0U}, false}})));
	CHECK(same_range(full->layout()->input()->query(),
	                 std::vector{Qubit{2U}, Qubit{3U}, Qubit{1U}}));
	CHECK(full->layout()->input()->isometry()->value().isApprox(
			expected_j_bar(encoding), 0.0));
	CHECK_FALSE(full->layout()->output().has_value());

	for (auto const* transform : {&*odd, &*even, &*full}) {
		CHECK(transform->postselection().input() == transform->layout()->input());
		CHECK(transform->postselection().output() == transform->layout()->output());
	}
}

TEST_CASE("hermitianized barred walks retain exact B18 B19 leaf order",
          "[qsvt_transforms][typed][gqsvt][hermitianized][recording]") {
	auto encoding = admitted(square_nonhermitian_source());
	auto transform = qsvt_tools::create_gqsvt_transform(
			encoding, controls(), GQSVTPostselection::Odd,
			GQSVTStrategy::Hermitianized);
	REQUIRE(transform.has_value());
	auto recording = qsvt_tools::circuit::record(transform->circuit());
	REQUIRE(recording.has_value());
	REQUIRE(recording->instructions().size() == 8U);
	auto const leaves = recording->instructions().subspan(2U, 5U);

	CHECK(leaves[0].gate == "pauli_x");
	CHECK(leaves[0].targets == std::vector{Qubit{1U}});
	CHECK(leaves[0].controls == expected_controls({Control{Qubit{0U}, false}}));
	CHECK(leaves[1].gate == "dense_unitary");
	CHECK(leaves[1].orientation == qsvt_tools::gates::Orientation::forward);
	CHECK(leaves[1].controls == expected_controls({Control{Qubit{0U}, false},
	                                               Control{Qubit{1U}, false}}));
	CHECK(leaves[2].gate == "dense_unitary");
	CHECK(leaves[2].orientation == qsvt_tools::gates::Orientation::adjoint);
	CHECK(leaves[2].controls == expected_controls({Control{Qubit{0U}, false},
	                                               Control{Qubit{1U}, true}}));
	CHECK(leaves[1].payload_keys == leaves[2].payload_keys);
	CHECK(leaves[3].gate == "projector_reflection");
	CHECK(leaves[3].controls == expected_controls({Control{Qubit{0U}, false},
	                                               Control{Qubit{1U}, false}}));
	CHECK(leaves[4].gate == "projector_reflection");
	CHECK(leaves[4].controls == expected_controls({Control{Qubit{0U}, false},
	                                               Control{Qubit{1U}, true}}));

	auto const stats = qsvt_tools::circuit::storage_stats(transform->circuit());
	auto const source_stats =
			qsvt_tools::circuit::storage_stats(encoding.unitary());
	CHECK(stats.unique_unitary_payload_count == 1U);
	CHECK(stats.unique_unitary_payload_bytes ==
	      source_stats.unique_unitary_payload_bytes);
}

TEST_CASE(
		"hermitianization preserves source guarantee and immutable identities",
		"[qsvt_transforms][typed][gqsvt][hermitianized][guarantee][storage]") {
	auto guarantee = BlockEncodingGuarantee{
			.alpha = 1.0,
			.block_error = 0.03125,
			.full_oracle_error = 0.0078125,
			.provenance = "caller-certified source",
			.validation =
					{
							.polynomial_has_required_parity = true,
							.qsvt_bounded = true,
							.reference_contractive = true,
							.observed_unitarity_defect = 2.5e-13,
							.observed_isometry_defect = 0.0625,
							.observed_oracle_hermiticity_defect = 0.125,
							.assumptions = {"caller certificate premise"},
							.provenance = {"independent source audit"},
					},
	};
	auto encoding = admitted(square_nonhermitian_source(), guarantee);
	auto transform = qsvt_tools::create_gqsvt_transform(
			encoding, controls(), GQSVTPostselection::None,
			GQSVTStrategy::Hermitianized);
	REQUIRE(transform.has_value());

	CHECK(transform->normalization() == 1.0);
	CHECK(transform->guarantee().alpha == 1.0);
	CHECK(transform->guarantee().block_error == 0.03125);
	CHECK(transform->guarantee().full_oracle_error == 0.0078125);
	CHECK(transform->guarantee().provenance ==
	      "hermitianization(caller-certified source)");
	CHECK(transform->guarantee().validation.observed_unitarity_defect == 2.5e-13);
	CHECK(transform->guarantee().validation.observed_isometry_defect == 0.0625);
	CHECK(transform->guarantee().validation.observed_oracle_hermiticity_defect ==
	      0.125);
	CHECK_FALSE(transform->guarantee().validation.polynomial_has_required_parity);
	CHECK_FALSE(transform->guarantee().validation.qsvt_bounded);
	CHECK_FALSE(transform->guarantee().validation.reference_contractive);
	CHECK(std::ranges::find(transform->guarantee().validation.assumptions,
	                        "caller certificate premise") !=
	      transform->guarantee().validation.assumptions.end());
	CHECK(std::ranges::find(transform->guarantee().validation.provenance,
	                        "independent source audit") !=
	      transform->guarantee().validation.provenance.end());

	auto const layout = transform->layout();
	auto const input = layout->input();
	auto const baseline =
			qsvt_tools::circuit::storage_stats(transform->circuit());
	auto copied = *transform;
	auto moved = std::move(copied);
	CHECK(moved.layout() == layout);
	CHECK(moved.layout()->input() == input);

	auto circuit_copy = transform->circuit();
	check_same_dense_payloads(qsvt_tools::circuit::storage_stats(circuit_copy),
	                          baseline);
	auto adjointed = qsvt_tools::circuit::freeze(
			qsvt_tools::circuit::adjoint(
					qsvt_tools::circuit::share(transform->circuit())),
			transform->circuit().shape());
	REQUIRE(adjointed.has_value());
	check_same_dense_payloads(qsvt_tools::circuit::storage_stats(*adjointed),
	                          baseline);

	auto shifted = qsvt_tools::circuit::freeze(
			qsvt_tools::circuit::shift(
					qsvt_tools::circuit::share(transform->circuit()),
					qsvt_tools::circuit::QubitOffset{1}),
			qsvt_tools::circuit::RegisterShape{transform->circuit().shape().qubits +
	                                       1U});
	REQUIRE(shifted.has_value());
	check_same_dense_payloads(qsvt_tools::circuit::storage_stats(*shifted),
	                          baseline);

	auto const outer_values =
			std::array{Control{Qubit{transform->circuit().shape().qubits}, true}};
	auto outer = qsvt_tools::circuit::Controls::make(outer_values);
	REQUIRE(outer.has_value());
	auto controlled = qsvt_tools::circuit::freeze(
			qsvt_tools::circuit::control(
					qsvt_tools::circuit::share(transform->circuit()), *outer),
			qsvt_tools::circuit::RegisterShape{transform->circuit().shape().qubits +
	                                       1U});
	REQUIRE(controlled.has_value());
	check_same_dense_payloads(qsvt_tools::circuit::storage_stats(*controlled),
	                          baseline);

	CHECK(transform->layout() == layout);
	CHECK(transform->layout()->input() == input);
	CHECK(moved.layout() == layout);
	CHECK(moved.layout()->input() == input);
}

TEST_CASE(
		"hermitianized query counts and dense storage are degree exact",
		"[qsvt_transforms][typed][gqsvt][hermitianized][recording][storage]") {
	auto encoding = admitted(square_nonhermitian_source());
	auto const source_stats =
			qsvt_tools::circuit::storage_stats(encoding.unitary());
	for (auto const& psi : {std::vector{0.31}, std::vector{0.31, -0.22},
	                        std::vector{0.31, -0.22, 0.47, -0.19}}) {
		auto phi = std::vector<double>(psi.size(), 0.27);
		auto admitted_controls = direct_controls(psi, phi);
		auto transform = qsvt_tools::create_gqsvt_transform(
				encoding, admitted_controls, GQSVTPostselection::Odd,
				GQSVTStrategy::Hermitianized);
		REQUIRE(transform.has_value());
		auto recording = qsvt_tools::circuit::record(transform->circuit());
		REQUIRE(recording.has_value());
		auto const degree = psi.size() - 1U;
		CAPTURE(degree);
		CHECK(std::ranges::count_if(
							recording->instructions(),
							[](auto const& step) {
								return step.gate == "dense_unitary" &&
			                 step.orientation ==
			                     qsvt_tools::gates::Orientation::forward;
							}) ==
		      static_cast<std::ranges::range_difference_t<
							decltype(recording->instructions())>>(degree));
		CHECK(std::ranges::count_if(
							recording->instructions(),
							[](auto const& step) {
								return step.gate == "dense_unitary" &&
			                 step.orientation ==
			                     qsvt_tools::gates::Orientation::adjoint;
							}) ==
		      static_cast<std::ranges::range_difference_t<
							decltype(recording->instructions())>>(degree));
		CHECK(std::ranges::count_if(
							recording->instructions(),
							[](auto const& step) { return step.gate == "pauli_x"; }) ==
		      static_cast<std::ranges::range_difference_t<
							decltype(recording->instructions())>>(degree));
		auto const stats = qsvt_tools::circuit::storage_stats(transform->circuit());
		CHECK(stats.unique_unitary_payload_count == (degree == 0U ? 0U : 1U));
		CHECK(stats.unique_unitary_payload_bytes ==
		      (degree == 0U ? 0U : source_stats.unique_unitary_payload_bytes));
	}
}

TEST_CASE("hermitianized GQSVT rejects reduced controls and Task 19 routes",
          "[qsvt_transforms][typed][gqsvt][hermitianized][rejection]") {
	constexpr auto psi = std::array{0.23, -0.41};
	constexpr auto phi = std::array{0.37, -0.29};
	auto sequence =
			qsp_tools::solvers::make_gqsp_control_sequence<double>(psi, phi);
	REQUIRE(sequence.has_value());
	auto reduced = GQSVTControls::reduced_odd(std::move(*sequence));
	REQUIRE(reduced.has_value());
	auto encoding = admitted(square_nonhermitian_source());

	auto wrong_controls = qsvt_tools::create_gqsvt_transform(
			encoding, *reduced, GQSVTPostselection::Odd,
			GQSVTStrategy::Hermitianized);
	REQUIRE_FALSE(wrong_controls.has_value());
	CHECK(wrong_controls.error().code ==
	      TransformBuildErrorCode::invalid_route_contract);

	auto multiplication = qsvt_tools::create_gqsvt_transform(
			encoding, controls(), GQSVTPostselection::None,
			GQSVTStrategy::Multiplication);
	REQUIRE_FALSE(multiplication.has_value());
	CHECK(multiplication.error().code ==
	      TransformBuildErrorCode::invalid_route_contract);
}
