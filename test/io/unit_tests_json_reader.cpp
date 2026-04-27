#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <string>
#include <string_view>
#include <vector>
#include <variant>

#include <fmt/format.h>
#include <glaze/glaze.hpp>

#include "json_reader.hpp"

namespace {

class TempPath {
  public:
	explicit TempPath(std::string_view prefix) {
		auto const stamp =
				std::chrono::steady_clock::now().time_since_epoch().count();
		path = std::filesystem::temp_directory_path() /
					 fmt::format("quest-qsvt-json-{}-{}.json", prefix, stamp);
	}

	TempPath(TempPath const&) = delete;
	auto operator=(TempPath const&) -> TempPath& = delete;
	TempPath(TempPath&&) = delete;
	auto operator=(TempPath&&) -> TempPath& = delete;

	~TempPath() {
		std::error_code ec;
		std::filesystem::remove(path, ec);
	}

	std::filesystem::path path;
};

template <typename T>
auto write_sample_to_disk(T const& sample, TempPath& tmp) -> glz::error_ctx {
	return glz::write_file_json(sample, tmp.path.string(), std::string{});
}

}  // namespace

TEST_CASE("read_json_input parses QSP phase angles", "[io][json_reader]") {
	utils::reader::json::QSPPhaseAngles const sample{{0.125, -0.5, 1.25}};
	TempPath tmp{"qsp"};
	auto const write_result = write_sample_to_disk(sample, tmp);
	REQUIRE_FALSE(write_result);

	auto const parse = utils::reader::json::read_json_input(tmp.path);
	REQUIRE(parse);

	auto const& parsed_variant = *parse;
	REQUIRE(std::holds_alternative<utils::reader::json::QSPPhaseAngles>(parsed_variant));
	auto const& parsed = std::get<utils::reader::json::QSPPhaseAngles>(parsed_variant);
	REQUIRE(parsed.angles == sample.angles);
}

TEST_CASE("read_json_input parses GQSP phase angles", "[io][json_reader]") {
	utils::reader::json::GQSPPhaseAngles const sample{
			.phi = {0.1, 0.2},
			.psi = {0.3, 0.4},
	};
	TempPath tmp{"gqsp"};
	auto const write_result = write_sample_to_disk(sample, tmp);
	REQUIRE_FALSE(write_result);

	auto const parse = utils::reader::json::read_json_input(tmp.path);
	REQUIRE(parse);

	auto const& parsed_variant = *parse;
	REQUIRE(std::holds_alternative<utils::reader::json::GQSPPhaseAngles>(parsed_variant));
	auto const& parsed = std::get<utils::reader::json::GQSPPhaseAngles>(parsed_variant);
	REQUIRE(parsed.phi == sample.phi);
	REQUIRE(parsed.psi == sample.psi);
}

TEST_CASE("read_json_input rejects legacy generalized keys",
          "[io][json_reader]") {
	SECTION("theta is rejected") {
		TempPath tmp{"gqsp-legacy-theta"};
		{
			std::ofstream out(tmp.path);
			out << R"({"theta":[0.1,0.2],"psi":[0.3,0.4]})";
		}

		auto const parse = utils::reader::json::read_json_input(tmp.path);
		REQUIRE_FALSE(parse);
		REQUIRE(parse.error().find("'theta' or 'lambda'") != std::string::npos);
	}

	SECTION("lambda is rejected") {
		TempPath tmp{"gqsp-legacy-lambda"};
		{
			std::ofstream out(tmp.path);
			out << R"({"phi":[0.1,0.2],"psi":[0.3,0.4],"lambda":0.5})";
		}

		auto const parse = utils::reader::json::read_json_input(tmp.path);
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
	TempPath tmp{"poly"};
	auto const write_result = write_sample_to_disk(sample, tmp);
	REQUIRE_FALSE(write_result);

	auto const parse = utils::reader::json::read_json_input(tmp.path);
	REQUIRE(parse);

	auto const& parsed_variant = *parse;
	REQUIRE(std::holds_alternative<utils::reader::json::Polynomial>(parsed_variant));
	auto const& parsed = std::get<utils::reader::json::Polynomial>(parsed_variant);
	REQUIRE(parsed == sample);
}

TEST_CASE("read_json_input surfaces parsing errors", "[io][json_reader]") {
	TempPath tmp{"invalid"};
	{
		std::ofstream out(tmp.path);
		out << "{not valid json]";
	}

	auto const parse = utils::reader::json::read_json_input(tmp.path);
	REQUIRE_FALSE(parse);
	REQUIRE_FALSE(parse.error().empty());
}
