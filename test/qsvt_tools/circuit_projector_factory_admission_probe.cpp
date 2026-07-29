#include <circuit/payloads.hpp>

#include <memory>
#include <utility>

namespace qsvt_tools::circuit {

class ProjectorHandleTestAccess final {
 public:
	[[nodiscard]] static auto make_unchecked(Projector projector)
			-> ProjectorHandle {
		return ProjectorHandle{
				std::make_shared<Projector const>(std::move(projector))};
	}
};

}  // namespace qsvt_tools::circuit
