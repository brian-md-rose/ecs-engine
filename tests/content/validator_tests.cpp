#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "content/validator.hpp"
#include "ecs/enginecomponents.hpp"
#include "ecs/name.hpp"
#include "graphics/font.hpp"
#include "graphics/transform.hpp"
#include "grid/gridactor.hpp"
#include "maps/maps.hpp"
#include "tilemap/tilemap.hpp"

namespace
{
	using namespace engine;
	using tilemap::Cell;

	// A map drawn in text: '.' floor, '#' wall, '~' water. Spawn points, warps and characters are added by hand.
	struct MapSpec
	{
		std::vector<std::string> rows = {};
		std::vector<maps::SpawnPoint> spawns = {};
		std::vector<maps::Warp> warps = {};
		std::vector<Cell> characters = {};
		std::vector<std::string> texts = {};
		bool noLayer = false;
	};

	void Build(ecs::World& world, const MapSpec& spec)
	{
		ecs::Registry& registry = world.registry;
		if (!spec.noLayer)
		{
			const ecs::Entity tileset = registry.Create();
			registry.Add<tilemap::Tileset>(tileset, tilemap::Tileset{.source = {0, 0, 60, 20},
			                                                         .tileWidth = 20,
			                                                         .tileHeight = 20,
			                                                         .flags = {0, tilemap::kSolid, tilemap::kWater}});
			const ecs::Entity layer = registry.Create();
			registry.Add<graphics::Transform>(layer, graphics::Position{0.0F, 0.0F});
			tilemap::TileLayer tiles{.tileset = tileset, .tiles = {}};
			tilemap::ResizeLayer(tiles, static_cast<int>(spec.rows[0].size()), static_cast<int>(spec.rows.size()));
			for (std::size_t row = 0; row < spec.rows.size(); ++row)
				for (std::size_t column = 0; column < spec.rows[row].size(); ++column)
				{
					const char c = spec.rows[row][column];
					tilemap::SetTile(tiles, {static_cast<int>(column), static_cast<int>(row)},
					                 c == '#'   ? 2
					                 : c == '~' ? 3
					                            : 1);
				}
			registry.Add<tilemap::TileLayer>(layer, std::move(tiles));
		}
		for (const maps::SpawnPoint& spawn : spec.spawns)
			registry.Add<maps::SpawnPoint>(registry.Create(), spawn);
		for (const maps::Warp& warp : spec.warps)
			registry.Add<maps::Warp>(registry.Create(), warp);
		for (const Cell cell : spec.characters)
			registry.Add<grid::GridActor>(registry.Create(), grid::GridActor{.column = cell.column, .row = cell.row});
		for (const std::string& text : spec.texts)
			registry.Add<graphics::Text>(registry.Create(), graphics::Text{.value = text});
	}

	struct Game
	{
		std::map<std::string, MapSpec> maps;

		content::MapCheckOptions Options() const
		{
			content::MapCheckOptions options;
			for (const auto& [name, spec] : maps)
				options.maps.push_back(name);
			options.load = [this](std::string_view name, ecs::World& world, ecs::Issues&)
			{
				const auto it = maps.find(std::string(name));
				if (it == maps.end()) return false;
				Build(world, it->second);
				return true;
			};
			return options;
		}
	};

	bool Has(const std::vector<ecs::Issue>& list, std::string_view path, std::string_view text)
	{
		for (const ecs::Issue& issue : list)
			if (issue.path == path && issue.message.find(text) != std::string::npos) return true;
		return false;
	}

	// Two rooms, each a 5x3 floor, joined by a door in each.
	Game TwoRooms()
	{
		Game game;
		game.maps["town"] = {
		    .rows = {".....", ".....", "....."},
		    .spawns = {{.name = "home", .column = 1, .row = 1}, {.name = "door", .column = 3, .row = 1}},
		    .warps = {{.column = 4, .row = 1, .toMap = "cave", .toSpawn = "entrance"}}};
		game.maps["cave"] = {.rows = {".....", ".....", "....."},
		                     .spawns = {{.name = "entrance", .column = 0, .row = 1}},
		                     .warps = {{.column = 0, .row = 0, .toMap = "town", .toSpawn = "door"}}};
		return game;
	}
} // namespace

