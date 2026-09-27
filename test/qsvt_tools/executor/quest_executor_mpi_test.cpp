#include <backend/quest_executor.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>

#include <fmt/base.h>
#include <mpi.h>
#include <quest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <Eigen/Core>
#include <limits>
#include <ranges>
#include <span>

namespace {

using qsvt_tools::backend::quest::QuESTExecutor;
using qsvt_tools::circuit::Qubit;
using qsvt_tools::circuit::RegisterShape;

class ScopedQureg final {
 public:
	explicit ScopedQureg(int qubits)
			: value_{createCustomQureg(qubits, 0, 1, 0, 0)} {}
	~ScopedQureg() { destroyQureg(value_); }

	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;

	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

[[nodiscard]] auto all_ranks_ready(bool local) -> bool {
	auto local_value = local ? 1 : 0;
	auto global_value = 0;
	if (MPI_Allreduce(&local_value, &global_value, 1, MPI_INT, MPI_MIN,
	                  MPI_COMM_WORLD) != MPI_SUCCESS) {
		return false;
	}
	return global_value == 1;
}

[[nodiscard]] auto all_ranks_equal(std::size_t local, std::size_t expected)
		-> bool {
	if (local > std::numeric_limits<unsigned long long>::max()) {
		return false;
	}
	auto const value = static_cast<unsigned long long>(local);
	auto minimum = 0ULL;
	auto maximum = 0ULL;
	if (MPI_Allreduce(&value, &minimum, 1, MPI_UNSIGNED_LONG_LONG, MPI_MIN,
	                  MPI_COMM_WORLD) != MPI_SUCCESS ||
	    MPI_Allreduce(&value, &maximum, 1, MPI_UNSIGNED_LONG_LONG, MPI_MAX,
	                  MPI_COMM_WORLD) != MPI_SUCCESS) {
		return false;
	}
	return minimum == maximum && minimum == expected;
}

[[nodiscard]] auto all_ranks_match(
		std::span<qcomp const> amplitudes,
		std::span<std::complex<double> const> expected) -> bool {
	if (!all_ranks_ready(amplitudes.size() == expected.size())) {
		return false;
	}

	auto local = std::array<double, 8>{};
	for (auto const index : std::views::iota(std::size_t{}, amplitudes.size())) {
		local[2U * index] = amplitudes[index].real();
		local[2U * index + 1U] = amplitudes[index].imag();
	}
	auto minima = std::array<double, 8>{};
	auto maxima = std::array<double, 8>{};
	if (MPI_Allreduce(local.data(), minima.data(), static_cast<int>(local.size()),
	                  MPI_DOUBLE, MPI_MIN, MPI_COMM_WORLD) != MPI_SUCCESS ||
	    MPI_Allreduce(local.data(), maxima.data(), static_cast<int>(local.size()),
	                  MPI_DOUBLE, MPI_MAX, MPI_COMM_WORLD) != MPI_SUCCESS) {
		return false;
	}

	constexpr auto tolerance = 2e-12;
	return std::ranges::all_of(
			std::views::iota(std::size_t{}, expected.size()), [&](std::size_t index) {
				auto const expected_real = expected[index].real();
				auto const expected_imag = expected[index].imag();
				return std::abs(maxima[2U * index] - minima[2U * index]) <= tolerance &&
		           std::abs(maxima[2U * index + 1U] - minima[2U * index + 1U]) <=
		               tolerance &&
		           std::abs(minima[2U * index] - expected_real) <= tolerance &&
		           std::abs(minima[2U * index + 1U] - expected_imag) <= tolerance;
			});
}

[[nodiscard]] auto run_acceptance(int rank) -> bool {
	using namespace qsvt_tools;

	auto const inverse_sqrt_two = 1.0 / std::sqrt(2.0);
	auto hadamard = Eigen::Matrix2cd{};
	hadamard << inverse_sqrt_two, inverse_sqrt_two, inverse_sqrt_two,
			-inverse_sqrt_two;
	auto first_payload = circuit::make_unitary(hadamard);
	auto second_payload = circuit::make_unitary(hadamard);
	auto payloads_ready = first_payload.has_value() && second_payload.has_value();
	if (!all_ranks_ready(payloads_ready)) {
		if (rank == 0) {
			fmt::print(stderr, "MPI executor acceptance: payload admission failed\n");
		}
		return false;
	}

	auto source = circuit::freeze(
			circuit::sequence(
					circuit::gate(gates::DenseUnitary{{Qubit{1U}}, *first_payload}),
					circuit::gate(gates::DenseUnitary{{Qubit{1U}}, *second_payload}),
					circuit::gate(gates::DenseUnitary{{Qubit{1U}}, *first_payload})),
			RegisterShape{2U});
	if (!all_ranks_ready(source.has_value())) {
		if (rank == 0) {
			fmt::print(stderr, "MPI executor acceptance: circuit freeze failed\n");
		}
		return false;
	}

	auto prepared = QuESTExecutor{}.prepare(*source);
	if (!all_ranks_ready(prepared.has_value())) {
		if (rank == 0) {
			fmt::print(stderr, "MPI executor acceptance: preparation failed\n");
		}
		return false;
	}
	auto const stats = prepared->stats();
	auto const local_stats_match =
			all_ranks_equal(stats.native_matrix_compilations, 1U) &&
			all_ranks_equal(stats.native_matrix_cache_hits, 2U);

	auto qureg = ScopedQureg{2};
	auto const distributed = qureg.get().isDistributed != 0 &&
	                         qureg.get().numNodes == 2 &&
	                         qureg.get().numAmpsPerNode == 2;
	if (!all_ranks_ready(distributed)) {
		if (rank == 0) {
			fmt::print(stderr,
			           "MPI executor acceptance: QuEST did not create a two-rank "
			           "distributed register\n");
		}
		return false;
	}

	initZeroState(qureg.get());
	auto execution = prepared->execute(qureg.get());
	if (!all_ranks_ready(execution.has_value())) {
		if (rank == 0) {
			fmt::print(stderr, "MPI executor acceptance: execution failed\n");
		}
		return false;
	}
	auto const execution_stats_match =
			all_ranks_equal(execution->instructions_applied, 3U) &&
			all_ranks_equal(execution->native_matrix_compilations, 0U);
	auto const output = getQuregAmps(qureg.get(), 0, qureg.get().numAmps);
	auto const expected = std::array{std::complex<double>{inverse_sqrt_two, 0.0},
	                                 std::complex<double>{0.0, 0.0},
	                                 std::complex<double>{inverse_sqrt_two, 0.0},
	                                 std::complex<double>{0.0, 0.0}};
	// Only observable statistics and numerical amplitudes cross ranks. Content
	// IDs remain preparation-local and are neither exposed nor compared here.
	auto const output_matches = all_ranks_match(output, expected);

	if (rank == 0 &&
	    (!local_stats_match || !execution_stats_match || !output_matches)) {
		fmt::print(stderr,
		           "MPI executor acceptance: rank-local stats or numerical output "
		           "differed\n");
	}
	return local_stats_match && execution_stats_match && output_matches;
}

}  // namespace

int main() {
	initCustomQuESTEnv(1, 0, 0);
	auto const environment = getQuESTEnv();
	auto const world_is_two_ranks =
			environment.isDistributed && environment.numNodes == 2 &&
			environment.rank >= 0 && environment.rank < environment.numNodes;
	auto const accepted =
			all_ranks_ready(world_is_two_ranks) && run_acceptance(environment.rank);
	auto local_failure = accepted ? 0 : 1;
	auto global_failure = 1;
	auto const reduced =
			MPI_Allreduce(&local_failure, &global_failure, 1, MPI_INT, MPI_MAX,
	                  MPI_COMM_WORLD) == MPI_SUCCESS;
	if (environment.rank == 0 && reduced && global_failure == 0) {
		fmt::print("MPI executor acceptance passed on two ranks\n");
	}
	finalizeQuESTEnv();
	return reduced && global_failure == 0 ? 0 : 1;
}
