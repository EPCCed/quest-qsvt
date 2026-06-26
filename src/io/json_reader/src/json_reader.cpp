//
// Created by Erich Essmann on 24/10/2025.
//
module;

#include <fstream>
#include <iterator>

#include <glaze/glaze.hpp>

module io.json;

namespace utils::reader::json {

auto read_json_input(std::filesystem::path const& fpath) -> QSPReadResult {
	std::ifstream input_stream(fpath);
	if (!input_stream.is_open()) {
		return std::unexpected(
				"failed to open JSON input '" + fpath.string() + "'");
	}

	std::string const raw_json{std::istreambuf_iterator<char>{input_stream},
	                           std::istreambuf_iterator<char>{}};
	if (raw_json.find("\"theta\"") != std::string::npos ||
	    raw_json.find("\"lambda\"") != std::string::npos) {
		return std::unexpected(
				"generalized QSP JSON no longer accepts 'theta' or 'lambda'; "
				"use paper-native 'phi' and 'psi' arrays only");
	}

	QSPToolsInput input{};
	auto parse_error = glz::read_file_json(input, fpath.string(), std::string{});
	if (!parse_error) {
		return input;
	}
	return std::unexpected(glz::format_error(parse_error, fpath.string()));
}

}  // namespace utils::reader::json