TEST_CASE("A consistent game has no problems", "[content]")
{
	Game game = TwoRooms();
	content::MapCheckOptions options = game.Options();
	options.startMap = "town";
	options.startSpawn = "home";
	ecs::Issues issues;
	content::CheckMaps(options, issues);
	CHECK(issues.errors.empty());
	CHECK(issues.warnings.empty());
}

TEST_CASE("Warps are checked against the maps they lead to", "[content]")
{
	Game game = TwoRooms();
	content::MapCheckOptions options;
	ecs::Issues issues;

	SECTION("a map that is not listed")
	{
		game.maps["town"].warps[0].toMap = "castle";
		options = game.Options();
		content::CheckMaps(options, issues);
		CHECK(Has(issues.errors, "maps.town.warps[0]", "'castle', which is not one of the maps"));
	}
	SECTION("a spawn point the target does not have")
	{
		game.maps["town"].warps[0].toSpawn = "back_door";
		options = game.Options();
		content::CheckMaps(options, issues);
		CHECK(Has(issues.errors, "maps.town.warps[0]", "spawn point 'back_door'"));
	}
	SECTION("a landing cell outside the target, or on a wall")
	{
		game.maps["town"].warps[0].toSpawn.clear();
		game.maps["town"].warps[0].toColumn = 9;
		options = game.Options();
		content::CheckMaps(options, issues);
		CHECK(Has(issues.errors, "maps.town.warps[0]", "outside 'cave'"));

		issues = {};
		game.maps["cave"].rows[1] = "..#..";
		game.maps["town"].warps[0].toColumn = 2;
		game.maps["town"].warps[0].toRow = 1;
		options = game.Options();
		content::CheckMaps(options, issues);
		CHECK(Has(issues.errors, "maps.town.warps[0]", "blocks the walker"));
	}
}

TEST_CASE("Things standing where nobody can stand are errors", "[content]")
{
	Game game = TwoRooms();
	game.maps["town"].rows[1] = "..#..";
	game.maps["town"].spawns[0] = {.name = "home", .column = 2, .row = 1}; // on the wall
	game.maps["town"].warps[0].column = 8;                                 // off the map
	game.maps["town"].characters = {{2, 1}};                               // in the wall
	ecs::Issues issues;
	content::CheckMaps(game.Options(), issues);
	CHECK(Has(issues.errors, "maps.town.spawns[0]", "blocks the walker"));
	CHECK(Has(issues.errors, "maps.town.warps[0]", "outside the map"));
	CHECK(Has(issues.errors, "maps.town.characters[0]", "blocks the walker"));
}

TEST_CASE("Two spawn points with one name are an error", "[content]")
{
	Game game = TwoRooms();
	game.maps["town"].spawns[1].name = "home";
	ecs::Issues issues;
	content::CheckMaps(game.Options(), issues);
	CHECK(Has(issues.errors, "maps.town.spawns[1]", "second spawn point"));
}

TEST_CASE("Places the player cannot walk to are warnings", "[content]")
{
	Game game = TwoRooms();
	// A wall splits the town; the door and a character are on the far side from the start.
	// (The cave has no way back, so nothing arrives on the far side either.)
	game.maps["cave"].warps.clear();
	game.maps["town"].rows = {"..#..", "..#..", "..#.."};
	game.maps["town"].characters = {{4, 2}};
	content::MapCheckOptions options = game.Options();
	options.startMap = "town";
	options.startSpawn = "home";
	ecs::Issues issues;
	content::CheckMaps(options, issues);
	CHECK(issues.errors.empty());
	CHECK(Has(issues.warnings, "maps.town.warps[0]", "cannot be reached"));
	CHECK(Has(issues.warnings, "maps.town.characters[0]", "cannot be reached"));
	CHECK(Has(issues.warnings, "maps.town.spawns[1]", "cannot be reached")); // 'door'
	// The cave is entered from the town's warp, so its own places are judged from there and are fine.
	CHECK_FALSE(Has(issues.warnings, "maps.cave.spawns[0]", "cannot"));
}

