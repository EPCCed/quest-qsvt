#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <Eigen/Dense>
#include <fmt/format.h>
#include <h5pp/h5pp.h>

#include <state_vector_io.hpp>
#include "test_helpers.hpp"

using utils::io::state_vector::read_state_vector;
using utils::io::state_vector::write_state_vector;
using utils::io::state_vector::StateIoError;

namespace {
struct TempPath {
	explicit TempPath(std::string_view prefix) {
		auto const stamp =
				std::chrono::steady_clock::now().time_since_epoch().count();
		path = std::filesystem::temp_directory_path() /
		       fmt::format("quest-qsvt-{}-{}.h5", prefix, stamp);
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
}  // namespace

TEST_CASE("state vector I/O round-trips complex amplitudes",
          "[state-vector-io][roundtrip]") {
	TempPath tmp("state-complex");
	Eigen::VectorXcd expected(4);
	expected(0) = {0.5, 0.0};
	expected(1) = {-0.25, 0.75};
	expected(2) = {0.0, -0.5};
	expected(3) = {0.125, 0.25};

	auto const write_res = write_state_vector(tmp.path, expected);
	REQUIRE(write_res);

	auto const read_res = read_state_vector(tmp.path);
	REQUIRE(read_res);
	CHECK_THAT(test::support::dense_abs_diffs(*read_res, expected),
	           Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, 1e-12)));
}

TEST_CASE("state vector I/O round-trips real amplitudes",
          "[state-vector-io][roundtrip]") {
	TempPath tmp("state-real");
	Eigen::VectorXd real(3);
	real << 0.25, -0.5, 0.75;
	Eigen::VectorXcd expected = real.cast<std::complex<double>>();

	REQUIRE(write_state_vector(tmp.path, expected));
	auto const read_res = read_state_vector(tmp.path);
	REQUIRE(read_res);
	CHECK_THAT(test::support::dense_abs_diffs(*read_res, expected),
	           Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, 1e-12)));
}

TEST_CASE("state vector reader accepts real64 datasets",
          "[state-vector-io][read]") {
	TempPath tmp("state-real64");
	std::vector<double> payload{0.25, -0.5, 0.75, 1.0};
	{
		h5pp::File file(tmp.path.string(), h5pp::FileAccess::REPLACE);
		file.writeDataset(payload, "/state/vector");
		file.writeAttribute<std::int64_t>(static_cast<std::int64_t>(payload.size()),
		                                  "/state/vector", "length");
		file.writeAttribute(std::string{"real64"}, "/state/vector", "dtype");
	}

	auto const read_res = read_state_vector(tmp.path);
	REQUIRE(read_res);
	Eigen::VectorXcd expected = Eigen::Map<Eigen::VectorXd const>(
			payload.data(), static_cast<Eigen::Index>(payload.size()))
	                               .cast<std::complex<double>>();
	CHECK_THAT(test::support::dense_abs_diffs(*read_res, expected),
	           Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, 1e-12)));
}

TEST_CASE("state vector read failure modes", "[state-vector-io][errors]") {
	SECTION("missing file") {
		auto const missing_path =
				std::filesystem::temp_directory_path() / "quest-qsvt-missing.h5";
		auto const read_res = read_state_vector(missing_path);
		REQUIRE_FALSE(read_res);
		CHECK(read_res.error() == StateIoError::FileNotFound);
	}

	SECTION("dataset missing") {
		TempPath tmp("state-missing");
		{
			h5pp::File file(tmp.path.string(), h5pp::FileAccess::REPLACE);
			file.writeDataset(std::vector<double>{1.0, 2.0}, "/state/not_vector");
		}
		auto const read_res = read_state_vector(tmp.path);
		REQUIRE_FALSE(read_res);
		CHECK(read_res.error() == StateIoError::DatasetMissing);
	}

	SECTION("dtype unsupported") {
		TempPath tmp("state-dtype");
		{
			h5pp::File file(tmp.path.string(), h5pp::FileAccess::REPLACE);
			file.writeDataset(std::vector<int>{1, 2, 3}, "/state/vector");
			file.writeAttribute<std::int64_t>(3, "/state/vector", "length");
			file.writeAttribute(std::string{"int32"}, "/state/vector", "dtype");
		}
		auto const read_res = read_state_vector(tmp.path);
		REQUIRE_FALSE(read_res);
		CHECK(read_res.error() == StateIoError::DtypeUnsupported);
	}

	SECTION("length mismatch") {
		TempPath tmp("state-length");
		{
			h5pp::File file(tmp.path.string(), h5pp::FileAccess::REPLACE);
			file.writeDataset(std::vector<double>{1.0, 2.0, 3.0}, "/state/vector");
			file.writeAttribute<std::int64_t>(5, "/state/vector", "length");
			file.writeAttribute(std::string{"real64"}, "/state/vector", "dtype");
		}
		auto const read_res = read_state_vector(tmp.path);
		REQUIRE_FALSE(read_res);
		CHECK(read_res.error() == StateIoError::LengthMismatch);
	}
}
