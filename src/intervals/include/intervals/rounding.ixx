module;

#include <cassert>
#include <exception>
#include <expected>
#include <string_view>

export module intervals:rounding;

export namespace quest_qsvt::intervals {

enum class rounding_error {
	current_mode_unavailable,
	set_upward_failed,
};

[[nodiscard]] constexpr auto to_string(rounding_error error) noexcept -> std::string_view
{
	switch (error) {
	case rounding_error::current_mode_unavailable:
		return "current floating-point rounding mode is unavailable";
	case rounding_error::set_upward_failed:
		return "failed to set upward floating-point rounding mode";
	}

	return "unknown rounding error";
}

[[nodiscard]] auto rounding_mode_is_upward() noexcept -> bool;

class scoped_rounding {
public:
	[[nodiscard]] static auto create() -> std::expected<scoped_rounding, rounding_error>;

	~scoped_rounding() noexcept;

	scoped_rounding(scoped_rounding const&) = delete;
	auto operator=(scoped_rounding const&) -> scoped_rounding& = delete;

	scoped_rounding(scoped_rounding&& other) noexcept;
	auto operator=(scoped_rounding&& other) -> scoped_rounding& = delete;

	[[nodiscard]] auto previous_mode() const noexcept -> int;

private:
	explicit scoped_rounding(int previous_mode) noexcept;

	int previous_mode_{};
	bool active_{false};
};

namespace detail {

inline auto require_upward_rounding() noexcept -> void
{
	if (!rounding_mode_is_upward()) {
		assert(false && "interval arithmetic requires FE_UPWARD");
		std::terminate();
	}
}

} // namespace detail

} // namespace quest_qsvt::intervals
