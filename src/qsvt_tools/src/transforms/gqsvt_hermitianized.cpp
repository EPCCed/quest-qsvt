#include "gqsvt_hermitianized.hpp"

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
#include <optional>
#include <ranges>
#include <string>
#include <type_traits>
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

auto projector_dimension(circuit::Projector const& projector)
		-> std::optional<std::size_t> {
	return std::visit(
			[](auto const& value) -> std::optional<std::size_t> {
				using value_type = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<value_type, circuit::CoordinateProjector>) {
					return value.dimension;
				} else if constexpr (std::same_as<value_type,
		                                      circuit::IsometryProjector>) {
					return value.isometry ? std::optional{static_cast<std::size_t>(
																			value.isometry->value().rows())}
			                          : std::nullopt;
				} else {
					return value.projector ? std::optional{static_cast<std::size_t>(
																			 value.projector->value().rows())}
			                           : std::nullopt;
				}
			},
			projector);
}

auto validate_subspace(encoding::ProjectedSubspace const& subspace,
                       std::uint32_t num_qubits)
		-> std::expected<void, TransformBuildError> {
	auto const& layout = subspace.layout();
	if (!layout || !layout->isometry() || !subspace.projector()) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_encoding,
				"Hermitianized GQSVT subspace contains an empty immutable handle")};
	}
	if (!layout->ancillas().empty()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_route_contract,
		          "Hermitianized GQSVT requires unconditional source subspaces")};
	}
	auto const query = layout->query();
	if (query.empty() ||
	    query.size() >= std::numeric_limits<std::size_t>::digits ||
	    std::ranges::any_of(query, [num_qubits](circuit::Qubit qubit) {
				return qubit.value >= num_qubits;
			})) {
		return std::unexpected{error(TransformBuildErrorCode::invalid_encoding,
		                             "Hermitianized GQSVT query layout is empty, "
		                             "out of range, or too large")};
	}
	auto sorted = std::vector<circuit::Qubit>{query.begin(), query.end()};
	std::ranges::sort(sorted, {}, &circuit::Qubit::value);
	if (std::ranges::adjacent_find(sorted) != sorted.end()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "Hermitianized GQSVT query layout contains duplicate qubits")};
	}
	auto const dimension = std::size_t{1} << query.size();
	auto const& isometry = layout->isometry()->value();
	auto const projector = projector_dimension(*subspace.projector());
	if (isometry.rows() != static_cast<Eigen::Index>(dimension) ||
	    isometry.cols() <= 0 || isometry.cols() > isometry.rows() || !projector ||
	    *projector != dimension) {
		return std::unexpected{error(TransformBuildErrorCode::invalid_encoding,
		                             "Hermitianized GQSVT projection dimensions do "
		                             "not match the query layout")};
	}
	return {};
}

auto validate_encoding(ProjectedEncoding const& encoding)
		-> std::expected<void, TransformBuildError> {
	if (!std::isfinite(encoding.alpha()) || encoding.alpha() <= 0.0 ||
	    encoding.num_qubits() == 0U || encoding.unitary().empty() ||
	    encoding.unitary().shape().qubits != encoding.num_qubits()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "Hermitianized GQSVT encoding has inconsistent oracle metadata")};
	}
	if (encoding.num_qubits() > std::numeric_limits<std::uint32_t>::max() - 2U) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_layout,
				"Hermitianized GQSVT ancillas overflow the physical register size")};
	}
	if (auto valid = validate_subspace(encoding.left(), encoding.num_qubits());
	    !valid) {
		return valid;
	}
	return validate_subspace(encoding.right(), encoding.num_qubits());
}

template <std::size_t N>
auto controls(std::array<circuit::Control, N> const& values)
		-> std::expected<circuit::Controls, TransformBuildError> {
	auto result = circuit::Controls::make(values);
	if (!result) {
		return std::unexpected{error(
				result.error(), "Hermitianized GQSVT control construction failed")};
	}
	return std::move(*result);
}

