#include <intervals/traits.hpp>

#include <boost/hana/for_each.hpp>
#include <boost/mp11/algorithm.hpp>

#include <catch2/catch_test_macros.hpp>

#include <boost/multiprecision/cpp_dec_float.hpp>

#include <concepts>
#include <cstddef>
#include <type_traits>

namespace {

struct fake_mppp_real {};

template <typename T>
consteval auto endpoint_table_count() -> std::size_t {
	auto count = std::size_t{0};
	boost::hana::for_each(
			quest_qsvt::intervals::production_endpoint_table,
			[&]<typename Type>(Type type) {
				using endpoint_type =
						typename std::remove_cvref_t<decltype(type)>::type;
				if constexpr (std::same_as<T, endpoint_type>) {
					++count;
				}
			});
	return count;
}

}  // namespace

template <>
struct quest_qsvt::intervals::custom_scalar_traits<fake_mppp_real> {
	using scalar_type = fake_mppp_real;
	using base_scalar_type = double;
	using endpoint_type = double;

	static constexpr bool is_supported = true;
	static constexpr bool is_production_endpoint = false;
	static constexpr bool supports_directed_rounding = false;
	static constexpr auto category =
			quest_qsvt::intervals::scalar_category::multiprecision;
};

TEST_CASE(
		"endpoint traits expose directed-rounding support for builtin floating "
		"endpoints",
		"[intervals]") {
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

TEST_CASE("interval endpoints are limited to real scalar types",
          "[intervals]") {
	STATIC_REQUIRE(quest_qsvt::intervals::detail::interval_endpoint<double>);
	STATIC_REQUIRE_FALSE(
			quest_qsvt::intervals::production_interval_endpoint<double const>);
	STATIC_REQUIRE_FALSE(
			quest_qsvt::intervals::detail::interval_endpoint<double const>);
	STATIC_REQUIRE_FALSE(quest_qsvt::intervals::detail::interval_endpoint<int>);
}

TEST_CASE(
		"production endpoint table covers exactly the IEEE floating interval "
		"endpoints",
		"[intervals]") {
	using quest_qsvt::intervals::production_endpoint_types;

	STATIC_REQUIRE(
			std::same_as<production_endpoint_types,
	                 boost::mp11::mp_list<float, double, long double>>);
	STATIC_REQUIRE(std::same_as<boost::mp11::mp_unique<production_endpoint_types>,
	                            production_endpoint_types>);

	auto visited = 0;
	boost::hana::for_each(
			quest_qsvt::intervals::production_endpoint_table, [&](auto type) {
				using T = typename std::remove_cvref_t<decltype(type)>::type;

				++visited;
				STATIC_REQUIRE(quest_qsvt::intervals::production_interval_endpoint<T>);
			});
	REQUIRE(visited == boost::mp11::mp_size<production_endpoint_types>::value);

	boost::mp11::mp_for_each<production_endpoint_types>(
			[]<typename T>(T) { STATIC_REQUIRE(endpoint_table_count<T>() == 1); });
}

TEST_CASE(
		"endpoint categories distinguish production, integral, future "
		"multiprecision, and unsupported types",
		"[intervals]") {
	using boost::multiprecision::cpp_dec_float_50;
	using quest_qsvt::intervals::endpoint_category;
	using quest_qsvt::intervals::endpoint_traits;

	STATIC_REQUIRE(endpoint_traits<double>::category ==
	               endpoint_category::production_ieee_floating);
	STATIC_REQUIRE(endpoint_traits<int>::category == endpoint_category::integral);
	STATIC_REQUIRE(endpoint_traits<cpp_dec_float_50>::category ==
	               endpoint_category::multiprecision);
	STATIC_REQUIRE(endpoint_traits<void*>::category ==
	               endpoint_category::unsupported);

	STATIC_REQUIRE(quest_qsvt::intervals::production_interval_endpoint<double>);
	STATIC_REQUIRE(quest_qsvt::intervals::integral_interval_endpoint<int>);
	STATIC_REQUIRE(quest_qsvt::intervals::multiprecision_interval_endpoint<
								 cpp_dec_float_50>);
	STATIC_REQUIRE(quest_qsvt::intervals::unsupported_interval_endpoint<void*>);

	STATIC_REQUIRE_FALSE(
			quest_qsvt::intervals::production_interval_endpoint<int>);
	STATIC_REQUIRE_FALSE(
			quest_qsvt::intervals::production_interval_endpoint<cpp_dec_float_50>);
	STATIC_REQUIRE_FALSE(
			quest_qsvt::intervals::production_interval_endpoint<void*>);

	STATIC_REQUIRE(
			quest_qsvt::intervals::detail::production_scalar_operand<double>);
	STATIC_REQUIRE(quest_qsvt::intervals::detail::production_scalar_operand<int>);
	STATIC_REQUIRE_FALSE(quest_qsvt::intervals::detail::production_scalar_operand<
											 cpp_dec_float_50>);
}

TEST_CASE("scalar traits unwrap intervals and recognize extension scalar hooks",
          "[intervals]") {
	using boost::multiprecision::cpp_dec_float_50;
	using quest_qsvt::intervals::base_scalar_t;
	using quest_qsvt::intervals::endpoint_scalar_t;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::is_interval_v;
	using quest_qsvt::intervals::is_supported_scalar_v;
	using quest_qsvt::intervals::scalar_category;
	using quest_qsvt::intervals::scalar_traits;

	STATIC_REQUIRE(is_supported_scalar_v<double>);
	STATIC_REQUIRE(is_supported_scalar_v<cpp_dec_float_50>);
	STATIC_REQUIRE_FALSE(is_supported_scalar_v<void*>);

	STATIC_REQUIRE(std::same_as<base_scalar_t<double>, double>);
	STATIC_REQUIRE(std::same_as<endpoint_scalar_t<double>, double>);
	STATIC_REQUIRE(std::same_as<base_scalar_t<interval<double>>, double>);
	STATIC_REQUIRE(std::same_as<endpoint_scalar_t<interval<double>>, double>);

	STATIC_REQUIRE(is_interval_v<interval<double>>);
	STATIC_REQUIRE_FALSE(is_interval_v<double>);
	STATIC_REQUIRE(scalar_traits<interval<double>>::is_interval);
	STATIC_REQUIRE(scalar_traits<interval<double>>::category ==
	               scalar_category::interval);

	STATIC_REQUIRE(is_supported_scalar_v<fake_mppp_real>);
	STATIC_REQUIRE(std::same_as<base_scalar_t<fake_mppp_real>, double>);
	STATIC_REQUIRE(scalar_traits<fake_mppp_real>::category ==
	               scalar_category::multiprecision);
	STATIC_REQUIRE_FALSE(scalar_traits<fake_mppp_real>::is_production_endpoint);
}
