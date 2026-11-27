#include "native_barycentric_dispatch.hpp"
#include "native_barycentric.hpp"
namespace test::approximation_bench {
auto construct_barycentric(Request const& request, Sequenced const& executor) -> Construction {
	return barycentric_construction(request, executor);
}
}
