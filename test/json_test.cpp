//
// Created by Erich Essmann on 24/10/2025.
//
#include <spdlog/spdlog.h>
#include <glaze/glaze.hpp>

#include "json_reader.hpp"
#include "test_helpers.hpp"

int main() {
	spdlog::info("Generating JSON example files");
	utils::reader::json::Polynomial const example{
			.coefficients = {1.0, 2.0, 3.0, 2.0, 1.0},
			.basis = utils::reader::json::Basis::Laurent,
			.parameters = {},
			.minimum_order = -2};

	utils::reader::json::QSPReadResult const input{example};

	auto sandbox = test::support::TempDirectory::create("json-round-trip");
	if (!sandbox) {
		spdlog::error("Creating temporary directory failed");
		return 1;
	}
	auto output = sandbox->child("example.json");
	if (!output) {
		spdlog::error("Creating temporary JSON path failed");
		return 1;
	}
	auto const output_path = output->string();
	auto err = glz::write_file_json<glz::opts{.prettify = true}>(
			example, output_path, std::string{});

	if (err) {
		spdlog::error("Writing file failed");
		return 1;
	}
	spdlog::info("Write completed");
	spdlog::info("Reading back JSON example file");

	auto parse_res = utils::reader::json::read_json_input(output_path);
	if (!parse_res) {
		spdlog::error("Reading file failed");
		return 1;
	}

	auto& parsed_data = parse_res.value();

	if (std::holds_alternative<utils::reader::json::Polynomial>(parsed_data)) {
		auto& loaded_example =
				std::get<utils::reader::json::Polynomial>(parsed_data);
		if (example == loaded_example) {
			spdlog::info("Round trip data matches");
		}
	}

	return 0;
}
