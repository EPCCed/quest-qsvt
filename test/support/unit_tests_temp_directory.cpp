#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <future>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <boost/uuid/string_generator.hpp>

#include "test_helpers.hpp"

namespace {

using test::support::TempDirectory;

auto unwrap(std::expected<TempDirectory, test::support::TempError> created)
		-> TempDirectory {
	REQUIRE(created);
	return std::move(*created);
}

TEST_CASE("TempDirectory creates UUIDv4 sandboxes with validated children",
		  "[test-support][temp-directory]") {
	auto sandbox = unwrap(TempDirectory::create("uuid-shape"));
	auto const filename = sandbox.root().filename().string();
	auto constexpr prefix = std::string_view{"quest-qsvt-uuid-shape-"};

	REQUIRE(filename.starts_with(prefix));
	auto const uuid_text = filename.substr(prefix.size());
	REQUIRE(uuid_text.size() == 36U);
	CHECK(uuid_text.at(14) == '4');
	CHECK(std::string_view{"89ab"}.contains(uuid_text.at(19)));
	CHECK(std::filesystem::is_directory(sandbox.root()));

	auto child = sandbox.child("payload.h5");
	REQUIRE(child);
	CHECK(*child == sandbox.root() / "payload.h5");
}

TEST_CASE("TempDirectory rejects unsafe prefix and child components",
		  "[test-support][temp-directory]") {
	for (auto const name : std::array<std::string_view, 7>{
				 "", ".", "..", "/absolute", "nested/name", "nested\\name", "trailing/"}) {
		CHECK_FALSE(TempDirectory::create(name));
	}

	auto sandbox = unwrap(TempDirectory::create("invalid-child"));
	for (auto const name : std::array<std::string_view, 7>{
				 "", ".", "..", "/absolute", "nested/name", "nested\\name", "trailing/"}) {
		CHECK_FALSE(sandbox.child(name));
	}
}

TEST_CASE("TempDirectory retries an atomically occupied UUID candidate",
		  "[test-support][temp-directory]") {
	auto container = unwrap(TempDirectory::create("collision-container"));
	auto constexpr first_text = "00000000-0000-4000-8000-000000000000";
	auto constexpr second_text = "11111111-1111-4111-8111-111111111111";
	auto const occupied = container.root() / (std::string{"quest-qsvt-collision-"} + first_text);
	REQUIRE(std::filesystem::create_directory(occupied));

	auto parse_uuid = boost::uuids::string_generator{};
	auto candidates = std::array{parse_uuid(first_text), parse_uuid(second_text)};
	auto next = std::size_t{0};
	auto claimed = test::support::detail::create_uuid_temp_directory(
			container.root(), "collision", [&] { return candidates.at(next++); });

	REQUIRE(claimed);
	CHECK(*claimed == container.root() / (std::string{"quest-qsvt-collision-"} + second_text));
	CHECK(std::filesystem::is_directory(*claimed));
}

TEST_CASE("TempDirectory converts UUID entropy exceptions to TempError",
		  "[test-support][temp-directory]") {
	auto container = unwrap(TempDirectory::create("entropy-container"));
	auto claimed = test::support::detail::create_uuid_temp_directory(
			container.root(), "entropy", []() -> boost::uuids::uuid {
				throw std::runtime_error{"entropy unavailable"};
			});

	REQUIRE_FALSE(claimed);
	CHECK(claimed.error().code == test::support::TempErrorCode::EntropyFailure);
}

TEST_CASE("TempDirectory move transfers cleanup ownership",
		  "[test-support][temp-directory]") {
	auto original = unwrap(TempDirectory::create("move"));
	auto const root = original.root();
	auto moved = std::move(original);

	CHECK(original.root().empty());
	CHECK_FALSE(original.child("unowned.txt"));
	REQUIRE(moved.cleanup());
	CHECK_FALSE(std::filesystem::exists(root));
}

TEST_CASE("TempDirectory cleanup is explicit and idempotent",
		  "[test-support][temp-directory]") {
	auto sandbox = unwrap(TempDirectory::create("cleanup"));
	auto const root = sandbox.root();
	auto nested = sandbox.child("nested");
	REQUIRE(nested);
	REQUIRE(std::filesystem::create_directory(*nested));

	REQUIRE(sandbox.cleanup());
	CHECK_FALSE(std::filesystem::exists(root));
	REQUIRE(sandbox.cleanup());
}

TEST_CASE("TempDirectory destructor removes its sandbox",
		  "[test-support][temp-directory]") {
	auto root = std::filesystem::path{};
	{
		auto sandbox = unwrap(TempDirectory::create("destructor"));
		root = sandbox.root();
		REQUIRE(std::filesystem::exists(root));
	}
	CHECK_FALSE(std::filesystem::exists(root));
}

TEST_CASE("TempDirectory creates distinct concurrent sandboxes",
		  "[test-support][temp-directory]") {
	auto tasks = std::vector<std::future<std::expected<TempDirectory, test::support::TempError>>>{};
	tasks.reserve(16U);
	for ([[maybe_unused]] auto const _ : std::views::iota(0U, 16U)) {
		tasks.push_back(std::async(std::launch::async, [] {
			return TempDirectory::create("concurrent");
		}));
	}

	auto directories = std::vector<TempDirectory>{};
	directories.reserve(tasks.size());
	for (auto& task : tasks) {
		auto created = task.get();
		REQUIRE(created);
		directories.push_back(std::move(*created));
	}

	auto roots = std::vector<std::filesystem::path>{};
	roots.reserve(directories.size());
	for (auto const& directory : directories) {
		roots.push_back(directory.root());
	}
	std::ranges::sort(roots);
	CHECK(std::ranges::adjacent_find(roots) == roots.end());
}

}  // namespace
