#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <fstream>

#include "graphics/spritelibraryfile.hpp"

TEST_CASE("Sheet files load in order, a later one overriding an earlier one", "[sprites]")
{
	namespace fs = std::filesystem;
	const fs::path folder = fs::temp_directory_path() / "engine_spritelibrary_tests";
	fs::remove_all(folder);
	fs::create_directories(folder);
	std::ofstream(folder / "base.pixels") << "color X 255 0 0\nsprite flag 2 2\nXX\nXX\nsprite dot 1 1\nX\n";
	std::ofstream(folder / "mod.pixels") << "color O 0 0 255\nsprite flag 3 1\nOOO\n";
	std::ofstream(folder / "broken.pixels") << "frobnicate\n";

	engine::graphics::SpriteLibrary library;
	const std::array files{folder / "base.pixels", folder / "broken.pixels", folder / "nowhere.pixels",
	                       folder / "mod.pixels"};
	const auto problems = engine::graphics::LoadSpriteFiles(library, files);
	CHECK(problems.size() == 2);
	CHECK(library.Count() == 2);
	CHECK(library.Region("flag")->width == 3);
	CHECK(library.Source("flag") == (folder / "mod.pixels").generic_string());
	CHECK(library.Source("dot") == (folder / "base.pixels").generic_string());
	fs::remove_all(folder);
}