TEST_CASE("Water blocks like a wall, and a character is reached from the next cell", "[content]")
{
	Game game = TwoRooms();
	game.maps["town"].rows = {".....", "..~~~", "....."};
	game.maps["town"].spawns[1].row = 2;
	game.maps["town"].warps[0].column = 4;
	game.maps["town"].warps[0].row = 2;
	game.maps["town"].characters = {{3, 0}};
	content::MapCheckOptions options = game.Options();
	options.startMap = "town";
	options.startSpawn = "home";
	ecs::Issues issues;
	content::CheckMaps(options, issues);
	CHECK(issues.errors.empty());
	CHECK(issues.warnings.empty()); // the row below is reached by going round the water at the left
}

TEST_CASE("A map nothing leads to is a warning", "[content]")
{
	Game game = TwoRooms();
	game.maps["attic"] = {.rows = {"..."}, .spawns = {{.name = "a", .column = 0, .row = 0}}};
	content::MapCheckOptions options = game.Options();
	options.startMap = "town";
	options.startSpawn = "home";
	ecs::Issues issues;
	content::CheckMaps(options, issues);
	CHECK(Has(issues.warnings, "maps.attic", "no warp leads to this map"));
}

TEST_CASE("A start map and spawn that do not exist are errors", "[content]")
{
	Game game = TwoRooms();
	content::MapCheckOptions options = game.Options();
	ecs::Issues issues;
	options.startMap = "nowhere";
	content::CheckMaps(options, issues);
	CHECK(Has(issues.errors, "maps.nowhere", "start map"));

	issues = {};
	options.startMap = "town";
	options.startSpawn = "nope";
	content::CheckMaps(options, issues);
	CHECK(Has(issues.errors, "maps.town", "no spawn point called 'nope'"));
}

TEST_CASE("A map that fails to load or has no tile layer is reported", "[content]")
{
	Game game = TwoRooms();
	game.maps["bare"] = {.rows = {"."}, .noLayer = true};
	content::MapCheckOptions options = game.Options();
	options.maps.emplace_back("missing");
	ecs::Issues issues;
	content::CheckMaps(options, issues);
	CHECK(Has(issues.errors, "maps.bare", "no tile layer"));
	CHECK(Has(issues.errors, "maps.missing", "could not be loaded"));
}

namespace
{
	graphics::BitmapFont FontWith(std::u32string_view letters)
	{
		graphics::BitmapFont font;
		for (const char32_t c : letters)
			font.SetGlyph(c, graphics::PixelRect{0, 0, 5, 7});
		return font;
	}
} // namespace

TEST_CASE("Text with a character the font lacks is an error, once per character", "[content]")
{
	const graphics::BitmapFont font = FontWith(U"abc");
	ecs::Issues issues;
	content::CheckText(font, "line", "abc a b\nc", false, issues);
	CHECK(issues.errors.empty());

	content::CheckText(font, "line", "abz zz\xC3\xA9", false, issues); // z, z, é
	REQUIRE(issues.errors.size() == 2);
	CHECK(issues.errors[0].message.find("U+007A") != std::string::npos);
	CHECK(issues.errors[1].message.find("U+00E9") != std::string::npos);

	issues = {};
	content::CheckText(font, "line", "a{c:FF0000}b{/c}{pg}c", true, issues); // tags are not text
	CHECK(issues.errors.empty());
}

TEST_CASE("Map text is checked against the font", "[content]")
{
	Game game = TwoRooms();
	game.maps["town"].texts = {"abz"};
	const graphics::BitmapFont font = FontWith(U"abc");
	content::MapCheckOptions options = game.Options();
	options.font = &font;
	ecs::Issues issues;
	content::CheckMaps(options, issues);
	REQUIRE(issues.errors.size() == 1);
	CHECK(issues.errors[0].path == "maps.town.texts[0]");
}

namespace
{
	struct Line
	{
		std::string title;
		std::vector<std::string> says;
		int level = 0;
	};
} // namespace

