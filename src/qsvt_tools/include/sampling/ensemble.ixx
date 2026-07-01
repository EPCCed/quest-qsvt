//
// Created by Erich Essmann on 16/09/2025.
//
module;
#include <Eigen/Eigen>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>
#include <random>
#include <utility>
#include <vector>

export module qsvt.tools.sampling:ensemble;
import quest;

export namespace qsvt_tools::stochastic::ensemble {

// One member of the stochastic ensemble
struct EnsembleMember {
	std::vector<std::pair<double, double>> angles;  // (theta_k, phi_k)
	double lambda = 0.0;  // global lambda shift (optional)
	double weight = 0.0;  // p_j; sum to 1.0 across ensemble
};

// Paper-exact accessed-block projector helper: P = |0>_{gqsp} |0>_{herm}
inline void apply_access_block_projector(quest::Qureg& qureg,
                                         int gqsp_ancilla,
                                         int herm_ancilla) {
	std::vector<int> proj_qubits = {gqsp_ancilla, herm_ancilla};
	std::vector<int> proj_outcomes = {0, 0};
	quest::applyMultiQubitProjector(
			qureg, proj_qubits, proj_outcomes);  // P ρ P (trace-nonincreasing)
	// QuEST docs: multi-qubit projector overload with vectors; this breaks
	// normalisation by design. See QuEST "Projectors" + vector overloads.
}

struct StochasticEnsemble {
	int d;       // full degree
	int d_star;  // cutoff ~ d/2 + O(1)
	std::vector<EnsembleMember> members;
	double alpha_bound;  // (1 + 2*sqrt(eps)) for scaling
};

template <typename Polynomial>
StochasticEnsemble make_stochastic_ensemble(Polynomial const& polynomial,
                                            double eps) {
	auto const coefficients = polynomial.coeffs();
	int const d = static_cast<int>(coefficients.size()) - 1;
	if (d <= 0) {
		return {.d = std::max(0, d),
		        .d_star = 0,
		        .members = {EnsembleMember{
				        .angles = {},
				        .lambda = 0.0,
				        .weight = 1.0,
		        }},
		        .alpha_bound = 1.0 + 2.0 * std::sqrt(eps)};
	}

	// 1) Fit exp. envelope |c_n| <= C e^{-q n} for n >= d/2.
	//    (paper uses two-point fit heuristics)
	int const n1 = d / 2;
	int const n2 = std::min(d, n1 + std::max(1, d / 10));
	auto const abs1 = std::abs(coefficients(static_cast<Eigen::Index>(n1)));
	auto const abs2 = std::abs(coefficients(static_cast<Eigen::Index>(n2)));
	double const q = std::max(
			1e-12, std::log(abs1 / std::max(1e-300, abs2)) / (n2 - n1));
	double const c_envelope = abs1 / std::exp(-q * n1);

	// 2) Compute cutoff d* (Eq. (36) in Methods)
	double const dstar_real =
			d / 2.0 +
			(std::log(std::max(c_envelope, 1e-300)) -
	     std::log(1 - std::exp(-q))) /
					(2.0 * q);
	int const d_star =
			std::clamp(static_cast<int>(std::ceil(dstar_real)), 0, d - 1);

	// 3) Build probabilities p_j proportional to |c_{d*+j}|. Actual
	// polynomial-to-angle synthesis remains incubating, so members retain the
	// original probability mass and leave angles empty for downstream solvers.
	int const member_count = d - d_star;
	std::vector<double> weights(static_cast<std::size_t>(member_count), 0.0);
	for (int j = 1; j <= member_count; ++j) {
		weights[static_cast<std::size_t>(j - 1)] =
				std::abs(coefficients(static_cast<Eigen::Index>(d_star + j)));
	}
	double const normalizer =
			std::accumulate(weights.begin(), weights.end(), 0.0);

	std::vector<EnsembleMember> members;
	if (normalizer > 0.0) {
		members.reserve(weights.size());
		for (double weight : weights) {
			if (weight > 0.0) {
				members.push_back(EnsembleMember{
						.angles = {},
						.lambda = 0.0,
						.weight = weight / normalizer,
				});
			}
		}
	}
	if (members.empty()) {
		members.push_back(EnsembleMember{
				.angles = {},
				.lambda = 0.0,
				.weight = 1.0,
		});
	}

	return {.d = d,
	        .d_star = d_star,
	        .members = std::move(members),
	        .alpha_bound = 1.0 + 2.0 * std::sqrt(eps)};
}
}  // namespace qsvt_tools::stochastic::ensemble
