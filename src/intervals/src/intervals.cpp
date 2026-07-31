#include <intervals/rounding.hpp>
#include <intervals/version.hpp>

#include <cfenv>
#include <string_view>
#include <utility>

static_assert(quest_qsvt::intervals::version() == std::string_view{"0.1.0"});

namespace quest_qsvt::intervals {

auto rounding_mode_is_upward() noexcept -> bool {
	return std::fegetround() == FE_UPWARD;
}

auto scoped_rounding::create()
		-> std::expected<scoped_rounding, rounding_error> {
	auto const previous_mode = std::fegetround();
	if (previous_mode < 0) {
		return std::unexpected{rounding_error::current_mode_unavailable};
	}

	if (std::fesetround(FE_UPWARD) != 0) {
		return std::unexpected{rounding_error::set_upward_failed};
	}

	return std::expected<scoped_rounding, rounding_error>{
			scoped_rounding{previous_mode}};
}

scoped_rounding::~scoped_rounding() noexcept {
	if (active_) {
		static_cast<void>(std::fesetround(previous_mode_));
	}
}

scoped_rounding::scoped_rounding(scoped_rounding&& other) noexcept
		: previous_mode_{std::exchange(other.previous_mode_, 0)},
			active_{std::exchange(other.active_, false)} {}

auto scoped_rounding::previous_mode() const noexcept -> int {
	return previous_mode_;
}

scoped_rounding::scoped_rounding(int previous_mode) noexcept
		: previous_mode_{previous_mode}, active_{true} {}

}  // namespace quest_qsvt::intervals
