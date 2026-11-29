#include <qsvt.hpp>

#include <circuit/recording.hpp>
#include <circuit/stats.hpp>
#include <encoding/block_encoding.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstdint>
#include <Eigen/Core>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace {

using qsp_tools::solvers::GQSPControlSequence;
using qsvt_tools::GQSVTControls;
using qsvt_tools::GQSVTParity;
using qsvt_tools::GQSVTPostselection;
using qsvt_tools::GQSVTStrategy;
using qsvt_tools::SourceQueryCounts;
using qsvt_tools::TransformBuildErrorCode;
using qsvt_tools::block_encoding::BlockEncoding;
using qsvt_tools::circuit::Control;
using qsvt_tools::circuit::Qubit;
using qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit;

auto distinct_projector_source(double alpha = 1.0)
		-> BlockEncoding<Eigen::MatrixXcd> {
	auto constexpr inv_sqrt_two = 0.707106781186547524400844362104849039;
	auto left = Eigen::MatrixXcd::Zero(2, 1).eval();
	left(0, 0) = inv_sqrt_two;
	left(1, 0) = inv_sqrt_two;
	auto right = Eigen::MatrixXcd::Zero(2, 1).eval();
	right(0, 0) = inv_sqrt_two;
	right(1, 0) = std::complex<double>{0.0, inv_sqrt_two};
	return {.U = Eigen::Matrix2cd::Identity(),
	        .PiL = std::move(left),
	        .PiR = std::move(right),
	        .alpha = alpha};
}

auto admitted_source(double alpha = 1.0) -> ProjectedUnitaryEncodingCircuit {
	auto result = qsvt_tools::encoding::from_block_encoding(
			distinct_projector_source(alpha));
	REQUIRE(result.has_value());
	return std::move(*result);
}

auto q_equals_t_sequence() -> GQSPControlSequence<double> {
	return {
			.gates = {Eigen::Matrix2cd::Identity(), Eigen::Matrix2cd::Identity()}};
}

auto degree_zero_sequence() -> GQSPControlSequence<double> {
	return {.gates = {(Eigen::Matrix2cd{} << 0.0, -1.0, 1.0, 0.0).finished()}};
}

auto identity_sequence(std::size_t degree) -> GQSPControlSequence<double> {
	return {.gates = std::vector<Eigen::Matrix2cd>(degree + 1U,
	                                               Eigen::Matrix2cd::Identity())};
}

auto reduced_controls(GQSVTParity parity) -> GQSVTControls {
	auto admitted = parity == GQSVTParity::Odd
	                    ? GQSVTControls::reduced_odd(q_equals_t_sequence())
	                    : GQSVTControls::reduced_even(q_equals_t_sequence());
	REQUIRE(admitted.has_value());
	return std::move(*admitted);
}

auto direct_controls() -> GQSVTControls {
	auto admitted = GQSVTControls::direct(q_equals_t_sequence());
	REQUIRE(admitted.has_value());
	return std::move(*admitted);
}

auto expected_controls(std::initializer_list<Control> values)
		-> std::vector<Control> {
	return {values};
}

static_assert(requires(qsvt_tools::GQSVTTransform const& transform) {
	{ transform.degree() } noexcept -> std::same_as<std::size_t>;
	{ transform.source_queries() } noexcept -> std::same_as<SourceQueryCounts>;
});

}  // namespace

TEST_CASE("reduced controls select the multiplication route",
          "[qsvt_transforms][gqsvt][multiplication][route]") {
	auto encoding = admitted_source(1.75);

	for (auto const parity : {GQSVTParity::Odd, GQSVTParity::Even}) {
		auto controls = reduced_controls(parity);
		auto const request = parity == GQSVTParity::Odd ? GQSVTPostselection::Odd
		                                                : GQSVTPostselection::Even;
		for (auto const strategy :
		     {GQSVTStrategy::Multiplication, GQSVTStrategy::Auto}) {
			CAPTURE(static_cast<int>(parity), static_cast<int>(strategy));
			auto transform = qsvt_tools::create_gqsvt_transform(encoding, controls,
			                                                    request, strategy);
			REQUIRE(transform.has_value());
			CHECK(transform->route() == GQSVTStrategy::Multiplication);
			CHECK(transform->parity() == parity);
			CHECK(transform->normalization() == 1.75);
			CHECK(transform->circuit().shape().qubits == encoding.num_qubits() + 2U);
			CHECK(transform->postselection().requested() == request);
			CHECK(transform->postselection().input() == transform->layout()->input());
			CHECK(transform->postselection().output() ==
			      transform->layout()->output());
		}
	}
}

