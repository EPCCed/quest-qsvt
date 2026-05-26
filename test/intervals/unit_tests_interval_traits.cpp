#include <intervals/traits.hpp>

#include <boost/hana/for_each.hpp>
#include <boost/mp11/algorithm.hpp>

#include <catch2/catch_test_macros.hpp>

#include <boost/multiprecision/cpp_dec_float.hpp>

#include <concepts>
#include <cstddef>
#include <type_traits>

namespace {

template <typename T>
consteval auto endpoint_table_count() -> std::size_t
{
	auto count = std::size_t{0};
	boost::hana::for_each(quest_qsvt::intervals::production_endpoint_table, [&]<typename Type>(
																		  Type type) {
		using endpoint_type = typename std::remove_cvref_t<decltype(type)>::type;
		if constexpr (std::same_as<T, endpoint_type>) {
			++count;
		}
	});
	return count;
}

} // namespace

TEST_CASE("endpoint traits expose directed-rounding support for builtin floating endpoints",
		  "[intervals]")
{
	using quest_qsvt::intervals::directed_rounding_endpoint;
	using quest_qsvt::intervals::endpoint_traits;
	using quest_qsvt::intervals::production_endpoint_types;
	using quest_qsvt::intervals::production_interval_endpoint;

	boost::mp11::mp_for_each<production_endpoint_types>([]<typename T>(T) {
		STATIC_REQUIRE(endpoint_traits<T>::is_production);
		STATIC_REQUIRE(endpoint_traits<T>::supports_directed_rounding);
		STATIC_REQUIRE(endpoint_traits<T>::uses_fenv_rounding);
		STATIC_REQUIRE(directed_rounding_endpoint<T>);
		STATIC_REQUIRE(production_interval_endpoint<T>);
	});

	STATIC_REQUIRE_FALSE(endpoint_traits<int>::supports_directed_rounding);
	STATIC_REQUIRE_FALSE(directed_rounding_endpoint<int>);
}

TEST_CASE("interval endpoints are limited to real scalar types", "[intervals]")
{
	STATIC_REQUIRE(quest_qsvt::intervals::detail::interval_endpoint<double>);
	STATIC_REQUIRE_FALSE(quest_qsvt::intervals::production_interval_endpoint<const double>);
	STATIC_REQUIRE_FALSE(quest_qsvt::intervals::detail::interval_endpoint<const double>);
	STATIC_REQUIRE_FALSE(quest_qsvt::intervals::detail::interval_endpoint<int>);
}

TEST_CASE("production endpoint table covers exactly the IEEE floating interval endpoints",
		  "[intervals]")
{
	using quest_qsvt::intervals::production_endpoint_types;

	STATIC_REQUIRE(
		std::same_as<production_endpoint_types,
					 boost::mp11::mp_list<float, double, long double>>);
	STATIC_REQUIRE(std::same_as<boost::mp11::mp_unique<production_endpoint_types>,
								production_endpoint_types>);

	auto visited = 0;
	boost::hana::for_each(quest_qsvt::intervals::production_endpoint_table, [&](auto type) {
		using T = typename std::remove_cvref_t<decltype(type)>::type;

		++visited;
		STATIC_REQUIRE(quest_qsvt::intervals::production_interval_endpoint<T>);
	});
	REQUIRE(visited == boost::mp11::mp_size<production_endpoint_types>::value);

	boost::mp11::mp_for_each<production_endpoint_types>([]<typename T>(T) {
		STATIC_REQUIRE(endpoint_table_count<T>() == 1);
	});
}

TEST_CASE("endpoint categories distinguish production, integral, future multiprecision, and unsupported types",
		  "[intervals]")
{
	using boost::multiprecision::cpp_dec_float_50;
	using quest_qsvt::intervals::endpoint_category;
	using quest_qsvt::intervals::endpoint_traits;

	STATIC_REQUIRE(endpoint_traits<double>::category == endpoint_category::production_ieee_floating);
	STATIC_REQUIRE(endpoint_traits<int>::category == endpoint_category::integral);
	STATIC_REQUIRE(endpoint_traits<cpp_dec_float_50>::category == endpoint_category::multiprecision);
	STATIC_REQUIRE(endpoint_traits<void*>::category == endpoint_category::unsupported);

	STATIC_REQUIRE(quest_qsvt::intervals::production_interval_endpoint<double>);
	STATIC_REQUIRE(quest_qsvt::intervals::integral_interval_endpoint<int>);
	STATIC_REQUIRE(quest_qsvt::intervals::multiprecision_interval_endpoint<cpp_dec_float_50>);
	STATIC_REQUIRE(quest_qsvt::intervals::unsupported_interval_endpoint<void*>);

	STATIC_REQUIRE_FALSE(quest_qsvt::intervals::production_interval_endpoint<int>);
	STATIC_REQUIRE_FALSE(quest_qsvt::intervals::production_interval_endpoint<cpp_dec_float_50>);
	STATIC_REQUIRE_FALSE(quest_qsvt::intervals::production_interval_endpoint<void*>);
}
