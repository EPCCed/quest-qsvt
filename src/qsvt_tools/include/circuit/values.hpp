#pragma once

#include <circuit/ir_family.hpp>
#include <circuit/errors.hpp>

#include <compare>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace qsvt_tools::circuit {

struct Qubit {
	std::uint32_t value;
	auto operator<=>(Qubit const&) const = default;
};

struct QubitOffset {
	std::int32_t value;
	auto operator<=>(QubitOffset const&) const = default;
};

struct Radians {
	double value;
	auto operator<=>(Radians const&) const = default;
};

struct Control {
	Qubit qubit;
	bool on;
	auto operator<=>(Control const&) const = default;
};

class Controls final {
 public:
	[[nodiscard]] static auto make(std::span<Control const> controls)
			-> std::expected<Controls, BuildError>;
	[[nodiscard]] auto values() const noexcept -> std::span<Control const>;
	[[nodiscard]] auto empty() const noexcept -> bool;
	[[nodiscard]] auto size() const noexcept -> std::size_t;

 private:
	explicit Controls(std::vector<Control> values);
	std::vector<Control> values_;
};

struct RegisterShape {
	std::uint32_t qubits;
	auto operator<=>(RegisterShape const&) const = default;
};

[[nodiscard]] constexpr auto contains(RegisterShape shape, Qubit qubit) noexcept
		-> bool {
	return qubit.value < shape.qubits;
}

}  // namespace qsvt_tools::circuit
