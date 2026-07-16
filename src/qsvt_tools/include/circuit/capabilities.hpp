#pragma once

#include <boost/mp11/list.hpp>

namespace qsvt_tools::circuit {

struct adjoint_capability {};
struct control_capability {};
struct shift_capability {};

using unitary_capabilities = boost::mp11::
		mp_list<adjoint_capability, control_capability, shift_capability>;

}  // namespace qsvt_tools::circuit
