#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>
#include <vector>

#include <glaze/glaze.hpp>

#include "json_reader.hpp"
#include "test_helpers.hpp"

namespace {

using test::support::TempDirectory;

template <typename T>
auto write_sample_to_disk(T const& sample, std::filesystem::path const& path)
		-> glz::error_ctx {
	return glz::write_file_json(sample, path.string(), std::string{});
}

}  // namespace

TEST_CASE("read_json_input requires tagged py-qsp phase conventions",
          "[io][json_reader]") {
	SECTION("symmetric convention") {
		auto sandbox = TempDirectory::create("qsp-symmetric");
		REQUIRE(sandbox);
		auto const tmp = sandbox->child("input.json");
		REQUIRE(tmp);
		{
			std::ofstream out(*tmp);
			out << R"({"convention":"pyqsp-wx-symmetric","angles":[0.125,-0.5,0.125]})";
		}

		auto const parse = utils::reader::json::read_json_input(*tmp);
		REQUIRE(parse);
		using phases_t = qsp_tools::solvers::WxSymmetricPhases<double>;
		REQUIRE(std::holds_alternative<phases_t>(*parse));
		auto const& parsed = std::get<phases_t>(*parse);
		REQUIRE(
				std::ranges::equal(parsed.values(), std::array{0.125, -0.5, 0.125}));
	}

	SECTION("Laurent convention") {
		auto sandbox = TempDirectory::create("qsp-laurent");
		REQUIRE(sandbox);
		auto const tmp = sandbox->child("input.json");
		REQUIRE(tmp);
		{
			std::ofstream out(*tmp);
			out << R"({"convention":"pyqsp-wx-laurent","angles":[0.125,-0.5,1.25]})";
		}

		auto const parse = utils::reader::json::read_json_input(*tmp);
		REQUIRE(parse);
		using phases_t = qsp_tools::solvers::WxLaurentPhases<double>;
		REQUIRE(std::holds_alternative<phases_t>(*parse));
		REQUIRE(std::get<phases_t>(*parse).values().size() == 3U);
	}

	SECTION("untagged classic arrays are rejected") {
		auto sandbox = TempDirectory::create("qsp-untagged");
		REQUIRE(sandbox);
		auto const tmp = sandbox->child("input.json");
		REQUIRE(tmp);
		{
			std::ofstream out(*tmp);
			out << R"({"angles":[0.125,-0.5,0.125]})";
		}
		auto const parse = utils::reader::json::read_json_input(*tmp);
		REQUIRE_FALSE(parse);
		REQUIRE(parse.error().find("convention") != std::string::npos);
	}

	SECTION("invalid tagged arrays are rejected at the boundary") {
		auto sandbox = TempDirectory::create("qsp-asymmetric");
		REQUIRE(sandbox);
		auto const tmp = sandbox->child("input.json");
		REQUIRE(tmp);
		{
			std::ofstream out(*tmp);
			out << R"({"convention":"pyqsp-wx-symmetric","angles":[0.1,0.2,0.3]})";
		}
		auto const parse = utils::reader::json::read_json_input(*tmp);
		REQUIRE_FALSE(parse);
		REQUIRE(parse.error().find("symmetric") != std::string::npos);
	}
}

TEST_CASE("read_json_input parses GQSP phase angles", "[io][json_reader]") {
	utils::reader::json::GQSPPhaseAngles const sample{
			.phi = {0.1, 0.2},
			.psi = {0.3, 0.4},
	};
	auto sandbox = TempDirectory::create("gqsp");
	REQUIRE(sandbox);
	auto const tmp = sandbox->child("input.json");
	REQUIRE(tmp);
	auto const write_result = write_sample_to_disk(sample, *tmp);
	REQUIRE_FALSE(write_result);

	auto const parse = utils::reader::json::read_json_input(*tmp);
	REQUIRE(parse);

	auto const& parsed_variant = *parse;
	REQUIRE(std::holds_alternative<utils::reader::json::GQSPPhaseAngles>(
			parsed_variant));
	auto const& parsed =
			std::get<utils::reader::json::GQSPPhaseAngles>(parsed_variant);
	REQUIRE(parsed.phi == sample.phi);
	REQUIRE(parsed.psi == sample.psi);
}

TEST_CASE("read_json_input rejects legacy generalized keys",
          "[io][json_reader]") {
	SECTION("theta is rejected") {
		auto sandbox = TempDirectory::create("gqsp-legacy-theta");
		REQUIRE(sandbox);
		auto const tmp = sandbox->child("input.json");
		REQUIRE(tmp);
		{
			std::ofstream out(*tmp);
			out << R"({"theta":[0.1,0.2],"psi":[0.3,0.4]})";
		}

		auto const parse = utils::reader::json::read_json_input(*tmp);
		REQUIRE_FALSE(parse);
		REQUIRE(parse.error().find("'theta' or 'lambda'") != std::string::npos);
	}

	SECTION("lambda is rejected") {
		auto sandbox = TempDirectory::create("gqsp-legacy-lambda");
		REQUIRE(sandbox);
		auto const tmp = sandbox->child("input.json");
		REQUIRE(tmp);
		{
			std::ofstream out(*tmp);
			out << R"({"phi":[0.1,0.2],"psi":[0.3,0.4],"lambda":0.5})";
		}

		auto const parse = utils::reader::json::read_json_input(*tmp);
		REQUIRE_FALSE(parse);
		REQUIRE(parse.error().find("'theta' or 'lambda'") != std::string::npos);
	}
}

TEST_CASE("read_json_input parses polynomials", "[io][json_reader]") {
	utils::reader::json::Polynomial const sample{
			.coefficients = {1.0, -0.5, 0.25},
			.basis = utils::reader::json::Basis::Laurent,
			.parameters = {2.0, 3.0},
			.minimum_order = -1,
	};
	auto sandbox = TempDirectory::create("poly");
	REQUIRE(sandbox);
	auto const tmp = sandbox->child("input.json");
	REQUIRE(tmp);
	auto const write_result = write_sample_to_disk(sample, *tmp);
	REQUIRE_FALSE(write_result);

	auto const parse = utils::reader::json::read_json_input(*tmp);
	REQUIRE(parse);

	auto const& parsed_variant = *parse;
	REQUIRE(
			std::holds_alternative<utils::reader::json::Polynomial>(parsed_variant));
	auto const& parsed =
			std::get<utils::reader::json::Polynomial>(parsed_variant);
	REQUIRE(parsed == sample);
}

TEST_CASE("read_json_input surfaces parsing errors", "[io][json_reader]") {
	auto sandbox = TempDirectory::create("invalid");
	REQUIRE(sandbox);
	auto const tmp = sandbox->child("input.json");
	REQUIRE(tmp);
	{
		std::ofstream out(*tmp);
		out << "{not valid json]";
	}

	auto const parse = utils::reader::json::read_json_input(*tmp);
	REQUIRE_FALSE(parse);
	REQUIRE_FALSE(parse.error().empty());
}
