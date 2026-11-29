#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include <gates/registry.hpp>
#include "support/projector_test_support.hpp"

#include <algorithm>
#include <array>
#include <boost/hana/unpack.hpp>
#include <boost/mp11/list.hpp>
#include <boost/mp11/set.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <limits>
#include <memory>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace qsvt_tools::circuit;
using namespace qsvt_tools::gates;

using expected_registry = boost::mp11::mp_list<GQSVTRotation,
                                               PauliX,
                                               PauliY,
                                               PauliZ,
                                               Hadamard,
                                               Phase,
                                               TGate,
                                               RotateX,
                                               RotateY,
                                               RotateZ,
                                               AxisRotation,
                                               Swap,
                                               SqrtSwap,
                                               MultiQubitPhaseFlip,
                                               MultiQubitPhaseShift,
                                               PhaseGadget,
                                               PauliString,
                                               PauliGadget,
                                               DiagonalUnitary,
                                               DenseUnitary,
                                               ProjectorPhase,
                                               ProjectorReflection>;

struct hana_to_mp11 {
	template <class... T>
	constexpr auto operator()(T...) const
			-> boost::mp11::mp_list<typename T::type...> {
		return {};
	}
};

template <class... G>
consteval auto all_final_nonpolymorphic(boost::mp11::mp_list<G...>) -> bool {
	return (std::is_final_v<G> && ...) && (!std::is_polymorphic_v<G> && ...);
}

template <class... G>
consteval auto all_complete(boost::mp11::mp_list<G...>) -> bool {
	return (CompleteGateTraits<G> && ...);
}

template <class G>
concept exposes_controls = requires(G const& gate) { gate.controls(); };

template <class... G>
consteval auto all_control_independent(boost::mp11::mp_list<G...>) -> bool {
	return (!exposes_controls<G> && ...);
}

struct unregistered_gate final {};
struct controlled_dense_unitary final {};
struct isometry_reflection final {};

auto expected_error(BuildErrorCode code,
                    std::array<std::int64_t, 4> context = {},
                    std::uint8_t context_size = 0U) -> BuildError {
	return BuildError{
			.code = code, .context = context, .context_size = context_size};
}

template <class G>
auto validation(G const& gate) -> validation_result {
	return gate_traits<G>::validate(gate);
}

TEST_CASE("Gate records expose immutable fixed and dynamic targets",
          "[circuit][registry]") {
	auto const fixed = Swap{Qubit{9U}, Qubit{2U}};
	STATIC_REQUIRE(
			std::same_as<decltype(fixed.targets()), std::span<Qubit const, 2>>);
	CHECK(std::ranges::equal(fixed.targets(), std::array{Qubit{9U}, Qubit{2U}}));

	auto const input = std::vector{Qubit{8U}, Qubit{1U}, Qubit{4U}};
	auto const dynamic = MultiQubitPhaseFlip{input};
	STATIC_REQUIRE(
			std::same_as<decltype(dynamic.targets()), std::span<Qubit const>>);
	CHECK(std::ranges::equal(dynamic.targets(), input));
}

TEST_CASE("All 22 registered gate records validate through their traits",
          "[circuit][registry]") {
	auto const pauli = make_pauli_word("XY");
	auto const diagonal = make_diagonal(Eigen::VectorXcd::Ones(4));
	auto const unitary = make_unitary(Eigen::MatrixXcd::Identity(4, 4));
	auto const projector = make_projector(
			CoordinateProjector{.dimension = 4, .basis_indices = {0, 3}});
	REQUIRE(pauli);
	REQUIRE(diagonal);
	REQUIRE(unitary);
	REQUIRE(projector);

	auto gates = std::vector<Gate>{};
	gates.emplace_back(
			GQSVTRotation{Qubit{0U}, Radians{0.1}, Radians{0.2}, Radians{0.3}});
	gates.emplace_back(PauliX{Qubit{0U}});
	gates.emplace_back(PauliY{Qubit{0U}});
	gates.emplace_back(PauliZ{Qubit{0U}});
	gates.emplace_back(Hadamard{Qubit{0U}});
	gates.emplace_back(Phase{Qubit{0U}});
	gates.emplace_back(TGate{Qubit{0U}});
	gates.emplace_back(RotateX{Qubit{0U}, Radians{0.1}});
	gates.emplace_back(RotateY{Qubit{0U}, Radians{0.1}});
	gates.emplace_back(RotateZ{Qubit{0U}, Radians{0.1}});
	gates.emplace_back(
			AxisRotation{Qubit{0U}, Radians{0.1}, Eigen::Vector3d::UnitX()});
	gates.emplace_back(Swap{Qubit{0U}, Qubit{1U}});
	gates.emplace_back(SqrtSwap{Qubit{0U}, Qubit{1U}});
	gates.emplace_back(MultiQubitPhaseFlip{{Qubit{0U}, Qubit{1U}}});
	gates.emplace_back(
			MultiQubitPhaseShift{{Qubit{0U}, Qubit{1U}}, Radians{0.1}});
	gates.emplace_back(PhaseGadget{{Qubit{0U}, Qubit{1U}}, Radians{0.1}});
	gates.emplace_back(PauliString{{Qubit{0U}, Qubit{1U}}, pauli.value()});
	gates.emplace_back(
			PauliGadget{{Qubit{0U}, Qubit{1U}}, pauli.value(), Radians{0.1}});
	gates.emplace_back(DiagonalUnitary{{Qubit{0U}, Qubit{1U}}, diagonal.value()});
	gates.emplace_back(DenseUnitary{{Qubit{0U}, Qubit{1U}}, unitary.value()});
	gates.emplace_back(
			ProjectorPhase{{Qubit{0U}, Qubit{1U}}, projector.value(), Radians{0.1}});
	gates.emplace_back(
			ProjectorReflection{{Qubit{0U}, Qubit{1U}}, projector.value()});

	REQUIRE(gates.size() == 22U);
	for (auto const& gate : gates) {
		std::visit(
				[](auto const& value) {
					CAPTURE(gate_traits<std::remove_cvref_t<decltype(value)>>::name);
					CHECK(validation(value));
				},
				gate);
	}
}

