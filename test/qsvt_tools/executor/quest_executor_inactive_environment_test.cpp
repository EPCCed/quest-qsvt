#include <backend/quest_executor.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>

int main() {
	using qsvt_tools::backend::quest::PrepareErrorCode;
	using qsvt_tools::backend::quest::QuESTExecutor;
	using qsvt_tools::circuit::Qubit;
	using qsvt_tools::circuit::RegisterShape;

	if (isQuESTEnvInit() != 0) {
		return 1;
	}
	auto source = qsvt_tools::circuit::freeze(
			qsvt_tools::circuit::gate(qsvt_tools::gates::PauliX{Qubit{0U}}),
			RegisterShape{1U});
	if (!source) {
		return 2;
	}
	auto result = QuESTExecutor{}.prepare(*source);
	if (result || result.error().code != PrepareErrorCode::environment_inactive ||
	    result.error().instruction_index.has_value()) {
		return 3;
	}
	return 0;
}