TEST_CASE("multiplication publishes exact even and staged odd layouts",
          "[qsvt_transforms][gqsvt][multiplication][layout]") {
	auto encoding = admitted_source();
	auto even_controls = reduced_controls(GQSVTParity::Even);
	auto odd_controls = reduced_controls(GQSVTParity::Odd);
	auto even = qsvt_tools::create_gqsvt_transform(encoding, even_controls,
	                                               GQSVTPostselection::Even,
	                                               GQSVTStrategy::Multiplication);
	auto odd = qsvt_tools::create_gqsvt_transform(encoding, odd_controls,
	                                              GQSVTPostselection::Odd,
	                                              GQSVTStrategy::Multiplication);
	REQUIRE(even.has_value());
	REQUIRE(odd.has_value());

	REQUIRE(even->layout()->output().has_value());
	CHECK(even->layout()->input() == *even->layout()->output());
	CHECK_FALSE(even->postselection().continuation().has_value());

	REQUIRE(odd->layout()->output().has_value());
	REQUIRE(odd->postselection().continuation().has_value());
	CHECK(odd->postselection().input() ==
	      odd->postselection().continuation()->layout());
	CHECK(odd->postselection().continuation()->circuit().shape().qubits ==
	      encoding.num_qubits() + 2U);
	CHECK(odd->postselection().input()->isometry() ==
	      encoding.right().isometry());
	CHECK((*odd->postselection().output())->isometry() ==
	      encoding.left().isometry());
}

TEST_CASE("multiplication walk retains the exact structural product order",
          "[qsvt_transforms][gqsvt][multiplication][recording][storage]") {
	auto encoding = admitted_source();
	auto controls = reduced_controls(GQSVTParity::Odd);
	auto transform = qsvt_tools::create_gqsvt_transform(
			encoding, controls, GQSVTPostselection::Odd,
			GQSVTStrategy::Multiplication);
	REQUIRE(transform.has_value());

	auto recording = qsvt_tools::circuit::record(transform->circuit());
	REQUIRE(recording.has_value());
	REQUIRE(recording->instructions().size() == 10U);
	auto const leaves = recording->instructions().subspan(2U, 7U);

	CHECK(leaves[0].gate == "dense_unitary");
	CHECK(leaves[0].orientation == qsvt_tools::gates::Orientation::forward);
	CHECK(leaves[0].targets == std::vector{Qubit{2U}});
	CHECK(leaves[0].controls == expected_controls({Control{Qubit{0U}, false}}));
	CHECK(leaves[1].gate == "hadamard");
	CHECK(leaves[1].targets == std::vector{Qubit{1U}});
	CHECK(leaves[1].controls == expected_controls({Control{Qubit{0U}, false}}));
	CHECK(leaves[2].gate == "projector_reflection");
	CHECK(leaves[2].targets == std::vector{Qubit{2U}});
	CHECK(leaves[2].controls == expected_controls({Control{Qubit{0U}, false},
	                                               Control{Qubit{1U}, true}}));
	CHECK(leaves[3].gate == "hadamard");
	CHECK(leaves[3].targets == std::vector{Qubit{1U}});
	CHECK(leaves[3].controls == expected_controls({Control{Qubit{0U}, false}}));
	CHECK(leaves[4].gate == "dense_unitary");
	CHECK(leaves[4].orientation == qsvt_tools::gates::Orientation::adjoint);
	CHECK(leaves[4].targets == std::vector{Qubit{2U}});
	CHECK(leaves[4].controls == expected_controls({Control{Qubit{0U}, false}}));
	CHECK(leaves[5].gate == "pauli_z");
	CHECK(leaves[5].targets == std::vector{Qubit{1U}});
	CHECK(leaves[5].controls == expected_controls({Control{Qubit{0U}, false}}));
	CHECK(leaves[6].gate == "projector_reflection");
	CHECK(leaves[6].targets == std::vector{Qubit{2U}});
	CHECK(leaves[6].controls == expected_controls({Control{Qubit{0U}, false},
	                                               Control{Qubit{1U}, false}}));

	CHECK(leaves[0].payload_keys == leaves[4].payload_keys);
	CHECK(leaves[2].payload_keys != leaves[6].payload_keys);
	REQUIRE(transform->postselection().continuation().has_value());
	auto continuation = qsvt_tools::circuit::record(
			transform->postselection().continuation()->circuit());
	REQUIRE(continuation.has_value());
	REQUIRE(continuation->instructions().size() == 1U);
	CHECK(continuation->instructions().front().gate == "dense_unitary");
	CHECK(continuation->instructions().front().orientation ==
	      qsvt_tools::gates::Orientation::forward);
	CHECK(continuation->instructions().front().payload_keys ==
	      leaves[0].payload_keys);

	auto const main_stats =
			qsvt_tools::circuit::storage_stats(transform->circuit());
	auto const source_stats =
			qsvt_tools::circuit::storage_stats(encoding.unitary());
	CHECK(main_stats.unique_unitary_payload_count == 1U);
	CHECK(main_stats.unique_unitary_payload_bytes ==
	      source_stats.unique_unitary_payload_bytes);
	CHECK(main_stats.unique_dense_projector_payload_count == 0U);
}

