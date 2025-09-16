//
// Created by Erich Essmann on 16/09/2025.
//
#pragma once
#include <quest.h>
#include <Eigen/Eigen>
#include <numeric>
#include <optional>
#include <random>
#include <utility>
#include <vector>

#include "block_encoding.hpp"
#include "circuit.hpp"

namespace qsvt_tools::stochastic::ensemble {

// One member of the stochastic ensemble
struct EnsembleMember {
	std::vector<std::pair<double, double>> angles;  // (theta_k, phi_k)
	double lambda = 0.0;  // global lambda shift (optional)
	double weight = 0.0;  // p_j; sum to 1.0 across ensemble
};

// Paper-exact accessed-block projector helper: P = |0>_{gqsp} |0>_{herm}
inline void apply_accessed_block_projector(Qureg& qureg,
                                           int gqsp_ancilla,
                                           int herm_ancilla) {
	std::vector<int> proj_qubits = {gqsp_ancilla, herm_ancilla};
	std::vector<int> proj_outcomes = {0, 0};
	applyMultiQubitProjector(qureg, proj_qubits,
	                         proj_outcomes);  // P ρ P (trace-nonincreasing)
	// QuEST docs: multi-qubit projector overload with vectors; this breaks
	// normalisation by design. See QuEST "Projectors" + vector overloads.
}

struct StochasticEnsemble {
	int d;       // full degree
	int d_star;  // cutoff ~ d/2 + O(1)
	std::vector<EnsembleMember> members;
	double alpha_bound;  // (1 + 2*sqrt(eps)) for scaling
};

StochasticEnsemble make_stochastic_ensemble(
		Polynomial<std::complex<double>, Basis::Chebyshev> const& P_deg_d,
		double eps) {
	auto c = P_deg_d.cheb_coeffs();  // c[0..d]
	int const d = static_cast<int>(c.size()) - 1;

	// 1) Fit exp. envelope |c_n| <= C e^{-q n} for n >= d/2.
	//    (paper uses two-point fit heuristics)
	int n1 = d / 2;
	int n2 = std::min(d, n1 + std::max(1, d / 10));
	auto abs1 = std::abs(c[n1]);
	auto abs2 = std::abs(c[n2]);
	double q =
			std::max(1e-12, std::log(abs1 / std::max(1e-300, abs2)) / (n2 - n1));
	double C = abs1 / std::exp(-q * n1);

	// 2) Compute cutoff d* (Eq. (36) in Methods)
	double dstar_real =
			d / 2.0 +
			(std::log(std::max(C, 1e-300)) - std::log(1 - std::exp(-q))) / (2.0 * q);
	int d_star = std::clamp((int)std::ceil(dstar_real), 0, d - 1);

	// 3) Build probs p_j ∝ |c_{d*+j}| and P_j = P_{<=d*} + (c_{d*+j}/p_j)
	// T_{d*+j}
	int m = d - d_star;
	std::vector<double> w(m, 0.0);
	for (int j = 1; j <= m; ++j)
		w[j - 1] = std::abs(c[d_star + j]);
	double Z = std::accumulate(w.begin(), w.end(), 0.0);
	// if Z == 0, fallback to deterministic P_{<=d*}
	std::vector<double> p(m, 0.0);
	if (Z > 0)
		for (int j = 0; j < m; ++j)
			p[j] = w[j] / Z;

	// P_{<=d*}
	auto P_trunc = truncate_chebyshev(P_deg_d, d_star);

	std::vector<Polynomial<std::complex<double>, Basis::Chebyshev>> Ps;
	Ps.reserve(m);
	for (int j = 1; j <= m; ++j) {
		auto Pj = P_trunc;
		if (p[j - 1] > 0 && std::abs(c[d_star + j]) > 0) {
			// add (c_{d*+j}/p_j) T_{d*+j}
			Pj.add_chebyshev_term(d_star + j, c[d_star + j] / p[j - 1]);
		}
		Ps.push_back(std::move(Pj));
	}

	return {.d = d,
	        .d_star = d_star,
	        .probs = std::move(p),
	        .polys = std::move(Ps),
	        .alpha_bound = 1.0 + 2.0 * std::sqrt(eps)};
}
}  // namespace qsvt_tools::stochastic::ensemble