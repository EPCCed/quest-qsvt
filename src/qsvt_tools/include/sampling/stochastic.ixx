
//
// Created by Erich Essmann on 16/09/2025.
//
module;
#include <Eigen/Eigen>
#include <numeric>
#include <optional>
#include <random>
#include <utility>
#include <vector>

export module qsvt.tools.sampling:stochastic;
import :channel;
import qsvt.tools.circuit;
import quest;

export namespace qsvt_tools::stochastic::sampling {

struct StochasticSpec {
	// one entry per sampled polynomial P_j(A)
	std::vector<circuit::Circuit> circuits;  // GQSVT circuits U_j
	std::vector<double> probs;      // probabilities p_j (sum to 1)
};

quest::Qureg apply_stochastic_gqsvt(
		quest::Qureg const& rho0_ext,  // |0...0><0...0|_anc ⊗ ρ_in
		std::vector<int> const& anc,  // block ancillas
		std::vector<int> const& sys,  // system qubits to keep
		StochasticSpec const& spec,   // {U_j, p_j}
		quest::QuESTEnv env) {
	// Compute the first component
	auto first = operation::apply_block_access_once(
			rho0_ext, spec.circuits[0], anc, sys, env, /*trace_out_ancillas=*/true);
	auto rho_mix = first.rho_sys;

	// We'll build the convex combination exactly:  out = (Σ p_j ρ_j)
	double w = spec.probs[0];  // accumulated weight
	for (size_t j = 1; j < spec.circuits.size(); ++j) {
		auto component = operation::apply_block_access_once(
				rho0_ext, spec.circuits[j], anc, sys, env, true);
		auto rho_j = component.rho_sys;

		// out ← (w/(w+pj)) * out  + (pj/(w+pj)) * rho_j
		double const pj = spec.probs[j];
		double alpha = pj / (w + pj);
		quest::mixQureg(rho_mix, rho_j, alpha);  // linear blend in-place
		w += pj;

		quest::destroyQureg(rho_j);
	}
	// Since Σ p_j = 1, rho_mix is exactly Σ p_j ρ_j (non-TP channel output).
	return rho_mix;
}

}  // namespace qsvt_tools::stochastic::sampling