TEST_CASE("multiplication publishes exact reduced degree and source queries",
          "[qsvt_transforms][gqsvt][multiplication][queries]") {
	auto encoding = admitted_source();
	for (auto const degree :
	     {std::size_t{0U}, std::size_t{1U}, std::size_t{2U}}) {
		auto sequence =
				degree == 0U ? degree_zero_sequence() : identity_sequence(degree);
		for (auto const parity : {GQSVTParity::Even, GQSVTParity::Odd}) {
			auto admitted = parity == GQSVTParity::Even
			                    ? GQSVTControls::reduced_even(sequence)
			                    : GQSVTControls::reduced_odd(sequence);
			REQUIRE(admitted.has_value());
			auto const request = parity == GQSVTParity::Even
			                         ? GQSVTPostselection::Even
			                         : GQSVTPostselection::Odd;
			auto transform = qsvt_tools::create_gqsvt_transform(
					encoding, *admitted, request, GQSVTStrategy::Multiplication);
			REQUIRE(transform.has_value());
			CAPTURE(degree, static_cast<int>(parity));
			CHECK(transform->degree() == degree);
			auto const expected = SourceQueryCounts{
					.forward = degree + (parity == GQSVTParity::Odd ? 1U : 0U),
					.adjoint = degree,
			};
			CHECK(transform->source_queries() == expected);
			CHECK(transform->source_queries().total() ==
			      expected.forward + expected.adjoint);
		}
	}
}

TEST_CASE("multiplication rejects incompatible control and route contracts",
          "[qsvt_transforms][gqsvt][multiplication][rejection]") {
	auto encoding = admitted_source();
	auto odd = reduced_controls(GQSVTParity::Odd);
	auto even = reduced_controls(GQSVTParity::Even);
	auto direct = direct_controls();

	auto require_route_rejection = [&](GQSVTControls const& controls,
	                                   GQSVTPostselection request,
	                                   GQSVTStrategy strategy) {
		auto result = qsvt_tools::create_gqsvt_transform(encoding, controls,
		                                                 request, strategy);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code ==
		      TransformBuildErrorCode::invalid_route_contract);
	};

	require_route_rejection(direct, GQSVTPostselection::Odd,
	                        GQSVTStrategy::Multiplication);
	require_route_rejection(odd, GQSVTPostselection::None,
	                        GQSVTStrategy::Multiplication);
	require_route_rejection(odd, GQSVTPostselection::Even,
	                        GQSVTStrategy::Multiplication);
	require_route_rejection(even, GQSVTPostselection::Odd,
	                        GQSVTStrategy::Multiplication);
	require_route_rejection(odd, GQSVTPostselection::Odd,
	                        GQSVTStrategy::DirectHermitian);
	require_route_rejection(even, GQSVTPostselection::Even,
	                        GQSVTStrategy::Hermitianized);
	require_route_rejection(odd, GQSVTPostselection::Odd,
	                        static_cast<GQSVTStrategy>(255U));
}
