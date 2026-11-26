#include "native_hamiltonian.hpp"
#include "native_hamiltonian_dispatch.hpp"
namespace test::approximation_bench {
auto construct_hamiltonian(Request const& request, Sequenced const&)
		-> Construction {
	return hamiltonian_construction(request);
}
auto construct_hamiltonian(Request const& request, Scheduled const&)
		-> Construction {
	return hamiltonian_construction(request);
}
}  // namespace test::approximation_bench
