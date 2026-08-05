#include "gqsvt_multiplication.hpp"

#include "gqsvt_factory_access.hpp"

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <gates/gates.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <limits>
#include <memory>
#include <numbers>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace qsvt_tools::detail {
namespace {

using ProjectedEncoding = encoding::ProjectedUnitaryEncodingCircuit;
using TransformResult = std::expected<GQSVTTransform, TransformBuildError>;

auto error(TransformBuildErrorCode code, std::string detail)
		-> TransformBuildError {
	return {.code = code, .cause = std::monostate{}, .detail = std::move(detail)};
}

auto error(circuit::BuildError cause, std::string detail)
		-> TransformBuildError {
	return {.code = TransformBuildErrorCode::circuit_build_failed,
	        .cause = cause,
	        .detail = std::move(detail)};
}

auto error(circuit::FreezeError cause, std::string detail)
		-> TransformBuildError {
	return {.code = TransformBuildErrorCode::circuit_freeze_failed,
	        .cause = std::move(cause),
	        .detail = std::move(detail)};
}

auto validate_subspace(encoding::ProjectedSubspace const& subspace,
                       std::uint32_t num_qubits)
		-> std::expected<void, TransformBuildError> {
	auto const& layout = subspace.layout();
	if (!layout || !layout->isometry() || !subspace.projector()) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_encoding,
				"multiplication GQSVT subspace contains an empty immutable handle")};
	}
	if (!layout->ancillas().empty()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_route_contract,
		          "multiplication GQSVT requires unconditional source subspaces")};
	}
	auto const query = layout->query();
	if (query.empty() ||
	    query.size() >= std::numeric_limits<std::size_t>::digits ||
	    std::ranges::any_of(query, [num_qubits](circuit::Qubit qubit) {
				return qubit.value >= num_qubits;
			})) {
		return std::unexpected{error(TransformBuildErrorCode::invalid_encoding,
		                             "multiplication GQSVT query layout is empty, "
		                             "out of range, or too large")};
	}
	auto sorted = std::vector<circuit::Qubit>{query.begin(), query.end()};
	std::ranges::sort(sorted, {}, &circuit::Qubit::value);
	if (std::ranges::adjacent_find(sorted) != sorted.end()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "multiplication GQSVT query layout contains duplicate qubits")};
	}
	auto const dimension = std::size_t{1} << query.size();
	auto const& isometry = layout->isometry()->value();
	if (isometry.rows() != static_cast<Eigen::Index>(dimension) ||
	    isometry.cols() <= 0 || isometry.cols() > isometry.rows()) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_encoding,
				"multiplication GQSVT isometry dimensions do not match its query")};
	}
	return {};
}

auto validate_encoding(ProjectedEncoding const& encoding)
		-> std::expected<void, TransformBuildError> {
	if (!std::isfinite(encoding.alpha()) || encoding.alpha() <= 0.0 ||
	    !std::isfinite(encoding.alpha() * encoding.alpha()) ||
	    encoding.num_qubits() == 0U || encoding.unitary().empty() ||
	    encoding.unitary().shape().qubits != encoding.num_qubits()) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_encoding,
				"multiplication GQSVT encoding has inconsistent oracle metadata")};
	}
	if (encoding.num_qubits() > std::numeric_limits<std::uint32_t>::max() - 2U) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_layout,
				"multiplication GQSVT ancillas overflow the physical register size")};
	}
	if (auto valid = validate_subspace(encoding.left(), encoding.num_qubits());
	    !valid) {
		return valid;
	}
	if (auto valid = validate_subspace(encoding.right(), encoding.num_qubits());
	    !valid) {
		return valid;
	}
	if (!std::ranges::equal(encoding.left().query(), encoding.right().query())) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_layout,
		          "multiplication GQSVT requires identical source query layouts")};
	}
	return {};
}

auto shifted_query(encoding::ProjectedSubspace const& subspace)
		-> std::expected<std::vector<circuit::Qubit>, TransformBuildError> {
	if (std::ranges::any_of(subspace.query(), [](circuit::Qubit qubit) {
				return qubit.value > std::numeric_limits<std::uint32_t>::max() - 2U;
			})) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_layout,
		          "multiplication GQSVT source-query shift overflows a qubit")};
	}
	auto result = std::vector<circuit::Qubit>{};
	result.reserve(subspace.query().size());
	std::ranges::transform(
			subspace.query(), std::back_inserter(result),
			[](circuit::Qubit qubit) { return circuit::Qubit{qubit.value + 2U}; });
	return result;
}

