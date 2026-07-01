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

export module qsvt.tools.sampling:channel;
import qsvt.tools.circuit;
import qsvt.tools.encoding;
import quest;

export namespace qsvt_tools::stochastic::operation {
struct BlockAccessResult {
	quest::Qureg rho_sys;
	double success_prob;
};

BlockAccessResult apply_block_access_once(
		quest::Qureg const& rho0_ext,
		Circuit const& Uj,
		std::vector<int> const& anc,
		std::vector<int> const& sys,
		QuESTEnv env,
		bool trace_out_ancillas = true) {
	// work = clone (so caller can reuse rho0_ext for many j’s)
	quest::Qureg work =
			quest::createCloneQureg(rho0_ext, env);  // same dimension & density/pureness
	quest::cloneQureg(work, rho0_ext);

	// Apply the compiled GQSVT circuit U_j
	Uj.apply(work);

	//  Project all block ancillas to |0...0>
	std::vector<int> outcomes(anc.size(), 0);
	quest::applyMultiQubitProjector(work, anc.data(), outcomes.data(),
	                         (int)anc.size());  // non-TP projector
	// success probability = trace after projection
	double p_succ = quest::calcTotalProb(work);  // on density matrix

	// Optionally reduce to the system only (trace out ancillas)
	quest::Qureg rho_sys = work;
	if (trace_out_ancillas) {
		rho_sys = quest::calcReducedDensityMatrix(work, sys.data(), (int)sys.size());
		quest::destroyQureg(work, env);
	}
	return {rho_sys, p_succ};
}

}  // namespace qsvt_tools::stochastic::operation
