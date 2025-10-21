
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

namespace qsvt_tools::stochastic::sampling {

struct StochasticSpec {
	// one entry per sampled polynomial P_j(A)
	std::vector<Circuit> circuits;  // GQSVT circuits U_j
	std::vector<double> probs;      // probabilities p_j (sum to 1)
};

Qureg apply_stochastic_gqsvt_channel(
		Qureg const& rho0_ext,        // |0...0><0...0|_anc ⊗ ρ_in  (density matrix)
		std::vector<int> const& anc,  // block ancillas
		std::vector<int> const& sys,  // system qubits to keep
		StochasticSpec const& spec,   // {U_j, p_j}
		QuESTEnv env) {
	// Compute the first component
	auto [rho_mix, p0] = apply_block_access_channel_once(
			rho0_ext, spec.circuits[0], anc, sys, env, /*trace_out_ancillas=*/true);

	// We'll build the convex combination exactly:  out = (Σ p_j ρ_j)
	double w = spec.probs[0];  // accumulated weight
	for (size_t j = 1; j < spec.circuits.size(); ++j) {
		auto [rho_j, pj] = apply_block_access_channel_once(
				rho0_ext, spec.circuits[j], anc, sys, env, true);

		// out ← (w/(w+pj)) * out  + (pj/(w+pj)) * rho_j
		double alpha = pj / (w + pj);
		mixQureg(rho_mix, rho_j, alpha);  // linear blend in-place
		w += pj;

		destroyQureg(rho_j, env);
	}
	// Since Σ p_j = 1, rho_mix is exactly Σ p_j ρ_j (non-TP channel output).
	return rho_mix;
}

}  // namespace qsvt_tools::stochastic::sampling