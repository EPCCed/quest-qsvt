#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <h5pp/h5pp.h>
#include <Eigen/Dense>

#include <state_vector_io.hpp>
#include "test_helpers.hpp"

using utils::io::state_vector::read_state_vector;
using utils::io::state_vector::StateIoError;
using utils::io::state_vector::write_state_vector;

namespace {
using test::support::TempDirectory;

auto make_sandbox(std::string_view prefix) -> TempDirectory {
	auto sandbox = TempDirectory::create(prefix);
	REQUIRE(sandbox);
	return std::move(*sandbox);
}

auto child_path(TempDirectory const& sandbox, std::string_view name)
		-> std::filesystem::path {
	auto child = sandbox.child(name);
	REQUIRE(child);
	return std::move(*child);
}
}  // namespace

TEST_CASE("state vector I/O round-trips complex amplitudes",
          "[state-vector-io][roundtrip]") {
	auto sandbox = make_sandbox("state-complex");
	auto const tmp = child_path(sandbox, "state-complex.h5");
	Eigen::VectorXcd expected(4);
	expected(0) = {0.5, 0.0};
	expected(1) = {-0.25, 0.75};
	expected(2) = {0.0, -0.5};
	expected(3) = {0.125, 0.25};

	auto const write_res = write_state_vector(tmp, expected);
	REQUIRE(write_res);

	auto const read_res = read_state_vector(tmp);
	REQUIRE(read_res);
	CHECK_THAT(test::support::dense_abs_diffs(*read_res, expected),
	           Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, 1e-12)));
}

TEST_CASE("state vector I/O round-trips real amplitudes",
          "[state-vector-io][roundtrip]") {
	auto sandbox = make_sandbox("state-real");
	auto const tmp = child_path(sandbox, "state-real.h5");
	Eigen::VectorXd real(3);
	real << 0.25, -0.5, 0.75;
	Eigen::VectorXcd expected = real.cast<std::complex<double>>();

	REQUIRE(write_state_vector(tmp, expected));
	auto const read_res = read_state_vector(tmp);
	REQUIRE(read_res);
	CHECK_THAT(test::support::dense_abs_diffs(*read_res, expected),
	           Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, 1e-12)));
}

TEST_CASE("state vector reader accepts real64 datasets",
          "[state-vector-io][read]") {
	auto sandbox = make_sandbox("state-real64");
	auto const tmp = child_path(sandbox, "state-real64.h5");
	std::vector<double> payload{0.25, -0.5, 0.75, 1.0};
	{
		h5pp::File file(tmp.string(), h5pp::FileAccess::REPLACE);
		file.writeDataset(payload, "/state/vector");
		file.writeAttribute<std::int64_t>(static_cast<std::int64_t>(payload.size()),
		                                  "/state/vector", "length");
		file.writeAttribute(std::string{"real64"}, "/state/vector", "dtype");
	}

	auto const read_res = read_state_vector(tmp);
	REQUIRE(read_res);
	Eigen::VectorXcd expected =
			Eigen::Map<Eigen::VectorXd const>(
					payload.data(), static_cast<Eigen::Index>(payload.size()))
					.cast<std::complex<double>>();
	CHECK_THAT(test::support::dense_abs_diffs(*read_res, expected),
	           Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, 1e-12)));
}

TEST_CASE("state vector read failure modes", "[state-vector-io][errors]") {
	SECTION("missing file") {
		auto sandbox = make_sandbox("state-missing-file");
		auto const missing_path = child_path(sandbox, "missing.h5");
		auto const read_res = read_state_vector(missing_path);
		REQUIRE_FALSE(read_res);
		CHECK(read_res.error() == StateIoError::FileNotFound);
	}

	SECTION("dataset missing") {
		auto sandbox = make_sandbox("state-dataset-missing");
		auto const tmp = child_path(sandbox, "state-missing.h5");
		{
			h5pp::File file(tmp.string(), h5pp::FileAccess::REPLACE);
			file.writeDataset(std::vector<double>{1.0, 2.0}, "/state/not_vector");
		}
		auto const read_res = read_state_vector(tmp);
		REQUIRE_FALSE(read_res);
		CHECK(read_res.error() == StateIoError::DatasetMissing);
	}

	SECTION("dtype unsupported") {
		auto sandbox = make_sandbox("state-dtype");
		auto const tmp = child_path(sandbox, "state-dtype.h5");
		{
			h5pp::File file(tmp.string(), h5pp::FileAccess::REPLACE);
			file.writeDataset(std::vector<int>{1, 2, 3}, "/state/vector");
			file.writeAttribute<std::int64_t>(3, "/state/vector", "length");
			file.writeAttribute(std::string{"int32"}, "/state/vector", "dtype");
		}
		auto const read_res = read_state_vector(tmp);
		REQUIRE_FALSE(read_res);
		CHECK(read_res.error() == StateIoError::DtypeUnsupported);
	}

	SECTION("length mismatch") {
		auto sandbox = make_sandbox("state-length");
		auto const tmp = child_path(sandbox, "state-length.h5");
		{
			h5pp::File file(tmp.string(), h5pp::FileAccess::REPLACE);
			file.writeDataset(std::vector<double>{1.0, 2.0, 3.0}, "/state/vector");
			file.writeAttribute<std::int64_t>(5, "/state/vector", "length");
			file.writeAttribute(std::string{"real64"}, "/state/vector", "dtype");
		}
		auto const read_res = read_state_vector(tmp);
		REQUIRE_FALSE(read_res);
		CHECK(read_res.error() == StateIoError::LengthMismatch);
	}
}
