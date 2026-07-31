#include <intervals/logic.hpp>
#include <intervals/set.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <type_traits>

namespace {

enum class test_domain { low, mid, high };

}  // namespace

template <>
struct quest_qsvt::intervals::finite_set_traits<test_domain> {
	inline static constexpr auto values = std::array{
			test_domain::low,
			test_domain::mid,
			test_domain::high,
	};
};

TEST_CASE("finite sets model small trait-provided domains", "[intervals]") {
	using quest_qsvt::intervals::set;

	STATIC_REQUIRE(std::is_trivially_copyable_v<set<test_domain>>);

	auto values = set<test_domain>{};
	REQUIRE(values.empty());
	REQUIRE_FALSE(values.assigned());
	REQUIRE_FALSE(values.contains(test_domain::low));

	values.assign(test_domain::mid);
	REQUIRE(values.assigned());
	REQUIRE(values.contains(test_domain::mid));
	REQUIRE_FALSE(values.contains(test_domain::low));
	REQUIRE(values.value().value() == test_domain::mid);

	auto const endpoints = set<test_domain>{test_domain::low, test_domain::high};
	REQUIRE_FALSE(set<test_domain>{}.value().has_value());
	REQUIRE_FALSE(endpoints.value().has_value());
	REQUIRE(endpoints.contains(test_domain::low));
	REQUIRE(endpoints.contains(test_domain::high));
	REQUIRE_FALSE(endpoints.contains(test_domain::mid));
	REQUIRE(endpoints.matches(set<test_domain>{test_domain::high}));
	REQUIRE_FALSE(endpoints.matches(set<test_domain>{test_domain::mid}));

	values.assign(endpoints);
	REQUIRE(values.contains(endpoints));
	values.reset(test_domain::low);
	REQUIRE_FALSE(values.contains(test_domain::low));
	REQUIRE(values.contains(test_domain::high));
	values.reset(endpoints);
	REQUIRE(values.empty());
}

TEST_CASE("finite sets expose stable compact bits", "[intervals]") {
	using quest_qsvt::intervals::set;

	auto values = set<test_domain>{test_domain::low, test_domain::high};
	auto const bits = values.to_bits();

	REQUIRE(bits != std::uint64_t{0});
	REQUIRE(set<test_domain>::from_bits(bits).contains(values));
	REQUIRE(
			set<test_domain>::from_bits(bits | (std::uint64_t{1} << 9U)).to_bits() ==
			bits);
}

TEST_CASE("finite set equality reports possible truth values", "[intervals]") {
	using quest_qsvt::intervals::always;
	using quest_qsvt::intervals::contingent;
	using quest_qsvt::intervals::never;
	using quest_qsvt::intervals::set;

	auto const low = set<test_domain>{test_domain::low};
	auto const low_or_mid = set<test_domain>{test_domain::low, test_domain::mid};
	auto const high = set<test_domain>{test_domain::high};

	REQUIRE(always(low == low));
	REQUIRE(contingent(low == low_or_mid));
	REQUIRE(never(low == high));
	REQUIRE(always(low != high));
}