TEST_CASE("Gate target validation reports empty and first duplicate targets",
          "[circuit][registry]") {
	auto const empty = MultiQubitPhaseFlip{{}};
	REQUIRE_FALSE(validation(empty));
	CHECK(validation(empty).error() ==
	      expected_error(BuildErrorCode::empty_targets));

	auto const fixed_duplicate = Swap{Qubit{5U}, Qubit{5U}};
	REQUIRE_FALSE(validation(fixed_duplicate));
	CHECK(validation(fixed_duplicate).error() ==
	      expected_error(BuildErrorCode::duplicate_target, {5, 0, 1}, 3U));

	auto const dynamic_duplicate = MultiQubitPhaseShift{
			{Qubit{2U}, Qubit{3U}, Qubit{2U}, Qubit{2U}}, Radians{0.1}};
	REQUIRE_FALSE(validation(dynamic_duplicate));
	CHECK(validation(dynamic_duplicate).error() ==
	      expected_error(BuildErrorCode::duplicate_target, {2, 0, 2}, 3U));
}

TEST_CASE("Gate scalar validation reports exact scalar ordinal",
          "[circuit][registry]") {
	auto const bad = Radians{std::numeric_limits<double>::quiet_NaN()};
	auto const pauli = make_pauli_word("X");
	auto const projector =
			make_projector(CoordinateProjector{.dimension = 2, .basis_indices = {0}});
	REQUIRE(pauli);
	REQUIRE(projector);

	auto cases = std::vector<std::pair<Gate, std::int64_t>>{};
	cases.emplace_back(GQSVTRotation{Qubit{0U}, bad, Radians{0.0}}, 0);
	cases.emplace_back(GQSVTRotation{Qubit{0U}, Radians{0.0}, bad}, 1);
	cases.emplace_back(GQSVTRotation{Qubit{0U}, Radians{0.0}, Radians{0.0}, bad},
	                   2);
	cases.emplace_back(RotateX{Qubit{0U}, bad}, 0);
	cases.emplace_back(RotateY{Qubit{0U}, bad}, 0);
	cases.emplace_back(RotateZ{Qubit{0U}, bad}, 0);
	cases.emplace_back(AxisRotation{Qubit{0U}, bad, Eigen::Vector3d::UnitX()}, 0);
	cases.emplace_back(MultiQubitPhaseShift{{Qubit{0U}}, bad}, 0);
	cases.emplace_back(PhaseGadget{{Qubit{0U}}, bad}, 0);
	cases.emplace_back(PauliGadget{{Qubit{0U}}, pauli.value(), bad}, 0);
	cases.emplace_back(ProjectorPhase{{Qubit{0U}}, projector.value(), bad}, 0);

	for (auto const& [gate, ordinal] : cases) {
		std::visit(
				[ordinal](auto const& value) {
					auto const result = validation(value);
					REQUIRE_FALSE(result);
					CHECK(result.error() ==
			          expected_error(BuildErrorCode::nonfinite_parameter, {ordinal},
			                         1U));
				},
				gate);
	}

	for (auto const component : {0, 1, 2}) {
		Eigen::Vector3d axis = Eigen::Vector3d::UnitX();
		axis(component) = std::numeric_limits<double>::infinity();
		auto const result =
				validation(AxisRotation{Qubit{0U}, Radians{0.1}, std::move(axis)});
		REQUIRE_FALSE(result);
		CHECK(result.error() == expected_error(BuildErrorCode::nonfinite_parameter,
		                                       {component + 1}, 1U));
	}

	auto const nonunit =
			validation(AxisRotation{Qubit{0U}, Radians{0.1}, {2.0, 0.0, 0.0}});
	REQUIRE_FALSE(nonunit);
	CHECK(nonunit.error() == expected_error(BuildErrorCode::invalid_axis));

	auto const maximum = std::numeric_limits<double>::max();
	auto const overflowing_norm = validation(
			AxisRotation{Qubit{0U}, Radians{0.1}, {maximum, maximum, maximum}});
	REQUIRE_FALSE(overflowing_norm);
	CHECK(overflowing_norm.error() ==
	      expected_error(BuildErrorCode::invalid_axis));
}

