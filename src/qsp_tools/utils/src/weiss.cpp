#include "weiss.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace qsp_tools::weiss::details {

auto balanced_blocks(std::size_t count, std::size_t block_count)
		-> std::vector<graph::BlockSpec> {
	if (count == 0 || block_count == 0) {
		return {};
	}
	block_count = std::min(count, block_count);
	auto blocks = std::vector<graph::BlockSpec>{};
	blocks.reserve(block_count);
	auto const quotient = count / block_count;
	auto const remainder = count % block_count;
	auto begin = std::size_t{};
	for (auto index = std::size_t{}; index < block_count; ++index) {
		auto const length = quotient + static_cast<std::size_t>(index < remainder);
		blocks.push_back({.begin = begin, .end = begin + length});
		begin += length;
	}
	return blocks;
}

auto pointwise_blocks(std::size_t count) -> std::vector<graph::BlockSpec> {
	if (count == 0) {
		return {};
	}
	if (count < pointwise_task_cutoff) {
		return {{.begin = 0, .end = count}};
	}
	auto const requested =
			count / pointwise_block_grain +
			static_cast<std::size_t>(count % pointwise_block_grain != 0);
	return balanced_blocks(count, std::min(maximum_coarse_blocks, requested));
}

auto residual_blocks(std::size_t coefficient_count,
                     std::size_t radius,
                     std::size_t a_size,
                     std::size_t b_size,
                     std::size_t pair_operations)
		-> std::vector<graph::BlockSpec> {
	if (coefficient_count == 0) {
		return {};
	}
	if (pair_operations < residual_pair_task_cutoff) {
		return {{.begin = 0, .end = coefficient_count}};
	}
	auto const requested = pair_operations / residual_pair_task_cutoff +
	                       static_cast<std::size_t>(
														 pair_operations % residual_pair_task_cutoff != 0);
	auto const block_count =
			std::min({maximum_coarse_blocks, coefficient_count, requested});
	auto blocks = std::vector<graph::BlockSpec>{};
	blocks.reserve(block_count);
	auto begin = std::size_t{};
	auto consumed = std::size_t{};
	for (auto block_index = std::size_t{}; block_index + 1 < block_count;
	     ++block_index) {
		auto const target_count = block_index + 1;
		auto const target =
				(pair_operations / block_count) * target_count +
				((pair_operations % block_count) * target_count) / block_count;
		auto end = begin;
		while (end < coefficient_count - (block_count - block_index - 1) &&
		       consumed < target) {
			consumed += residual_pair_weight(end, radius, a_size, b_size);
			++end;
		}
		if (end == begin) {
			consumed += residual_pair_weight(end, radius, a_size, b_size);
			++end;
		}
		blocks.push_back({.begin = begin, .end = end});
		begin = end;
	}
	blocks.push_back({.begin = begin, .end = coefficient_count});
	return blocks;
}

}  // namespace qsp_tools::weiss::details
