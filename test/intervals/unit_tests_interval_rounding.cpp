#include <intervals/rounding.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cfenv>
#include <type_traits>
#include <utility>

namespace {

class restore_rounding_mode {
 public:
	restore_rounding_mode() noexcept : saved_mode_{std::fegetround()} {}

	~restore_rounding_mode() noexcept {
		if (saved_mode_ >= 0) {
			static_cast<void>(std::fesetround(saved_mode_));
		}
	}

	restore_rounding_mode(restore_rounding_mode const&) = delete;
	auto operator=(restore_rounding_mode const&)
			-> restore_rounding_mode& = delete;

 private:
	int saved_mode_{};
};

}  // namespace

TEST_CASE("scoped rounding switches to upward and restores the previous mode",
          "[intervals]") {
	restore_rounding_mode restore_mode;

	REQUIRE(std::fesetround(FE_TONEAREST) == 0);
	REQUIRE_FALSE(quest_qsvt::intervals::rounding_mode_is_upward());

	{
		auto rounding = quest_qsvt::intervals::scoped_rounding::create();
		REQUIRE(rounding.has_value());
		REQUIRE(std::fegetround() == FE_UPWARD);
		REQUIRE(quest_qsvt::intervals::rounding_mode_is_upward());
	}

	REQUIRE(std::fegetround() == FE_TONEAREST);
}

TEST_CASE("nested scoped rounding guards restore in stack order",
          "[intervals]") {
	restore_rounding_mode restore_mode;

	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);

	{
		auto outer = quest_qsvt::intervals::scoped_rounding::create();
		REQUIRE(outer.has_value());
		REQUIRE(std::fegetround() == FE_UPWARD);

		{
			auto inner = quest_qsvt::intervals::scoped_rounding::create();
			REQUIRE(inner.has_value());
			REQUIRE(std::fegetround() == FE_UPWARD);
		}

		REQUIRE(std::fegetround() == FE_UPWARD);
	}

	REQUIRE(std::fegetround() == FE_DOWNWARD);
}

TEST_CASE("move-constructed scoped rounding guard owns restoration",
          "[intervals]") {
	restore_rounding_mode restore_mode;

	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);

	{
		auto moved_to = [&] {
			auto moved_from = quest_qsvt::intervals::scoped_rounding::create();
			REQUIRE(moved_from.has_value());
			REQUIRE(std::fegetround() == FE_UPWARD);
			return quest_qsvt::intervals::scoped_rounding{
					std::move(moved_from.value())};
		}();

		REQUIRE(std::fegetround() == FE_UPWARD);
	}

	REQUIRE(std::fegetround() == FE_DOWNWARD);
}

TEST_CASE("scoped rounding guard cannot be copied", "[intervals]") {
	STATIC_REQUIRE_FALSE(
			std::is_copy_constructible_v<quest_qsvt::intervals::scoped_rounding>);
	STATIC_REQUIRE_FALSE(
			std::is_copy_assignable_v<quest_qsvt::intervals::scoped_rounding>);
}