auto shifted_query(encoding::ProjectedSubspace const& subspace)
		-> std::expected<std::vector<circuit::Qubit>, TransformBuildError> {
	if (std::ranges::any_of(subspace.query(), [](circuit::Qubit qubit) {
				return qubit.value > std::numeric_limits<std::uint32_t>::max() - 2U;
			})) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_layout,
		          "Hermitianized GQSVT source-query shift overflows a qubit")};
	}
	auto result = std::vector<circuit::Qubit>{};
	result.reserve(subspace.query().size());
	std::ranges::transform(
			subspace.query(), std::back_inserter(result),
			[](circuit::Qubit qubit) { return circuit::Qubit{qubit.value + 2U}; });
	return result;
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

auto hermitianized_guarantee(ProjectedEncoding const& encoding)
		-> analysis::BlockEncodingGuarantee {
	auto result = encoding.source_guarantee();
	result.provenance = "hermitianization(" + result.provenance + ")";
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
			"admitted direct Ni controls define the requested generalized response");
	result.validation.assumptions.emplace_back(
			"no independent target-polynomial certificate was supplied");
	result.validation.provenance.emplace_back(
			"Suenderhauf Eqs. (B16)--(B19), (C19)--(C20), (C24)--(C25)");
	return result;
}

auto j_bar_isometry(ProjectedEncoding const& encoding)
		-> std::expected<circuit::IsometryHandle, TransformBuildError> {
	auto const& left = encoding.left().isometry()->value();
	auto const& right = encoding.right().isometry()->value();
	if (left.rows() != right.rows()) {
		return std::unexpected{error(TransformBuildErrorCode::invalid_layout,
		                             "Hermitianized full-block source isometries "
		                             "have unequal ambient size")};
	}
	auto result =
			Eigen::MatrixXcd::Zero(2 * left.rows(), left.cols() + right.cols())
					.eval();
	result.block(0, 0, left.rows(), left.cols()) = left;
	result.block(left.rows(), left.cols(), right.rows(), right.cols()) = right;
	auto handle = circuit::make_isometry(std::move(result));
	if (!handle) {
		return std::unexpected{
				error(handle.error(),
		          "Hermitianized full-block isometry construction failed")};
	}
	return std::move(*handle);
}

}  // namespace

