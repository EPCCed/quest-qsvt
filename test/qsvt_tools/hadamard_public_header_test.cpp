#include <hadamard.hpp>

#include <backend/quest_executor.hpp>
#include <gqsvt.hpp>
#include <standard_qsvt.hpp>

#include <array>
#include <concepts>
#include <expected>
#include <type_traits>
#include <utility>
#include <vector>

namespace hadamard = qsvt_tools::hadamard;

static_assert(
		std::same_as<
				decltype(hadamard::prepare_overlap(
						std::declval<qsvt_tools::backend::quest::QuESTExecutor const&>(),
						std::declval<qsvt_tools::circuit::UnitaryCircuit const&>(),
						std::declval<hadamard::OverlapStates const&>(),
						std::declval<hadamard::OverlapOptions const&>())),
				std::expected<hadamard::PreparedOverlap, hadamard::HadamardError>>);

static_assert(
		std::same_as<
				decltype(hadamard::prepare_overlap(
						std::declval<qsvt_tools::backend::quest::QuESTExecutor const&>(),
						std::declval<qsvt_tools::QSVTTransform const&>(),
						std::declval<hadamard::OverlapStates const&>(),
						std::declval<hadamard::OverlapOptions const&>())),
				std::expected<hadamard::PreparedOverlap, hadamard::HadamardError>>);

static_assert(
		std::same_as<
				decltype(hadamard::prepare_overlap(
						std::declval<qsvt_tools::backend::quest::QuESTExecutor const&>(),
						std::declval<qsvt_tools::GQSVTTransform const&>(),
						std::declval<hadamard::OverlapStates const&>(),
						std::declval<hadamard::OverlapOptions const&>())),
				std::expected<hadamard::PreparedOverlap, hadamard::HadamardError>>);

using Executor = qsvt_tools::backend::quest::QuESTExecutor;
using States = hadamard::OverlapStates;
using Options = hadamard::OverlapOptions;
using PreparedResult =
		std::expected<hadamard::PreparedOverlap, hadamard::HadamardError>;
using OverlapResult =
		std::expected<hadamard::OverlapResult, hadamard::HadamardError>;

auto observe_twice(Executor const& executor,
                   qsvt_tools::circuit::UnitaryCircuit const& transform,
                   hadamard::OverlapStates const& states,
                   hadamard::OverlapOptions const& options)
		-> std::expected<std::array<hadamard::OverlapResult, 2>,
                     hadamard::HadamardError> {
	auto prepared =
			hadamard::prepare_overlap(executor, transform, states, options);
	if (!prepared) {
		return std::unexpected(prepared.error());
	}
	auto first = prepared->observe();
	if (!first) {
		return std::unexpected(first.error());
	}
	auto second = prepared->observe();
	if (!second) {
		return std::unexpected(second.error());
	}
	return std::array{std::move(*first), std::move(*second)};
}

template <class Transform>
concept PublicHadamardTransform = requires(Executor const& executor,
                                           Transform const& transform,
                                           States const& states,
                                           Options const& options) {
	{
		hadamard::prepare_overlap(executor, transform, states, options)
	} -> std::same_as<PreparedResult>;
	{
		hadamard::run_overlap(executor, transform, states, options)
	} -> std::same_as<OverlapResult>;
};

static_assert(PublicHadamardTransform<qsvt_tools::circuit::UnitaryCircuit>);
static_assert(PublicHadamardTransform<qsvt_tools::QSVTTransform>);
static_assert(PublicHadamardTransform<qsvt_tools::GQSVTTransform>);
static_assert(!PublicHadamardTransform<Eigen::MatrixXcd>);
static_assert(!PublicHadamardTransform<std::vector<double>>);
static_assert(!PublicHadamardTransform<std::vector<Eigen::Matrix2cd>>);

template <class Transform>
using PrepareFunction = PreparedResult (*)(Executor const&,
                                           Transform const&,
                                           States const&,
                                           Options const&);
template <class Transform>
using RunFunction = OverlapResult (*)(Executor const&,
                                      Transform const&,
                                      States const&,
                                      Options const&);

auto const prepare_unitary =
		static_cast<PrepareFunction<qsvt_tools::circuit::UnitaryCircuit>>(
				&hadamard::prepare_overlap);
auto const prepare_standard =
		static_cast<PrepareFunction<qsvt_tools::QSVTTransform>>(
				&hadamard::prepare_overlap);
auto const prepare_generalized =
		static_cast<PrepareFunction<qsvt_tools::GQSVTTransform>>(
				&hadamard::prepare_overlap);
auto const run_unitary =
		static_cast<RunFunction<qsvt_tools::circuit::UnitaryCircuit>>(
				&hadamard::run_overlap);
auto const run_standard =
		static_cast<RunFunction<qsvt_tools::QSVTTransform>>(&hadamard::run_overlap);
auto const run_generalized =
		static_cast<RunFunction<qsvt_tools::GQSVTTransform>>(
				&hadamard::run_overlap);
auto const documented_reuse = &observe_twice;

auto main() -> int {
	return prepare_unitary != nullptr && prepare_standard != nullptr &&
	               prepare_generalized != nullptr && run_unitary != nullptr &&
	               run_standard != nullptr && run_generalized != nullptr &&
	               documented_reuse != nullptr
	           ? 0
	           : 1;
}
