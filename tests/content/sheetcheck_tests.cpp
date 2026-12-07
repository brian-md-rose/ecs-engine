#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>

#include "content/sheetcheck.hpp"

TEST_CASE("Sheet manifests that cannot load are reported with their path", "[content]")
{
	const std::filesystem::path folder = std::filesystem::temp_directory_path() / "engine_sheetcheck_tests";
	std::filesystem::remove_all(folder);
	std::filesystem::create_directories(folder / "sprites");
	std::ofstream(folder / "sprites" / "bad.sheet") << "# a sheet\nsprite hero hero_missing.png 8 8 1\n";
	std::ofstream(folder / "sprites" / "worse.sheet") << "# a sheet\nfrobnicate everything\n";
	std::ofstream(folder / "sprites" / "empty.sheet") << "# nothing here\n";

	engine::ecs::Issues issues;
	engine::content::CheckSheets(folder, issues);
	REQUIRE(issues.errors.size() == 2);
	CHECK(issues.errors[0].path.rfind("sprites/bad.sheet", 0) == 0);
	CHECK(issues.errors[1].path.rfind("sprites/worse.sheet", 0) == 0);

	engine::ecs::Issues missing;
	engine::content::CheckSheets(folder / "nowhere", missing);
	CHECK(missing.errors.size() == 1);
	std::filesystem::remove_all(folder);
}
