module;
#include "config/eigen.hpp"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <Eigen/Dense>

module qsvt.tools.circuit;
import :core;
import :utils;
import :impl;
import quest;

namespace qsvt_tools::circuit {
using namespace detail;

auto LogicalSubspaceLayout::shifted(int offset) const -> LogicalSubspaceLayout {
	auto shifted_qubits = [offset](std::vector<int> const& qubits) {
		auto out = qubits;
		for (auto& qubit : out) {
			qubit += offset;
		}
		return out;
	};
	return LogicalSubspaceLayout{
			.ancilla_qubits = shifted_qubits(ancilla_qubits),
			.ancilla_state = ancilla_state,
			.query_qubits = shifted_qubits(query_qubits),
			.isometry = isometry,
	};
}

auto GQSVTLayout::shifted(int offset) const
		-> GQSVTLayout {
	auto shifted_query = query_qubits;
	for (auto& qubit : shifted_query) {
		qubit += offset;
	}
	return GQSVTLayout{
			.strategy = strategy,
			.parity = parity,
			.query_qubits = std::move(shifted_query),
			.input = input.shifted(offset),
			.output = output ? std::optional<LogicalSubspaceLayout>{output->shifted(offset)}
			                 : std::nullopt,
	};
}

auto GQSVTLayout::total_qubits() const -> int {
	int max_index = -1;
	auto visit_qubits = [&max_index](std::vector<int> const& qubits) {
		for (int qubit : qubits) {
			max_index = std::max(max_index, qubit);
		}
	};
	visit_qubits(query_qubits);
	visit_qubits(input.ancilla_qubits);
	visit_qubits(input.query_qubits);
	if (output) {
		visit_qubits(output->ancilla_qubits);
		visit_qubits(output->query_qubits);
	}
	return std::max(1, max_index + 1);
}

auto embed_logical_state(LogicalSubspaceLayout const& layout,
                         Eigen::VectorXcd const& logical_state,
                         int total_qubits) -> std::optional<Eigen::VectorXcd> {
	if (layout.query_qubits.empty() || layout.isometry.rows() == 0 ||
	    layout.isometry.cols() == 0 ||
	    logical_state.size() > layout.isometry.cols()) {
		return std::nullopt;
	}

	Eigen::VectorXcd logical =
			Eigen::VectorXcd::Zero(layout.isometry.cols());
	logical.head(logical_state.size()) = logical_state;
	Eigen::VectorXcd const embedded_query = (layout.isometry * logical).eval();

	Eigen::VectorXcd full =
			Eigen::VectorXcd::Zero(static_cast<Eigen::Index>(1ULL << total_qubits));
	auto const full_size = static_cast<std::size_t>(full.size());
	for (Eigen::Index basis = 0; basis < embedded_query.size(); ++basis) {
		std::size_t index = 0;
		for (std::size_t bit = 0; bit < layout.query_qubits.size(); ++bit) {
			if (((static_cast<std::size_t>(basis) >> bit) & 1U) != 0U) {
				index |= (std::size_t{1} << layout.query_qubits[bit]);
			}
		}
		for (std::size_t bit = 0; bit < layout.ancilla_qubits.size(); ++bit) {
			if (layout.ancilla_state[bit] == 1) {
				index |= (std::size_t{1} << layout.ancilla_qubits[bit]);
			}
		}
		if (index >= full_size) {
			return std::nullopt;
		}
		full(static_cast<Eigen::Index>(index)) = embedded_query(basis);
	}
	return full;
}

auto extract_logical_state(Eigen::VectorXcd const& state,
                           LogicalSubspaceLayout const& layout)
		-> std::optional<Eigen::VectorXcd> {
	if (layout.query_qubits.empty() || layout.isometry.rows() == 0 ||
	    layout.isometry.cols() == 0 || state.size() <= 0) {
		return std::nullopt;
	}

	auto const state_size = static_cast<std::uint64_t>(state.size());
	if (!std::has_single_bit(state_size)) {
		return std::nullopt;
	}

	Eigen::VectorXcd query_state =
			Eigen::VectorXcd::Zero(layout.isometry.rows());
	auto const state_size_limit = static_cast<std::size_t>(state.size());
	for (Eigen::Index basis = 0; basis < query_state.size(); ++basis) {
		std::size_t index = 0;
		for (std::size_t bit = 0; bit < layout.query_qubits.size(); ++bit) {
			if (((static_cast<std::size_t>(basis) >> bit) & 1U) != 0U) {
				index |= (std::size_t{1} << layout.query_qubits[bit]);
			}
		}
		for (std::size_t bit = 0; bit < layout.ancilla_qubits.size(); ++bit) {
			if (layout.ancilla_state[bit] == 1) {
				index |= (std::size_t{1} << layout.ancilla_qubits[bit]);
			}
		}
		if (index >= state_size_limit) {
			return std::nullopt;
		}
		query_state(basis) = state(static_cast<Eigen::Index>(index));
	}
	return (layout.isometry.adjoint() * query_state).eval();
}

auto postselect_logical_subspace(quest::Qureg& qureg,
                                 LogicalSubspaceLayout const& layout,
                                 bool renormalize,
                                 double probability_tolerance) -> bool {
	if (!layout.ancilla_qubits.empty()) {
		auto outcomes = layout.ancilla_state;
		quest::applyMultiQubitProjector(
				qureg, const_cast<int*>(layout.ancilla_qubits.data()), outcomes.data(),
				static_cast<int>(layout.ancilla_qubits.size()));
		double const prob = quest::calcTotalProb(qureg);
		if (prob <= probability_tolerance) {
			return false;
		}
		if (renormalize) {
			quest::setQuregToRenormalized(qureg);
		}
	}

	if (layout.isometry.size() != 0) {
		auto projector_matr =
				conversion::eigen_to_compmatr(projector_from_isometry(layout.isometry));
		quest::leftapplyCompMatr(qureg, layout.query_qubits, projector_matr);
		quest::destroyCompMatr(projector_matr);
		double const prob = quest::calcTotalProb(qureg);
		if (prob <= probability_tolerance) {
			return false;
		}
		if (renormalize) {
			quest::setQuregToRenormalized(qureg);
		}
	}
	return true;
}
}  // namespace qsvt_tools::circuit
