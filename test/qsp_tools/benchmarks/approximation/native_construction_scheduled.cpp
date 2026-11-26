#include "native_construction.hpp"
#include "native_barycentric_dispatch.hpp"
namespace test::approximation_bench {
auto construct(Request const& request, Scheduled const& executor)
		-> Construction {
	if (request.method == "barycentric_remez") return construct_barycentric(request, executor);
	return construction(request, executor);
}
}  // namespace test::approximation_bench