auto build_hermitianized_gqsvt_transform(ProjectedEncoding const& encoding,
                                         GQSVTControls const& admitted_controls,
                                         GQSVTPostselection postselection)
		-> TransformResult {
	if (auto valid = validate_encoding(encoding); !valid) {
		return std::unexpected(valid.error());
	}
	auto const factors = admitted_controls.factors();
	if (factors.empty()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_phase_sequence,
		          "Hermitianized GQSVT controls are empty")};
	}
	auto const& final = factors.back();
	if (!final.prepend_target_upper_left ||
	    std::ranges::any_of(factors.first(factors.size() - 1U),
	                        &GQSVTControlFactor::prepend_target_upper_left)) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_phase_sequence,
		          "admitted Ni controls have inconsistent final-K metadata")};
	}

	constexpr auto response_value =
			std::array{circuit::Control{circuit::Qubit{0U}, false}};
	constexpr auto h_left_value =
			std::array{circuit::Control{circuit::Qubit{0U}, false}};
	constexpr auto h_right_value =
			std::array{circuit::Control{circuit::Qubit{0U}, true}};
	constexpr auto response_h_left_value =
			std::array{circuit::Control{circuit::Qubit{0U}, false},
	               circuit::Control{circuit::Qubit{1U}, false}};
	constexpr auto response_h_right_value =
			std::array{circuit::Control{circuit::Qubit{0U}, false},
	               circuit::Control{circuit::Qubit{1U}, true}};

	auto response = controls(response_value);
	auto h_left = controls(h_left_value);
	auto h_right = controls(h_right_value);
	auto response_h_left = controls(response_h_left_value);
	auto response_h_right = controls(response_h_right_value);
	if (!response)
		return std::unexpected(response.error());
	if (!h_left)
		return std::unexpected(h_left.error());
	if (!h_right)
		return std::unexpected(h_right.error());
	if (!response_h_left)
		return std::unexpected(response_h_left.error());
	if (!response_h_right)
		return std::unexpected(response_h_right.error());

	// B18 is retained structurally: one shared source payload and a lazy
	// adjoint branch, never a materialized dense barred oracle.
	auto source = circuit::share(encoding.unitary());
	auto barred_expression = circuit::sequence(
			circuit::gate(gates::PauliX{circuit::Qubit{0U}}),
			circuit::control(circuit::shift(source, circuit::QubitOffset{1}),
	                     *h_left),
			circuit::control(
					circuit::shift(circuit::adjoint(source), circuit::QubitOffset{1}),
					*h_right));
	auto barred =
			circuit::freeze(std::move(barred_expression),
	                    circuit::RegisterShape{encoding.num_qubits() + 1U});
	if (!barred) {
		return std::unexpected{
				error(barred.error(), "Hermitianized barred-oracle freezing failed")};
	}
	auto shared_barred = circuit::share(std::move(*barred));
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
						circuit::control(
								circuit::shift(shared_barred, circuit::QubitOffset{1}),
								*response),
						circuit::control(
								circuit::shift(left_reflection, circuit::QubitOffset{2}),
								*response_h_left),
						circuit::control(
								circuit::shift(right_reflection, circuit::QubitOffset{2}),
								*response_h_right),
						rotation(factors[index]));
			});
	auto const k = GQSVTControlFactor{
			.theta = std::numbers::pi / 2.0,
			.phi = std::numbers::pi,
			.lambda = 0.0,
			.prepend_target_upper_left = false,
	};
	auto expression = circuit::sequence(rotation(k), rotation(final),
	                                    circuit::sequence(rounds));
	auto frozen =
			circuit::freeze(std::move(expression),
	                    circuit::RegisterShape{encoding.num_qubits() + 2U});
	if (!frozen) {
		return std::unexpected{
				error(frozen.error(), "Hermitianized GQSVT circuit freezing failed")};
	}

	auto query = shifted_query(encoding.right());
	if (!query)
		return std::unexpected(query.error());
	auto left_layout = GQSVTFactoryAccess::logical_layout(
			*response_h_left, *query, encoding.left().isometry(),
			encoding.left().projector());
	auto right_layout = GQSVTFactoryAccess::logical_layout(
			*response_h_right, *query, encoding.right().isometry(),
			encoding.right().projector());

	auto parity = GQSVTParity::None;
	auto input = right_layout;
	auto output = std::optional<std::shared_ptr<LogicalSubspaceLayout const>>{};
	if (postselection == GQSVTPostselection::Odd) {
		parity = GQSVTParity::Odd;
		output = left_layout;
	} else if (postselection == GQSVTPostselection::Even) {
		parity = GQSVTParity::Even;
		output = right_layout;
	} else {
		auto j_bar = j_bar_isometry(encoding);
		if (!j_bar)
			return std::unexpected(j_bar.error());
		auto full_query = *query;
		full_query.push_back(circuit::Qubit{1U});
		auto j_bar_projector =
				circuit::make_projector(circuit::IsometryProjector{*j_bar});
		if (!j_bar_projector) {
			return std::unexpected{
					error(j_bar_projector.error(),
			          "Hermitianized full-block projector construction failed")};
		}
		input = GQSVTFactoryAccess::logical_layout(*response, std::move(full_query),
		                                           std::move(*j_bar),
		                                           std::move(*j_bar_projector));
	}
	auto layout =
			GQSVTFactoryAccess::layout(*query, std::move(input), std::move(output));
	return GQSVTFactoryAccess::transform(
			std::move(*frozen), std::move(layout), GQSVTStrategy::Hermitianized,
			parity, encoding.alpha(), factors.size() - 1U,
			SourceQueryCounts{
					.forward = factors.size() - 1U,
					.adjoint = factors.size() - 1U,
			},
			postselection, hermitianized_guarantee(encoding));
}

}  // namespace qsvt_tools::detail