template <std::size_t N>
auto controls(std::array<circuit::Control, N> const& values)
		-> std::expected<circuit::Controls, TransformBuildError> {
	auto result = circuit::Controls::make(values);
	if (!result) {
		return std::unexpected{error(
				result.error(), "multiplication GQSVT control construction failed")};
	}
	return std::move(*result);
}

auto rotation(GQSVTControlFactor const& factor) {
	return circuit::gate(gates::GQSVTRotation{
			circuit::Qubit{0U}, circuit::Radians{factor.theta},
			circuit::Radians{factor.phi}, circuit::Radians{factor.lambda}});
}

auto physical_indices(std::size_t control_count) -> std::vector<std::size_t> {
	auto result = std::vector<std::size_t>{};
	if (control_count <= 1U) {
		return result;
	}
	result.reserve(control_count - 1U);
	for (auto index = control_count - 1U; index-- > 0U;) {
		result.push_back(index);
	}
	return result;
}

auto multiplication_guarantee(ProjectedEncoding const& encoding)
		-> analysis::BlockEncodingGuarantee {
	auto result = encoding.source_guarantee();
	result.provenance = "multiplication-gqsvt(" + result.provenance + ")";
	result.validation.finite_matrices = true;
	result.validation.power_of_two_dimensions = true;
	result.validation.unitary_controls = true;
	result.validation.controls_disjoint = true;
	result.validation.normalized_isometries = true;
	result.validation.route_contract = true;
	result.validation.postselection_layout = true;
	result.validation.polynomial_has_required_parity = false;
	result.validation.qsvt_bounded = false;
	result.validation.reference_contractive = false;
	result.validation.encoding_contractive = true;
	result.validation.assumptions.emplace_back(
			"admitted reduced Ni controls define q on the product encoding");
	result.validation.assumptions.emplace_back(
			"generalized multiplication propagation is uncertified");
	result.validation.provenance.emplace_back(
			"Suenderhauf Eqs. (B20)--(B24), (C27)--(C32)");
	return result;
}

}  // namespace

