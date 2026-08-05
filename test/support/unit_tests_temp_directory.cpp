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

auto fail_remove_all(std::filesystem::path const&, std::error_code& error)
		-> std::uintmax_t {
	error = std::make_error_code(std::errc::permission_denied);
	return 0U;
}

auto throw_remove_all(std::filesystem::path const&, std::error_code&)
		-> std::uintmax_t {
	throw std::runtime_error{"injected removal failure"};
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

TEST_CASE("TempDirectory rejects length-preserving embedded NUL components",
          "[test-support][temp-directory]") {
	auto const prefix_storage = std::string{"prefix\0suffix", 13U};
	auto const prefix =
			std::string_view{prefix_storage.data(), prefix_storage.size()};
	REQUIRE(prefix.size() == prefix_storage.size());
	auto created = TempDirectory::create(prefix);
	REQUIRE_FALSE(created);
	CHECK(created.error().code == test::support::TempErrorCode::InvalidName);

	auto sandbox = unwrap(TempDirectory::create("embedded-nul-child"));
	auto const child_storage = std::string{"payload.h5\0ignored", 18U};
	auto const child =
			std::string_view{child_storage.data(), child_storage.size()};
	REQUIRE(child.size() == child_storage.size());
	auto made_child = sandbox.child(child);
	REQUIRE_FALSE(made_child);
	CHECK(made_child.error().code == test::support::TempErrorCode::InvalidName);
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

TEST_CASE("TempDirectory move assignment transfers ownership after cleanup",
		  "[test-support][temp-directory]") {
	auto target = unwrap(TempDirectory::create("move-assignment-target"));
	auto source = unwrap(TempDirectory::create("move-assignment-source"));
	auto const old_root = target.root();
	auto const source_root = source.root();

	auto& assigned = target = std::move(source);

	CHECK(&assigned == &target);
	CHECK(target.root() == source_root);
	CHECK(source.root().empty());
	CHECK_FALSE(std::filesystem::exists(old_root));
	REQUIRE(target.cleanup());
}

TEST_CASE("TempDirectory cleanup retains ownership after a removal error",
		  "[test-support][temp-directory]") {
	auto sandbox = unwrap(TempDirectory::create("cleanup-error"));
	auto const root = sandbox.root();

	test::support::detail::TempDirectoryTestAccess::set_remover(
			sandbox, fail_remove_all);
	auto cleaned = sandbox.cleanup();

	REQUIRE_FALSE(cleaned);
	CHECK(cleaned.error().code == test::support::TempErrorCode::CleanupFailure);
	CHECK(cleaned.error().system_error == std::errc::permission_denied);
	CHECK(sandbox.root() == root);
	CHECK(std::filesystem::exists(root));

	test::support::detail::TempDirectoryTestAccess::reset_remover(sandbox);
	REQUIRE(sandbox.cleanup());
	CHECK_FALSE(std::filesystem::exists(root));
	REQUIRE(sandbox.cleanup());
}

TEST_CASE("TempDirectory move assignment retains owners when cleanup fails",
		  "[test-support][temp-directory]") {
	auto target = unwrap(TempDirectory::create("move-assignment-error-target"));
	auto source = unwrap(TempDirectory::create("move-assignment-error-source"));
	auto const target_root = target.root();
	auto const source_root = source.root();

	test::support::detail::TempDirectoryTestAccess::set_remover(
			target, fail_remove_all);
	auto& assigned = target = std::move(source);

	CHECK(&assigned == &target);
	CHECK(target.root() == target_root);
	CHECK(source.root() == source_root);
	CHECK(std::filesystem::exists(target_root));
	CHECK(std::filesystem::exists(source_root));

	test::support::detail::TempDirectoryTestAccess::reset_remover(target);
	REQUIRE(target.cleanup());
	REQUIRE(source.cleanup());
}

TEST_CASE("TempDirectory move assignment contains cleanup exceptions",
		  "[test-support][temp-directory]") {
	auto target = unwrap(TempDirectory::create("move-assignment-throw-target"));
	auto source = unwrap(TempDirectory::create("move-assignment-throw-source"));
	auto const target_root = target.root();
	auto const source_root = source.root();

	test::support::detail::TempDirectoryTestAccess::set_remover(
			target, throw_remove_all);
	auto& assigned = target = std::move(source);

	CHECK(&assigned == &target);
	CHECK(target.root() == target_root);
	CHECK(source.root() == source_root);
	CHECK(std::filesystem::exists(target_root));
	CHECK(std::filesystem::exists(source_root));

	test::support::detail::TempDirectoryTestAccess::reset_remover(target);
	REQUIRE(target.cleanup());
	REQUIRE(source.cleanup());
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
