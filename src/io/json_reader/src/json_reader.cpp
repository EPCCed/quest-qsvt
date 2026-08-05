//
// Created by Erich Essmann on 24/10/2025.
//
#include "json_reader.hpp"

#include <fstream>
#include <iterator>
#include <string_view>
#include <variant>

namespace utils::reader::json {

namespace detail {

struct ClassicPhasePayload {
	std::string convention;
	std::vector<double> angles;
};

using NonClassicInput = std::variant<GQSPPhaseAngles, Polynomial>;

auto parse_classic_phases(std::string const& raw_json,
                          std::filesystem::path const& fpath) -> QSPReadResult {
	ClassicPhasePayload payload;
	auto const parse_error = glz::read_json(payload, raw_json);
	if (parse_error) {
		return std::unexpected(glz::format_error(parse_error, raw_json));
	}
	if (payload.convention.empty()) {
		return std::unexpected("classic QSP JSON requires a 'convention' tag");
	}

	using namespace qsp_tools::solvers;
	auto phase_error = [&](QSPPhaseError error) -> std::string {
		return "invalid " + payload.convention + " input in '" + fpath.string() +
		       "': " + std::string{qsp_phase_error_label(error)};
	};
	if (payload.convention == WxSymmetricPhases<double>::convention) {
		return make_pyqsp_wx_symmetric_phases<double>(std::span{payload.angles})
		    .transform([](auto phases) -> QSPToolsInput { return phases; })
		    .transform_error(phase_error);
	}
	if (payload.convention == WxLaurentPhases<double>::convention) {
		return make_pyqsp_wx_laurent_phases<double>(std::span{payload.angles})
		    .transform([](auto phases) -> QSPToolsInput { return phases; })
		    .transform_error(phase_error);
	}
	return std::unexpected("unsupported QSP phase convention '" +
	                       payload.convention + "'");
}

}  // namespace detail

auto read_json_input(std::filesystem::path const& fpath) -> QSPReadResult {
	std::ifstream input_stream(fpath);
	if (!input_stream.is_open()) {
		return std::unexpected("failed to open JSON input '" + fpath.string() +
		                       "'");
	}

	std::string const raw_json{std::istreambuf_iterator<char>{input_stream},
	                           std::istreambuf_iterator<char>{}};
	if (raw_json.find("\"theta\"") != std::string::npos ||
	    raw_json.find("\"lambda\"") != std::string::npos) {
		return std::unexpected(
				"generalized QSP JSON no longer accepts 'theta' or 'lambda'; "
				"use paper-native 'phi' and 'psi' arrays only");
	}
	if (raw_json.find("\"angles\"") != std::string::npos) {
		return detail::parse_classic_phases(raw_json, fpath);
	}

	detail::NonClassicInput input{};
	auto parse_error = glz::read_file_json(input, fpath.string(), std::string{});
	if (!parse_error) {
		return std::visit(
				[](auto&& value) -> QSPToolsInput {
					return std::forward<decltype(value)>(value);
				},
				std::move(input));
	}
	return std::unexpected(glz::format_error(parse_error, fpath.string()));
}

}  // namespace utils::reader::json
