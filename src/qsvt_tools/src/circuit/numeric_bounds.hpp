#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>

namespace qsvt_tools::circuit {

enum class NumericBoundIssue : std::uint8_t {
	invalid_input,
	nonfinite_result,
	proof_model_range,
};

using NumericBound = std::expected<double, NumericBoundIssue>;

[[nodiscard]] auto add_up(double left, double right) -> NumericBound;
[[nodiscard]] auto add_down(double left, double right) -> NumericBound;
[[nodiscard]] auto sub_up(double left, double right) -> NumericBound;
[[nodiscard]] auto sub_down(double left, double right) -> NumericBound;
[[nodiscard]] auto mul_up(double left, double right) -> NumericBound;
[[nodiscard]] auto mul_down(double left, double right) -> NumericBound;
[[nodiscard]] auto square_up(double value) -> NumericBound;
[[nodiscard]] auto square_down(double value) -> NumericBound;
[[nodiscard]] auto size_to_up(std::size_t value) -> NumericBound;
[[nodiscard]] auto size_to_down(std::size_t value) -> NumericBound;
[[nodiscard]] auto sqrt_up(double value) -> NumericBound;
[[nodiscard]] auto sqrt_down(double value) -> NumericBound;
[[nodiscard]] auto gamma_up(std::size_t operations) -> NumericBound;
[[nodiscard]] auto accumulation_up(std::size_t operations,
                                   double magnitude_bound) -> NumericBound;

namespace testing {

struct DirectedSqrtWork final {
	std::size_t calls{};
	std::size_t binary_search_fallbacks{};
	auto operator==(DirectedSqrtWork const&) const -> bool = default;
};

[[nodiscard]] auto sqrt_up_with_work(double value, DirectedSqrtWork& work)
		-> NumericBound;
[[nodiscard]] auto sqrt_down_with_work(double value, DirectedSqrtWork& work)
		-> NumericBound;
[[nodiscard]] auto sqrt_up_with_candidate(double value,
                                          double candidate,
                                          DirectedSqrtWork& work)
		-> NumericBound;
[[nodiscard]] auto sqrt_down_with_candidate(double value,
                                            double candidate,
                                            DirectedSqrtWork& work)
		-> NumericBound;

}  // namespace testing

}  // namespace qsvt_tools::circuit
