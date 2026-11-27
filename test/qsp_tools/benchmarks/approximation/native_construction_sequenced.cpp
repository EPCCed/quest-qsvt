#include "native_barycentric_dispatch.hpp"
#include "native_constrained_dispatch.hpp"
#include "native_construction.hpp"
#include "native_filter_dispatch.hpp"
#include "native_hamiltonian_dispatch.hpp"
#include "native_interpolation_dispatch.hpp"
#include "native_reciprocal_dispatch.hpp"
namespace test::approximation_bench {
auto construct(Request const& request, Sequenced const& executor)
		-> Construction {
	if (request.method == "barycentric_remez")
		return construct_barycentric(request, executor);
	if (request.method == "sunderhauf_reciprocal" || request.method == "windowed_inverse")
		return construct_reciprocal(request, executor);
	if (request.method == "interpolation_extrema_fft" ||
	    request.method == "interpolation_roots_fft")
		return construct_interpolation(request, executor);
	if (request.method == "lin_tong_isolated" ||
	    request.method == "rule_gaussian_sign" || request.method == "erf_sign" ||
	    request.method == "erf_window" ||
	    request.method == "rule_gaussian_window")
		return construct_filter(request, executor);
	if (request.method.starts_with("jacobi_anger_"))
		return construct_hamiltonian(request, executor);
	if (request.method == "constrained_lp" ||
	    request.method == "constrained_exchange")
		return construct_constrained(request, executor);
	return construction(request, executor);
}
}  // namespace test::approximation_bench
