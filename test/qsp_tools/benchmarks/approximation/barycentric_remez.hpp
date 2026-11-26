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
	if (coefficients.empty()) return 0;
	auto const view = Eigen::Map<Eigen::VectorXd const>{coefficients.data(),
	    static_cast<Eigen::Index>(coefficients.size())};
	return qsp_tools::chebyshev::evaluate_chebyshev(view, point);
}

inline auto derivative(std::vector<double> const& coefficients) -> std::vector<double> {
	auto const degree = coefficients.size() - 1;
	auto result = std::vector<double>(degree);
	for (std::size_t k = degree; k-- > 0;)
		result[k] = (k + 2 < degree ? result[k + 2] : 0) +
		            2 * static_cast<double>(k + 1) * coefficients[k + 1];
	if (!result.empty()) result.front() /= 2;
	return result;
}

struct Sample final { double point{}, error{}; };

// A numerical full exchange. Actual stored-polynomial residuals determine
// signs and magnitudes; the trial's ideal ordinates are never reused here.
inline auto exchange(std::vector<Sample> candidates, std::size_t required,
                     double minimum_magnitude) -> std::vector<double> {
	std::erase_if(candidates, [=](Sample const& sample) {
		return sample.error == 0 || std::abs(sample.error) < minimum_magnitude;
	});
	if (candidates.empty()) return {};
	std::ranges::sort(candidates, {}, &Sample::point);
	auto collapsed = std::vector<Sample>{};
	collapsed.reserve(candidates.size());
	for (auto const& sample : candidates) {
		if (!collapsed.empty() && std::signbit(collapsed.back().error) == std::signbit(sample.error)) {
			if (std::abs(sample.error) > std::abs(collapsed.back().error)) collapsed.back() = sample;
		} else collapsed.push_back(sample);
	}
	if (collapsed.size() < required) return {};
	auto const strongest = static_cast<std::size_t>(std::ranges::max_element(collapsed, {},
	    [](Sample const& sample) { return std::abs(sample.error); }) - collapsed.begin());
	auto best_begin = std::size_t{};
	auto best_minimum = -1.0;
	for (std::size_t begin = 0; begin + required <= collapsed.size(); ++begin) {
		if (strongest < begin || strongest >= begin + required) continue;
		auto minimum = std::numeric_limits<double>::infinity();
		for (std::size_t i = begin; i < begin + required; ++i)
			minimum = std::min(minimum, std::abs(collapsed[i].error));
		if (minimum > best_minimum) { best_minimum = minimum; best_begin = begin; }
	}
	auto result = std::vector<double>{};
	result.reserve(required);
	for (std::size_t i = best_begin; i < best_begin + required; ++i) result.push_back(collapsed[i].point);
	return result;
}

inline auto seed_exchange(std::vector<double> nodes, double point) -> std::vector<double> {
	if (std::ranges::find(nodes, point) != nodes.end()) return {};
	auto const required = nodes.size();
	nodes.push_back(point);
	std::ranges::sort(nodes);
	auto const inserted = static_cast<std::size_t>(std::ranges::find(nodes, point) - nodes.begin());
	auto const begin = inserted < required ? std::size_t{} : std::size_t{1};
	return {nodes.begin() + static_cast<std::ptrdiff_t>(begin),
	        nodes.begin() + static_cast<std::ptrdiff_t>(begin + required)};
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