auto build_multiplication_gqsvt_transform(
		ProjectedEncoding const& encoding,
		GQSVTControls const& admitted_controls,
		GQSVTPostselection postselection) -> TransformResult {
	if (auto valid = validate_encoding(encoding); !valid) {
		return std::unexpected(valid.error());
	}
	if (admitted_controls.kind() != GQSVTControlKind::Reduced ||
	    (admitted_controls.parity() != GQSVTParity::Odd &&
	     admitted_controls.parity() != GQSVTParity::Even)) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_route_contract,
		          "multiplication GQSVT requires reduced odd or even controls")};
	}
	auto const required = admitted_controls.parity() == GQSVTParity::Odd
	                          ? GQSVTPostselection::Odd
	                          : GQSVTPostselection::Even;
	if (postselection != required) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_route_contract,
				"multiplication GQSVT parity must match its postselection request")};
	}

	auto const shape = circuit::RegisterShape{encoding.num_qubits() + 2U};
	auto const factors = admitted_controls.factors();
	auto const& final = factors.back();
	if (!final.prepend_target_upper_left ||
	    std::ranges::any_of(factors.first(factors.size() - 1U),
	                        &GQSVTControlFactor::prepend_target_upper_left)) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_phase_sequence,
		          "admitted reduced controls have inconsistent final-K metadata")};
	}

	constexpr auto response_values =
			std::array{circuit::Control{circuit::Qubit{0U}, false}};
	constexpr auto response_flag_zero_values = std::array{
			circuit::Control{circuit::Qubit{0U}, false},
			circuit::Control{circuit::Qubit{1U}, false},
	};
	constexpr auto response_flag_one_values = std::array{
			circuit::Control{circuit::Qubit{0U}, false},
			circuit::Control{circuit::Qubit{1U}, true},
	};
	auto response = controls(response_values);
	auto response_flag_zero = controls(response_flag_zero_values);
	auto response_flag_one = controls(response_flag_one_values);
	if (!response)
		return std::unexpected(response.error());
	if (!response_flag_zero)
		return std::unexpected(response_flag_zero.error());
	if (!response_flag_one)
		return std::unexpected(response_flag_one.error());

	auto source = circuit::share(encoding.unitary());
	auto left_reflection =
			circuit::share(circuit::gate(gates::ProjectorReflection{
					std::vector<circuit::Qubit>{encoding.left().query().begin(),
	                                    encoding.left().query().end()},
					encoding.left().projector()}));
	auto right_reflection =
			circuit::share(circuit::gate(gates::ProjectorReflection{
					std::vector<circuit::Qubit>{encoding.right().query().begin(),
	                                    encoding.right().query().end()},
					encoding.right().projector()}));
	auto indices = physical_indices(factors.size());
	auto rounds =
			indices | std::views::transform([&](std::size_t index) {
				return circuit::sequence(
						circuit::control(circuit::shift(source, circuit::QubitOffset{2}),
		                         *response),
						circuit::control(circuit::gate(gates::Hadamard{circuit::Qubit{1U}}),
		                         *response),
						circuit::control(
								circuit::shift(left_reflection, circuit::QubitOffset{2}),
								*response_flag_one),
						circuit::control(circuit::gate(gates::Hadamard{circuit::Qubit{1U}}),
		                         *response),
						circuit::control(circuit::shift(circuit::adjoint(source),
		                                        circuit::QubitOffset{2}),
		                         *response),
						circuit::control(circuit::gate(gates::PauliZ{circuit::Qubit{1U}}),
		                         *response),
						circuit::control(
								circuit::shift(right_reflection, circuit::QubitOffset{2}),
								*response_flag_zero),
						rotation(factors[index]));
			});
	constexpr auto k = GQSVTControlFactor{
			.theta = std::numbers::pi / 2.0,
			.phi = std::numbers::pi,
			.lambda = 0.0,
			.prepend_target_upper_left = false,
	};
	auto core = circuit::freeze(circuit::sequence(rotation(k), rotation(final),
	                                              circuit::sequence(rounds)),
	                            shape);
	if (!core) {
		return std::unexpected{
				error(core.error(), "multiplication GQSVT core freezing failed")};
	}
	auto shifted = shifted_query(encoding.right());
	if (!shifted) {
		return std::unexpected(shifted.error());
	}
	constexpr auto ancilla_values = std::array{
			circuit::Control{circuit::Qubit{0U}, false},
			circuit::Control{circuit::Qubit{1U}, false},
	};
	auto ancillas = circuit::Controls::make(ancilla_values);
	if (!ancillas) {
		return std::unexpected{
				error(ancillas.error(), "multiplication layout controls failed")};
	}
	auto right = GQSVTFactoryAccess::logical_layout(*ancillas, *shifted,
	                                                encoding.right().isometry(),
	                                                encoding.right().projector());
	auto left = GQSVTFactoryAccess::logical_layout(*ancillas, *shifted,
	                                               encoding.left().isometry(),
	                                               encoding.left().projector());
	auto output = admitted_controls.parity() == GQSVTParity::Even ? right : left;
	auto layout = GQSVTFactoryAccess::layout(*shifted, right, output);

	auto continuation = std::optional<PostselectionContinuation>{};
	if (admitted_controls.parity() == GQSVTParity::Odd) {
		auto continuation_circuit =
				circuit::freeze(circuit::shift(circuit::share(encoding.unitary()),
		                                   circuit::QubitOffset{2}),
		                    shape);
		if (!continuation_circuit) {
			return std::unexpected{
					error(continuation_circuit.error(),
			          "multiplication continuation freezing failed")};
		}
		continuation = GQSVTFactoryAccess::continuation(
				right, std::move(*continuation_circuit));
	}
	return GQSVTFactoryAccess::transform(
			std::move(*core), std::move(layout), GQSVTStrategy::Multiplication,
			admitted_controls.parity(), encoding.alpha(), factors.size() - 1U,
			SourceQueryCounts{
					.forward = factors.size() - 1U +
	                   (admitted_controls.parity() == GQSVTParity::Odd ? 1U : 0U),
					.adjoint = factors.size() - 1U,
			},
			postselection, multiplication_guarantee(encoding),
			std::move(continuation));
}

}  // namespace qsvt_tools::detail