TEST_CASE("Text columns of data tables are checked against the font", "[content]")
{
	data::Schema<Line> schema;
	schema.Field("title", &Line::title).Field("says", &Line::says).Field("level", &Line::level);
	data::DataTables tables;
	data::Table<Line>& table = tables.Add("lines", schema);
	ecs::Issues loadIssues;
	const auto doc = core::ParseJson(R"({"rows":{"hello":{"title":"abc","says":["ab","bz"],"level":1}}})");
	REQUIRE(table.Load(*doc.value, loadIssues));

	const graphics::BitmapFont font = FontWith(U"abc");
	ecs::Issues issues;
	const std::vector<std::string> columns = {"lines.title", "lines.says"};
	content::CheckTableText(tables, columns, font, issues);
	REQUIRE(issues.errors.size() == 1);
	CHECK(issues.errors[0].path == "lines.hello.says[1]");

	issues = {};
	const std::vector<std::string> wrong = {"lines.level", "lines.nope", "nothing.title", "lines"};
	content::CheckTableText(tables, wrong, font, issues);
	CHECK(issues.errors.size() == 4);
}

TEST_CASE("A validator runs its checks in order into one list", "[content]")
{
	content::Validator validator;
	validator
	    .Add("first",
	         [](ecs::Issues& issues)
	{
		issues.errors.push_back({"a", "one"});
	})
	    .Add("second", [](ecs::Issues& issues)
	{
		issues.warnings.push_back({"b", "two"});
	});
	const ecs::Issues issues = validator.Run();
	CHECK(validator.CheckCount() == 2);
	CHECK(issues.errors.size() == 1);
	CHECK(issues.warnings.size() == 1);
}

TEST_CASE("A warp back from the far side makes it reachable", "[content]")
{
	Game game = TwoRooms();
	game.maps["town"].rows = {"..#..", "..#..", "..#.."};
	content::MapCheckOptions options = game.Options();
	options.startMap = "town";
	options.startSpawn = "home";
	ecs::Issues issues;
	content::CheckMaps(options, issues);
	// The cave's warp lands at the town's door, on the far side, so that side is a place the player can arrive.
	CHECK(issues.warnings.empty());
}

TEST_CASE("Warps are still checked in a map that has no tile layer", "[content]")
{
	Game game = TwoRooms();
	game.maps["bare"] = {
	    .rows = {"."}, .warps = {{.column = 0, .row = 0, .toMap = "castle", .toSpawn = ""}}, .noLayer = true};
	ecs::Issues issues;
	content::CheckMaps(game.Options(), issues);
	CHECK(Has(issues.errors, "maps.bare", "no tile layer"));
	CHECK(Has(issues.errors, "maps.bare.warps[0]", "'castle'"));
	CHECK_FALSE(Has(issues.errors, "maps.bare.warps[0]", "outside the map"));
}

TEST_CASE("SceneMapLoader loads map scene files and keeps their warnings", "[content]")
{
	const auto folder = std::filesystem::temp_directory_path() / "ecs_engine_content_scene_loader";
	std::filesystem::create_directories(folder);
	{
		std::ofstream out(folder / "town.scene.json", std::ios::trunc);
		out << R"({"format": 1, "entities": [
		  {"id": 1, "components": {"SpawnPoint": {"name": "home", "column": 1, "row": 1}, "NotAComponent": {}}}
		]})";
	}
	ecs::TypeRegistry types;
	ecs::RegisterEngineComponents(types);
	const content::MapLoader load = content::SceneMapLoader(
	    types, [folder](std::string_view map) { return folder / (std::string(map) + ".scene.json"); });

	ecs::World world;
	ecs::Issues issues;
	CHECK(load("town", world, issues));
	CHECK(issues.errors.empty());
	CHECK_FALSE(issues.warnings.empty());
	CHECK(maps::FindSpawn(world.registry, "home").has_value());

	ecs::World missing;
	ecs::Issues missingIssues;
	CHECK_FALSE(load("nowhere", missing, missingIssues));
	CHECK_FALSE(missingIssues.errors.empty());
}
