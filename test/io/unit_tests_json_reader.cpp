#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <filesystem>
#include <fstream>
#include <system_error>
#include <string>
#include <string_view>
#include <vector>
#include <variant>

#include <glaze/glaze.hpp>

#include "json_reader.hpp"

namespace {

auto make_temp_path(std::string_view prefix) -> std::filesystem::path {
	auto base = std::filesystem::temp_directory_path();
	auto pattern = std::string(prefix);

	pattern += "quest-qsvt-json";
	return base / pattern;
}

class TempFile {
  public:
	explicit TempFile(std::string_view prefix) : path{make_temp_path(prefix)} {}

	TempFile(TempFile const&) = delete;
	TempFile& operator=(TempFile const&) = delete;
	TempFile(TempFile&&) = delete;
	TempFile& operator=(TempFile&&) = delete;

	~TempFile() {
		std::error_code ec;
		std::filesystem::remove(path, ec);
	}

	std::filesystem::path path;
};

template <typename T>
auto write_sample_to_disk(T const& sample, TempFile& tmp) -> glz::error_ctx {
	return glz::write_file_json(sample, tmp.path.string(), std::string{});
}

}  // namespace

TEST_CASE("read_json_input parses QSP phase angles", "[io][json_reader]") {
	utils::reader::json::QSPPhaseAngles const sample{{0.125, -0.5, 1.25}};
	TempFile tmp{"qsp"};
	auto const write_result = write_sample_to_disk(sample, tmp);
	REQUIRE_FALSE(write_result);

	auto const parse = utils::reader::json::read_json_input(tmp.path);
	REQUIRE(parse.has_value());

	auto const& parsed_variant = parse.value();
	REQUIRE(std::holds_alternative<utils::reader::json::QSPPhaseAngles>(parsed_variant));
	auto const& parsed = std::get<utils::reader::json::QSPPhaseAngles>(parsed_variant);
	REQUIRE(parsed.angles == sample.angles);
}

TEST_CASE("read_json_input parses GQSP phase angles", "[io][json_reader]") {
	utils::reader::json::GQSPPhaseAngles const sample{{0.1, 0.2}, {0.3, 0.4}, 0.75};
	TempFile tmp{"gqsp"};
	auto const write_result = write_sample_to_disk(sample, tmp);
	REQUIRE_FALSE(write_result);

	auto const parse = utils::reader::json::read_json_input(tmp.path);
	REQUIRE(parse.has_value());

	auto const& parsed_variant = parse.value();
	REQUIRE(std::holds_alternative<utils::reader::json::GQSPPhaseAngles>(parsed_variant));
	auto const& parsed = std::get<utils::reader::json::GQSPPhaseAngles>(parsed_variant);
	REQUIRE(parsed.phi == sample.phi);
	REQUIRE(parsed.psi == sample.psi);
	REQUIRE(parsed.lambda == Catch::Approx(sample.lambda));
}

TEST_CASE("read_json_input parses polynomials", "[io][json_reader]") {
	utils::reader::json::Polynomial const sample{
	    .coefficients = {1.0, -0.5, 0.25},
	    .basis = utils::reader::json::Basis::Laurent,
	    .parameters = {2.0, 3.0},
	    .minimum_order = -1,
	};
	TempFile tmp{"poly"};
	auto const write_result = write_sample_to_disk(sample, tmp);
	REQUIRE_FALSE(write_result);

	auto const parse = utils::reader::json::read_json_input(tmp.path);
	REQUIRE(parse.has_value());

	auto const& parsed_variant = parse.value();
	REQUIRE(std::holds_alternative<utils::reader::json::Polynomial>(parsed_variant));
	auto const& parsed = std::get<utils::reader::json::Polynomial>(parsed_variant);
	REQUIRE(parsed == sample);
}

TEST_CASE("read_json_input surfaces parsing errors", "[io][json_reader]") {
	TempFile tmp{"invalid"};
	{
		std::ofstream out(tmp.path);
		out << "{not valid json]";
	}

	auto const parse = utils::reader::json::read_json_input(tmp.path);
	REQUIRE_FALSE(parse.has_value());
	REQUIRE(parse.error());
}
