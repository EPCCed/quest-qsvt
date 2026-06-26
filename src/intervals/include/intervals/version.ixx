module;
#include <string_view>

export module intervals:version;

export namespace quest_qsvt::intervals {

/**
 * @brief Version marker for the interval library.
 */
[[nodiscard]] constexpr auto version() noexcept -> std::string_view
{
	return "0.1.0";
}

} // namespace quest_qsvt::intervals
