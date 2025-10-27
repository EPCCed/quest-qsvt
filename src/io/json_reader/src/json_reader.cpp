//
// Created by Erich Essmann on 24/10/2025.
//
module;
#include <glaze/glaze.hpp>

module io.json;

namespace utils::reader::json {

auto read_json_input(std::filesystem::path const& fpath) -> QSPReadResult {
	QSPToolsInput input{};
	auto parse_error = glz::read_file_json(input, fpath.string(), std::string{});
	if (!parse_error) {
		return input;
	}
	return std::unexpected(parse_error);
}

}  // namespace utils::reader::json