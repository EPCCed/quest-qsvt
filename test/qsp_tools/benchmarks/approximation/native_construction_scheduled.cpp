#include "native_construction.hpp"
#include "native_hamiltonian_dispatch.hpp"
namespace test::approximation_bench {
auto construct(Request const& request, Scheduled const& executor)
		-> Construction {
	if (request.method.starts_with("jacobi_anger_"))
		return construct_hamiltonian(request, executor);
	return construction(request, executor);
}
}  // namespace test::approximation_bench
