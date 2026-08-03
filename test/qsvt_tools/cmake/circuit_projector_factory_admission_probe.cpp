#include <circuit/payloads.hpp>

#include <memory>
#include <utility>

namespace qsvt_tools::circuit {

class ProjectorHandleTestAccess final {
 public:
	[[nodiscard]] static auto make_unchecked(
			std::shared_ptr<detail::ProjectorDescriptor const> owner)
			-> ProjectorHandle {
		return ProjectorHandle{std::move(owner)};
	}
};

}  // namespace qsvt_tools::circuit