TEST_CASE("Payload gates validate null handles and target dimensions",
          "[circuit][registry]") {
	auto const null_pauli = validation(PauliString{{Qubit{0U}}, {}});
	REQUIRE_FALSE(null_pauli);
	CHECK(null_pauli.error() ==
	      expected_error(BuildErrorCode::invalid_payload, {0}, 1U));
	auto const null_diagonal = validation(DiagonalUnitary{{Qubit{0U}}, {}});
	REQUIRE_FALSE(null_diagonal);
	CHECK(null_diagonal.error() ==
	      expected_error(BuildErrorCode::invalid_payload, {0}, 1U));
	auto const null_unitary = validation(DenseUnitary{{Qubit{0U}}, {}});
	REQUIRE_FALSE(null_unitary);
	CHECK(null_unitary.error() ==
	      expected_error(BuildErrorCode::invalid_payload, {0}, 1U));
	auto const null_projector = validation(ProjectorReflection{{Qubit{0U}}, {}});
	REQUIRE_FALSE(null_projector);
	CHECK(null_projector.error() ==
	      expected_error(BuildErrorCode::invalid_payload, {0}, 1U));

	auto const pauli = make_pauli_word("XY");
	auto const diagonal = make_diagonal(Eigen::VectorXcd::Ones(4));
	auto const unitary = make_unitary(Eigen::MatrixXcd::Identity(4, 4));
	auto const projector =
			make_projector(CoordinateProjector{.dimension = 4, .basis_indices = {0}});
	REQUIRE(pauli);
	REQUIRE(diagonal);
	REQUIRE(unitary);
	REQUIRE(projector);

	auto const pauli_mismatch =
			validation(PauliString{{Qubit{0U}}, pauli.value()});
	REQUIRE_FALSE(pauli_mismatch);
	CHECK(pauli_mismatch.error() ==
	      expected_error(BuildErrorCode::invalid_pauli_word, {2, 1}, 2U));
	auto const diagonal_mismatch =
			validation(DiagonalUnitary{{Qubit{0U}}, diagonal.value()});
	REQUIRE_FALSE(diagonal_mismatch);
	CHECK(diagonal_mismatch.error() ==
	      expected_error(BuildErrorCode::invalid_matrix_dimension, {2, 4}, 2U));
	auto const unitary_mismatch =
			validation(DenseUnitary{{Qubit{0U}}, unitary.value()});
	REQUIRE_FALSE(unitary_mismatch);
	CHECK(unitary_mismatch.error() ==
	      expected_error(BuildErrorCode::invalid_matrix_dimension, {2, 4}, 2U));
	auto const projector_mismatch =
			validation(ProjectorReflection{{Qubit{0U}}, projector.value()});
	REQUIRE_FALSE(projector_mismatch);
	CHECK(projector_mismatch.error() ==
	      expected_error(BuildErrorCode::invalid_projector, {6, 2, 4}, 3U));
}

TEST_CASE("Gate validation reports dimension before projector details",
          "[circuit][registry]") {
	auto const malformed = qsvt_tools::circuit::testing::make_projector_unchecked(
			CoordinateProjector{.dimension = 4, .basis_indices = {7}});
	auto const result =
			validation(ProjectorReflection{{Qubit{0U}}, std::move(malformed)});
	REQUIRE_FALSE(result);
	CHECK(result.error() ==
	      expected_error(BuildErrorCode::invalid_projector, {6, 2, 4}, 3U));
}

TEST_CASE("Adjoint rules canonicalize or toggle orientation exactly",
          "[circuit][registry]") {
	STATIC_REQUIRE(gate_traits<PauliX>::adjoint_orientation(
										 Orientation::forward) == Orientation::forward);
	STATIC_REQUIRE(gate_traits<PauliString>::adjoint_orientation(
										 Orientation::adjoint) == Orientation::forward);
	STATIC_REQUIRE(gate_traits<ProjectorReflection>::adjoint_orientation(
										 Orientation::adjoint) == Orientation::forward);
	STATIC_REQUIRE(gate_traits<ProjectorReflection>::adjoint_orientation(
										 Orientation::forward) == Orientation::adjoint);
	STATIC_REQUIRE(gate_traits<RotateX>::adjoint_orientation(
										 Orientation::forward) == Orientation::adjoint);
	STATIC_REQUIRE(gate_traits<RotateX>::adjoint_orientation(
										 Orientation::adjoint) == Orientation::forward);
	STATIC_REQUIRE(gate_traits<DenseUnitary>::adjoint_orientation(
										 Orientation::forward) == Orientation::adjoint);
}

}  // namespace
