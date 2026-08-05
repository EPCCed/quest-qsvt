#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include <circuit/errors.hpp>
#include <circuit/values.hpp>

#include <fmt/format.h>
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace {

using namespace std::literals;
using qsvt_tools::circuit::BuildError;
using qsvt_tools::circuit::BuildErrorCode;
using qsvt_tools::circuit::contains;
using qsvt_tools::circuit::Control;
using qsvt_tools::circuit::Controls;
using qsvt_tools::circuit::ExpressionPath;
using qsvt_tools::circuit::format_as;
using qsvt_tools::circuit::FreezeError;
using qsvt_tools::circuit::FreezeErrorCode;
using qsvt_tools::circuit::Qubit;
using qsvt_tools::circuit::QubitOffset;
using qsvt_tools::circuit::Radians;
using qsvt_tools::circuit::RegisterShape;

TEST_CASE("Circuit composition values are strongly typed with fixed widths",
          "[circuit][values]") {
	STATIC_REQUIRE((std::same_as<decltype(Qubit::value), std::uint32_t>));
	STATIC_REQUIRE((std::same_as<decltype(QubitOffset::value), std::int32_t>));
	STATIC_REQUIRE((std::same_as<decltype(Radians::value), double>));
	STATIC_REQUIRE(
			(std::same_as<decltype(RegisterShape::qubits), std::uint32_t>));
	STATIC_REQUIRE(
			(std::same_as<std::underlying_type_t<BuildErrorCode>, std::uint8_t>));
	STATIC_REQUIRE(
			(std::same_as<std::underlying_type_t<FreezeErrorCode>, std::uint8_t>));

	STATIC_REQUIRE_FALSE((std::convertible_to<std::uint32_t, Qubit>));
	STATIC_REQUIRE_FALSE((std::convertible_to<Qubit, std::uint32_t>));
	STATIC_REQUIRE_FALSE((std::convertible_to<std::int32_t, QubitOffset>));
	STATIC_REQUIRE_FALSE((std::convertible_to<QubitOffset, std::int32_t>));
	STATIC_REQUIRE_FALSE((std::convertible_to<double, Radians>));
	STATIC_REQUIRE_FALSE((std::convertible_to<Radians, double>));
	STATIC_REQUIRE_FALSE((std::convertible_to<std::uint32_t, RegisterShape>));
	STATIC_REQUIRE_FALSE((std::convertible_to<RegisterShape, std::uint32_t>));
}

TEST_CASE("Circuit composition values preserve numeric boundaries",
          "[circuit][values]") {
	constexpr auto max_qubit = std::numeric_limits<std::uint32_t>::max();
	constexpr auto min_offset = std::numeric_limits<std::int32_t>::min();
	constexpr auto max_offset = std::numeric_limits<std::int32_t>::max();

	STATIC_REQUIRE(Qubit{0U} < Qubit{max_qubit});
	STATIC_REQUIRE(Qubit{max_qubit}.value == max_qubit);
	STATIC_REQUIRE(QubitOffset{min_offset}.value == min_offset);
	STATIC_REQUIRE(QubitOffset{max_offset}.value == max_offset);
	STATIC_REQUIRE(Radians{std::numeric_limits<double>::lowest()}.value ==
	               std::numeric_limits<double>::lowest());
	STATIC_REQUIRE(Radians{std::numeric_limits<double>::max()}.value ==
	               std::numeric_limits<double>::max());

	STATIC_REQUIRE_FALSE(contains(RegisterShape{0U}, Qubit{0U}));
	STATIC_REQUIRE(contains(RegisterShape{max_qubit}, Qubit{max_qubit - 1U}));
	STATIC_REQUIRE_FALSE(contains(RegisterShape{max_qubit}, Qubit{max_qubit}));
}

TEST_CASE("Controls accept an empty set", "[circuit][values]") {
	std::array<Control, 0> const input{};
	auto const controls = Controls::make(input);

	REQUIRE(controls.has_value());
	CHECK(controls->empty());
	CHECK(controls->size() == 0U);
	CHECK(controls->values().empty());
}

TEST_CASE("Controls reject duplicate qubits regardless of control state",
          "[circuit][values]") {
	auto const expected_error = BuildError{
			.code = BuildErrorCode::duplicate_control,
			.context = {7},
			.context_size = std::uint8_t{1},
	};

	SECTION("same state") {
		std::array const input{
				Control{Qubit{7U}, true},
				Control{Qubit{7U}, true},
		};
		auto const controls = Controls::make(input);

		REQUIRE_FALSE(controls.has_value());
		CHECK(controls.error() == expected_error);
	}

	SECTION("conflicting state") {
		std::array const input{
				Control{Qubit{7U}, true},
				Control{Qubit{7U}, false},
		};
		auto const controls = Controls::make(input);

		REQUIRE_FALSE(controls.has_value());
		CHECK(controls.error() == expected_error);
	}
}

TEST_CASE("Controls sort by qubit while preserving each state",
          "[circuit][values]") {
	constexpr auto max_qubit = std::numeric_limits<std::uint32_t>::max();
	std::array const input{
			Control{Qubit{max_qubit}, true},
			Control{Qubit{0U}, false},
			Control{Qubit{19U}, true},
			Control{Qubit{3U}, false},
	};
	auto const original = input;
	std::array const expected{
			Control{Qubit{0U}, false},
			Control{Qubit{3U}, false},
			Control{Qubit{19U}, true},
			Control{Qubit{max_qubit}, true},
	};

	auto const controls = Controls::make(input);

	REQUIRE(controls.has_value());
	CHECK_FALSE(controls->empty());
	CHECK(controls->size() == expected.size());
	CHECK(std::ranges::equal(controls->values(), expected));
	CHECK(input == original);
}

TEST_CASE("Build errors format every code and active context value",
          "[circuit][values]") {
	constexpr std::array codes{
			std::pair{BuildErrorCode::unsupported_numeric_environment,
	              "unsupported_numeric_environment"sv},
			std::pair{BuildErrorCode::duplicate_control, "duplicate_control"sv},
			std::pair{BuildErrorCode::duplicate_target, "duplicate_target"sv},
			std::pair{BuildErrorCode::empty_targets, "empty_targets"sv},
			std::pair{BuildErrorCode::nonfinite_parameter, "nonfinite_parameter"sv},
			std::pair{BuildErrorCode::invalid_axis, "invalid_axis"sv},
			std::pair{BuildErrorCode::invalid_pauli_word, "invalid_pauli_word"sv},
			std::pair{BuildErrorCode::invalid_payload, "invalid_payload"sv},
			std::pair{BuildErrorCode::invalid_matrix_dimension,
	              "invalid_matrix_dimension"sv},
			std::pair{BuildErrorCode::nonunitary_matrix, "nonunitary_matrix"sv},
			std::pair{BuildErrorCode::invalid_isometry, "invalid_isometry"sv},
			std::pair{BuildErrorCode::invalid_projector, "invalid_projector"sv},
			std::pair{BuildErrorCode::arithmetic_overflow, "arithmetic_overflow"sv},
	};

	for (auto const& [code, name] : codes) {
		CAPTURE(name);
		CHECK(format_as(BuildError{.code = code}) ==
		      "BuildError{code=" + std::string{name} + ", context=[]}");
	}

	auto const error = BuildError{
			.code = BuildErrorCode::invalid_axis,
			.context = {-2, 17, 99, 4},
			.context_size = std::uint8_t{4},
	};
	auto const expected =
			"BuildError{code=invalid_axis, context=[-2, 17, 99, 4]}"s;
	CHECK(format_as(error) == expected);
	CHECK(fmt::format("{}", error) == expected);

	auto const oversized = BuildError{
			.code = BuildErrorCode::invalid_payload,
			.context = {1, 2, 3, 4},
			.context_size = std::numeric_limits<std::uint8_t>::max(),
	};
	CHECK(format_as(oversized) ==
	      "BuildError{code=invalid_payload, context=[1, 2, 3, 4]}");
}

TEST_CASE("Freeze errors format every code, path, gate, and context value",
          "[circuit][values]") {
	constexpr std::array codes{
			std::pair{FreezeErrorCode::invalid_gate, "invalid_gate"sv},
			std::pair{FreezeErrorCode::qubit_out_of_register,
	              "qubit_out_of_register"sv},
			std::pair{FreezeErrorCode::duplicate_target, "duplicate_target"sv},
			std::pair{FreezeErrorCode::conflicting_control, "conflicting_control"sv},
			std::pair{FreezeErrorCode::control_target_overlap,
	              "control_target_overlap"sv},
			std::pair{FreezeErrorCode::negative_shift, "negative_shift"sv},
			std::pair{FreezeErrorCode::qubit_overflow, "qubit_overflow"sv},
			std::pair{FreezeErrorCode::node_id_overflow, "node_id_overflow"sv},
			std::pair{FreezeErrorCode::segment_slot_overflow,
	              "segment_slot_overflow"sv},
			std::pair{FreezeErrorCode::pool_offset_overflow,
	              "pool_offset_overflow"sv},
			std::pair{FreezeErrorCode::byte_count_overflow, "byte_count_overflow"sv},
	};

	for (auto const& [code, name] : codes) {
		CAPTURE(name);
		CHECK(format_as(
							FreezeError{.code = code, .path = {}, .cause = std::nullopt}) ==
		      "FreezeError{code=" + std::string{name} +
		          ", path=[], gate=\"\", context=[]}");
	}

	auto const error = FreezeError{
			.code = FreezeErrorCode::control_target_overlap,
			.path =
					ExpressionPath{{0U, 4U, std::numeric_limits<std::uint32_t>::max()}},
			.gate = "projector_phase",
			.context = {-1, 8, 21, 34},
			.context_size = std::uint8_t{4},
			.cause = std::nullopt,
	};
	auto const expected =
			"FreezeError{code=control_target_overlap, path=[0, 4, 4294967295], "
			"gate=\"projector_phase\", context=[-1, 8, 21, 34]}"s;
	CHECK(format_as(error) == expected);
	CHECK(fmt::format("{}", error) == expected);

	auto const caused = FreezeError{
			.code = FreezeErrorCode::invalid_gate,
			.path = ExpressionPath{{2U}},
			.gate = "swap",
			.cause = BuildError{.code = BuildErrorCode::duplicate_target,
	                        .context = {4, 0, 1},
	                        .context_size = std::uint8_t{3}},
	};
	CHECK(format_as(caused) ==
	      "FreezeError{code=invalid_gate, path=[2], gate=\"swap\", context=[], "
	      "cause=BuildError{code=duplicate_target, context=[4, 0, 1]}}");
}

}  // namespace
