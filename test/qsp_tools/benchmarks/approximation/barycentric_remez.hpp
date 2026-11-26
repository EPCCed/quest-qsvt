#pragma once

#include <algorithm>
#include <chebyshev.hpp>
#include <cmath>
#include <expected>
#include <limits>
#include <numbers>
#include <numeric>
#include <span>
#include "native_contract.hpp"

namespace test::approximation_bench::barycentric {
enum class Code {
	invalid_references,
	nonfinite_arithmetic,
	unrepresentable_weights,
	ill_conditioned_evaluation
};
inline auto name(Code code) -> std::string {
	switch (code) {
		case Code::invalid_references: return "invalid_references";
		case Code::nonfinite_arithmetic: return "nonfinite_arithmetic";
		case Code::unrepresentable_weights: return "unrepresentable_weights";
		case Code::ill_conditioned_evaluation: return "ill_conditioned_evaluation";
	}
	return "unknown_barycentric_failure";
}

// Compensated sums retain cancellation information without changing precision.
struct Sum final {
	double total{}, correction{};
	auto add(double value) -> void {
		auto const next = total + value;
		correction += std::abs(total) >= std::abs(value)
		                  ? (total - next) + value : (value - next) + total;
		total = next;
	}
	[[nodiscard]] auto value() const -> double { return total + correction; }
};

struct Trial final {
	std::vector<double> nodes, log_weights, weights, ordinates;
	double level{};
};

inline auto level(std::vector<double> nodes, std::span<double const> values)
		-> std::expected<Trial, Code> {
	auto const count = nodes.size();
	if (count < 2 || values.size() != count ||
	    !std::ranges::all_of(nodes, [](double x) { return std::isfinite(x) && std::abs(x) <= 1; }) ||
	    std::ranges::adjacent_find(nodes, std::greater_equal{}) != nodes.end())
		return std::unexpected(Code::invalid_references);
	auto trial = Trial{std::move(nodes), std::vector<double>(count),
	                   std::vector<double>(count), std::vector<double>(count)};
	for (std::size_t i = 0; i < count; ++i) {
		auto sum = Sum{};
		for (std::size_t j = 0; j < count; ++j)
			if (i != j) sum.add(-std::log(std::abs(trial.nodes[i] - trial.nodes[j]) * 2));
		trial.log_weights[i] = sum.value();
		if (!std::isfinite(sum.value()) || !std::isfinite(values[i]))
			return std::unexpected(Code::nonfinite_arithmetic);
	}
	auto const maximum = *std::ranges::max_element(trial.log_weights);
	auto numerator = Sum{}, denominator = Sum{};
	for (std::size_t i = 0; i < count; ++i) {
		trial.log_weights[i] -= maximum;
		auto const magnitude = std::exp(trial.log_weights[i]);
		if (!(magnitude > 0) || !std::isfinite(magnitude))
			return std::unexpected(Code::unrepresentable_weights);
		trial.weights[i] = (count - 1 - i) % 2 == 0 ? magnitude : -magnitude;
		numerator.add(trial.weights[i] * values[i]);
		denominator.add(magnitude);
	}
	trial.level = numerator.value() / ((count - 1) % 2 == 0 ? denominator.value() : -denominator.value());
	for (std::size_t i = 0; i < count; ++i)
		trial.ordinates[i] = values[i] - (i % 2 == 0 ? trial.level : -trial.level);
	if (!std::isfinite(trial.level) ||
	    !std::ranges::all_of(trial.ordinates, [](double x) { return std::isfinite(x); }))
		return std::unexpected(Code::nonfinite_arithmetic);
	return trial;
}

// Rounded weights define a rational trial evaluator. Only the separately
// transformed coefficients below define the stored polynomial.
inline auto evaluate(Trial const& trial, double point, double condition_limit,
                     double& observed_condition) -> std::expected<double, Code> {
	auto const hit = std::ranges::find(trial.nodes, point);
	if (hit != trial.nodes.end())
		return trial.ordinates[static_cast<std::size_t>(hit - trial.nodes.begin())];
	auto maximum = -std::numeric_limits<double>::infinity();
	for (std::size_t i = 0; i < trial.nodes.size(); ++i)
		maximum = std::max(maximum, trial.log_weights[i] - std::log(std::abs(point - trial.nodes[i])));
	auto numerator = Sum{}, denominator = Sum{}, absolute = Sum{};
	for (std::size_t i = 0; i < trial.nodes.size(); ++i) {
		auto const magnitude = std::exp(trial.log_weights[i] - std::log(std::abs(point - trial.nodes[i])) - maximum);
		auto const term = std::copysign(magnitude, trial.weights[i] * (point - trial.nodes[i]));
		numerator.add(term * trial.ordinates[i]);
		denominator.add(term);
		absolute.add(magnitude);
	}
	auto const condition = absolute.value() / std::abs(denominator.value());
	if (!std::isfinite(condition) || condition > condition_limit)
		return std::unexpected(Code::ill_conditioned_evaluation);
	observed_condition = std::max(observed_condition, condition);
	auto const result = numerator.value() / denominator.value();
	if (!std::isfinite(result)) return std::unexpected(Code::nonfinite_arithmetic);
	return result;
}

inline auto polynomial(std::vector<double> const& coefficients, double point) -> double {
	auto const view = Eigen::Map<Eigen::VectorXd const>{coefficients.data(),
	    static_cast<Eigen::Index>(coefficients.size())};
	return qsp_tools::chebyshev::evaluate_chebyshev(view, point);
}

inline auto convert(Trial const& trial, double condition_limit, double& observed_condition)
		-> std::expected<std::vector<double>, Code> {
	auto const count = trial.nodes.size() - 1;
	auto samples = std::vector<double>(count), coefficients = std::vector<double>(count);
	for (std::size_t j = 0; j < count; ++j) {
		auto const theta = std::numbers::pi * (static_cast<double>(j) + 0.5) / static_cast<double>(count);
		auto value = evaluate(trial, std::cos(theta), condition_limit, observed_condition);
		if (!value) return std::unexpected(value.error());
		samples[j] = *value;
	}
	for (std::size_t k = 0; k < count; ++k) {
		auto sum = Sum{};
		for (std::size_t j = 0; j < count; ++j)
			sum.add(samples[j] * std::cos(std::numbers::pi * static_cast<double>(k) *
			    (static_cast<double>(j) + 0.5) / static_cast<double>(count)));
		coefficients[k] = sum.value() * (k == 0 ? 1.0 : 2.0) / static_cast<double>(count);
		if (!std::isfinite(coefficients[k])) return std::unexpected(Code::nonfinite_arithmetic);
	}
	return coefficients;
}
}  // namespace test::approximation_bench::barycentric
