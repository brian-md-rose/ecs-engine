#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

#include "core/json.hpp"
#include "data/table.hpp"
#include "editor/tablegrid.hpp"

namespace
{
	using namespace engine;

	struct Monster
	{
		std::string name;
		int hp = 1;
		float speed = 1.0F;
		bool boss = false;
		std::vector<std::string> moves;
	};

	std::unique_ptr<data::Table<Monster>> MakeTable(const char* text)
	{
		data::Schema<Monster> schema;
		schema.Field("name", &Monster::name)
		    .Field("hp", &Monster::hp)
		    .Field("speed", &Monster::speed)
		    .Field("boss", &Monster::boss)
		    .Field("moves", &Monster::moves);
		auto table = std::make_unique<data::Table<Monster>>("monsters", schema);
		ecs::Issues issues;
		const auto parsed = core::ParseJson(text);
		REQUIRE(parsed.value.has_value());
		REQUIRE(table->Load(*parsed.value, issues));
		return table;
	}
} // namespace

TEST_CASE("A table grid has an id column and one per field, a row per row", "[editor][data]")
{
	const auto table = MakeTable(R"({"rows":{
		"embat":{"name":"Embat","hp":20,"speed":1.5,"boss":true,"moves":["bite","glow"]},
		"mossle":{"name":"Mossle","hp":35}}})");
	const editor::TableGrid grid = editor::BuildTableGrid(*table);
	REQUIRE(grid.columns.size() == 6);
	CHECK(grid.columns[0] == "id");
	CHECK(grid.columns[1] == "name");
	REQUIRE(grid.rows.size() == 2);
	CHECK(grid.rows[0][0] == "embat");
	CHECK(grid.rows[0][2] == "20");
	CHECK(grid.rows[0][3] == "1.5");
	CHECK(grid.rows[0][4] == "true");
	CHECK(grid.rows[0][5] == "bite, glow");
	CHECK(grid.rows[1][0] == "mossle");
	CHECK(grid.rows[1][2] == "35");
}

TEST_CASE("Filtering a table grid matches any cell, ignoring case", "[editor][data]")
{
	const auto table = MakeTable(R"({"rows":{"embat":{"name":"Embat","hp":20},"mossle":{"name":"Mossle","hp":35}}})");
	const editor::TableGrid grid = editor::BuildTableGrid(*table);
	CHECK(editor::MatchingRows(grid, "").size() == 2);
	const auto found = editor::MatchingRows(grid, "MOSS");
	REQUIRE(found.size() == 1);
	CHECK(found[0] == 1);
	CHECK(editor::MatchingRows(grid, "35").size() == 1);
	CHECK(editor::MatchingRows(grid, "zzz").empty());
}

TEST_CASE("An empty table has only the id column", "[editor][data]")
{
	const auto table = MakeTable(R"({"rows":{}})");
	const editor::TableGrid grid = editor::BuildTableGrid(*table);
	CHECK(grid.columns.size() == 1);
	CHECK(grid.rows.empty());
}

TEST_CASE("A field a row leaves out shows its default, and small numbers keep their digits", "[editor][data]")
{
	const auto table = MakeTable(R"({"rows":{
		"a":{"name":"A"},
		"b":{"name":"B","speed":0.0000004,"moves":["x"]}}})");
	const editor::TableGrid grid = editor::BuildTableGrid(*table);
	REQUIRE(grid.columns.size() == 6); // id, name, hp, speed, boss, moves
	CHECK(grid.columns[3] == "speed");
	CHECK(grid.rows[0][3] == "1");   // the struct default
	CHECK(grid.rows[0][5].empty()); // no moves
	CHECK(grid.rows[1][3] == "4e-07");
	CHECK(grid.rows[1][5] == "x");
}
