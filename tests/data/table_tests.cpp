#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "core/assetsource.hpp"
#include "core/json.hpp"
#include "data/table.hpp"
#include "memorysource.hpp"

namespace
{
	using namespace engine;
	using data::DataTables;
	using data::Schema;
	using data::Table;

	struct Move
	{
		std::string name;
		int power = 0;
	};

	struct Weather
	{
		float chance = 0.5f;
		double wind = 0;
		unsigned char level = 1;
	};

	struct Monster
	{
		std::string name;
		int hp = 1;
		float speed = 1.0f;
		bool legendary = false;
		std::string type;
		std::vector<std::string> moves;
	};

	Schema<Move> MoveSchema()
	{
		Schema<Move> schema;
		schema.Field("name", &Move::name, {.required = true}).Field("power", &Move::power, {.min = 0, .max = 200});
		return schema;
	}

	Schema<Monster> MonsterSchema()
	{
		Schema<Monster> schema;
		schema.Field("name", &Monster::name, {.required = true})
		    .Field("hp", &Monster::hp, {.required = true, .min = 1, .max = 999})
		    .Field("speed", &Monster::speed)
		    .Field("legendary", &Monster::legendary)
		    .Field("type", &Monster::type, {.refTable = "types"})
		    .Field("moves", &Monster::moves, {.refTable = "moves"});
		return schema;
	}

	core::JsonValue Parse(const std::string& text)
	{
		core::JsonResult result = core::ParseJson(text);
		REQUIRE(result.value.has_value());
		return std::move(*result.value);
	}

	bool HasError(const ecs::Issues& issues, const std::string& path)
	{
		for (const ecs::Issue& issue : issues.errors)
		{
			if (issue.path == path) return true;
		}
		return false;
	}

	struct TempFolder
	{
		std::filesystem::path path;
		explicit TempFolder(const std::string& name)
		    : path(std::filesystem::temp_directory_path() / ("ecs_engine_data_" + name))
		{
			std::filesystem::remove_all(path);
			std::filesystem::create_directories(path);
		}
		~TempFolder() { std::filesystem::remove_all(path); }

		void Write(const std::string& file, const std::string& text) const
		{
			std::ofstream out(path / file);
			out << text;
		}
	};

	constexpr const char* kTypes = R"({ "rows": { "fire": { "name": "Fire" }, "water": { "name": "Water" } } })";
	constexpr const char* kMoves = R"({ "rows": { "ember": { "name": "Ember", "power": 40 },
	                                              "splash": { "name": "Splash" } } })";
	constexpr const char* kMonsters = R"({ "rows": {
	  "embat": { "name": "Embat", "hp": 40, "speed": 1.5, "type": "fire", "moves": ["ember", "splash"] },
	  "dribble": { "name": "Dribble", "hp": 30, "type": "water", "legendary": true } } })";

	DataTables MakeTables()
	{
		DataTables tables;
		struct Type
		{
			std::string name;
		};
		Schema<Type> typeSchema;
		typeSchema.Field("name", &Type::name, {.required = true});
		tables.Add("types", typeSchema);
		tables.Add("moves", MoveSchema());
		tables.Add("monsters", MonsterSchema());
		return tables;
	}
} // namespace

TEST_CASE("A table reads rows by id, in file order, with defaults for what is left out", "[data]")
{
	Table<Monster> table("monsters", MonsterSchema());
	ecs::Issues issues;
	REQUIRE(table.Load(Parse(kMonsters), issues));
	CHECK(issues.Ok());
	CHECK(table.Size() == 2);
	REQUIRE(table.Find("embat") != nullptr);
	CHECK(table.Find("embat")->name == "Embat");
	CHECK(table.Find("embat")->hp == 40);
	CHECK(table.Find("embat")->speed == 1.5f);
	CHECK(table.Find("embat")->moves == std::vector<std::string>{"ember", "splash"});
	CHECK(table.Find("dribble")->legendary);
	CHECK(table.Find("dribble")->speed == 1.0f); // the struct's default
	CHECK(table.Find("nobody") == nullptr);
	CHECK(table.Contains("dribble"));
	REQUIRE(table.Rows().size() == 2);
	CHECK(table.Rows()[0].id == "embat");
	CHECK(table.Get("dribble").hp == 30);
	CHECK(table.Ids() == std::vector<std::string>{"embat", "dribble"});
}

TEST_CASE("Mistakes are reported with the row and field they are in", "[data]")
{
	Table<Monster> table("monsters", MonsterSchema());
	ecs::Issues issues;
	CHECK_FALSE(table.Load(Parse(R"({ "rows": {
	  "a": { "name": "A" },
	  "b": { "name": "B", "hp": 0 },
	  "c": { "name": "C", "hp": 1000 },
	  "d": { "name": 5, "hp": 10 },
	  "e": { "name": "E", "hp": "ten" },
	  "f": 7,
	  "g": { "name": "G", "hp": 10, "colour": "red" } } })"),
	                       issues));
	CHECK(HasError(issues, "monsters.a.hp"));   // required, missing
	CHECK(HasError(issues, "monsters.b.hp"));   // below the minimum
	CHECK(HasError(issues, "monsters.c.hp"));   // above the maximum
	CHECK(HasError(issues, "monsters.d.name")); // wrong kind
	CHECK(HasError(issues, "monsters.e.hp"));
	CHECK(HasError(issues, "monsters.f"));
	CHECK_FALSE(HasError(issues, "monsters.g.hp"));
	REQUIRE(issues.warnings.size() == 1); // the unknown field on g does not stop it
	CHECK(issues.warnings[0].path == "monsters.g.colour");
	CHECK(table.Size() == 0);
}

TEST_CASE("A table that fails to load keeps the rows it had", "[data]")
{
	Table<Move> table("moves", MoveSchema());
	ecs::Issues issues;
	REQUIRE(table.Load(Parse(kMoves), issues));
	CHECK_FALSE(table.Load(Parse(R"({ "rows": { "ember": { "name": "Ember", "power": 9999 } } })"), issues));
	CHECK(table.Size() == 2);
	CHECK(table.Find("ember")->power == 40);
}

TEST_CASE("A document that is not a table is an error", "[data]")
{
	Table<Move> table("moves", MoveSchema());
	ecs::Issues issues;
	CHECK_FALSE(table.Load(Parse("[1, 2]"), issues));
	CHECK_FALSE(table.Load(Parse(R"({ "rows": [] })"), issues));
	CHECK_FALSE(table.Load(Parse("{}"), issues));
	CHECK(issues.errors.size() == 3);
	ecs::Issues extra;
	CHECK(table.Load(Parse(R"({ "version": 1, "rows": {}, "note": "x" })"), extra));
	CHECK(extra.warnings.size() == 1); // "note"; version is allowed
}

TEST_CASE("A custom row check can reject a row", "[data]")
{
	Schema<Move> schema = MoveSchema();
	schema.Check([](const Move& move, data::RowReport& report)
	{
		if (move.name == "Cheat") report.Error("name", "not a move");
		if (move.power > 150) report.Warning("power", "very strong");
	});
	Table<Move> table("moves", schema);
	ecs::Issues issues;
	CHECK_FALSE(
	    table.Load(Parse(R"({ "rows": { "x": { "name": "Cheat" }, "y": { "name": "Big", "power": 160 } } })"), issues));
	CHECK(HasError(issues, "moves.x.name"));
	CHECK(issues.warnings.size() == 1);
	CHECK(issues.warnings[0].path == "moves.y.power");
}

TEST_CASE("A table saves back to the document it was read from", "[data]")
{
	Table<Monster> table("monsters", MonsterSchema());
	ecs::Issues issues;
	REQUIRE(table.Load(Parse(kMonsters), issues));
	Table<Monster> again("monsters", MonsterSchema());
	REQUIRE(again.Load(table.ToJson(), issues));
	REQUIRE(again.Size() == 2);
	CHECK(again.Find("embat")->moves.size() == 2);
	CHECK(again.Find("dribble")->legendary);
	CHECK(again.ToJson() == table.ToJson());
}

TEST_CASE("DataTables loads every table from a folder and checks the references between them", "[data]")
{
	const TempFolder folder("good");
	folder.Write("types.json", kTypes);
	folder.Write("moves.json", kMoves);
	folder.Write("monsters.json", kMonsters);

	DataTables tables = MakeTables();
	ecs::Issues issues;
	REQUIRE(tables.Load(folder.path, issues));
	CHECK(issues.Ok());
	CHECK(tables.Generation() == 1);
	const Table<Monster>* monsters = tables.Find<Monster>("monsters");
	REQUIRE(monsters != nullptr);
	CHECK(monsters->Find("embat")->type == "fire");
	CHECK(tables.Find<Monster>("moves") == nullptr); // a table of another row type
	CHECK(tables.Find<Move>("nope") == nullptr);
	CHECK(tables.TableCount() == 3);
}

TEST_CASE("A reference to a row that does not exist is an error and nothing changes", "[data]")
{
	const TempFolder folder("badref");
	folder.Write("types.json", kTypes);
	folder.Write("moves.json", kMoves);
	folder.Write("monsters.json", kMonsters);
	DataTables tables = MakeTables();
	ecs::Issues first;
	REQUIRE(tables.Load(folder.path, first));

	folder.Write("monsters.json", R"({ "rows": {
	  "embat": { "name": "Embat", "hp": 40, "type": "grass", "moves": ["ember", "tackle"] } } })");
	ecs::Issues issues;
	CHECK_FALSE(tables.Load(folder.path, issues));
	CHECK(HasError(issues, "monsters.embat.type"));
	CHECK(HasError(issues, "monsters.embat.moves"));
	CHECK(tables.Find<Monster>("monsters")->Size() == 2); // the old rows
	CHECK(tables.Generation() == 1);
}

TEST_CASE("A reference to a table that was never added is an error", "[data]")
{
	const TempFolder folder("notable");
	folder.Write("monsters.json", R"({ "rows": { "a": { "name": "A", "hp": 5, "type": "fire" } } })");
	DataTables tables;
	tables.Add("monsters", MonsterSchema());
	ecs::Issues issues;
	CHECK_FALSE(tables.Load(folder.path, issues));
	CHECK(HasError(issues, "monsters.a.type"));
}

TEST_CASE("A missing or broken file is an error under the table's name", "[data]")
{
	const TempFolder folder("badfile");
	folder.Write("types.json", kTypes);
	folder.Write("moves.json", "{ not json");
	// monsters.json is missing
	DataTables tables = MakeTables();
	ecs::Issues issues;
	CHECK_FALSE(tables.Load(folder.path, issues));
	CHECK(HasError(issues, "moves"));
	CHECK(HasError(issues, "monsters"));
	CHECK(tables.Generation() == 0);
}

TEST_CASE("An empty reference means none", "[data]")
{
	const TempFolder folder("empty");
	folder.Write("types.json", kTypes);
	folder.Write("moves.json", kMoves);
	folder.Write("monsters.json", R"({ "rows": { "a": { "name": "A", "hp": 5, "type": "", "moves": [] } } })");
	DataTables tables = MakeTables();
	ecs::Issues issues;
	CHECK(tables.Load(folder.path, issues));
}

TEST_CASE("ReloadIfChanged reloads when a file is written and reports a mistake once", "[data][reload]")
{
	const TempFolder folder("reload");
	folder.Write("types.json", kTypes);
	folder.Write("moves.json", kMoves);
	folder.Write("monsters.json", kMonsters);
	DataTables tables = MakeTables();
	ecs::Issues issues;
	CHECK(tables.ReloadIfChanged(folder.path, issues) ==
	      DataTables::Reload::Reloaded); // never loaded: counts as changed
	CHECK(tables.ReloadIfChanged(folder.path, issues) == DataTables::Reload::Unchanged);

	folder.Write("monsters.json", R"({ "rows": { "embat": { "name": "Embat 2", "hp": 41 } } })");
	// Make sure the write time moves on even on a coarse file system clock.
	std::filesystem::last_write_time(folder.path / "monsters.json",
	                                 std::filesystem::file_time_type::clock::now() + std::chrono::seconds(5));
	CHECK(tables.ReloadIfChanged(folder.path, issues) == DataTables::Reload::Reloaded);
	CHECK(tables.Find<Monster>("monsters")->Find("embat")->hp == 41);
	CHECK(tables.Generation() == 2);

	folder.Write("monsters.json", R"({ "rows": { "embat": { "name": "Embat 3", "hp": 0 } } })");
	std::filesystem::last_write_time(folder.path / "monsters.json",
	                                 std::filesystem::file_time_type::clock::now() + std::chrono::seconds(10));
	ecs::Issues failed;
	CHECK(tables.ReloadIfChanged(folder.path, failed) == DataTables::Reload::Failed);
	CHECK(HasError(failed, "monsters.embat.hp"));
	CHECK(tables.Find<Monster>("monsters")->Find("embat")->hp == 41); // the good rows stay
	ecs::Issues again;
	CHECK(tables.ReloadIfChanged(folder.path, again) == DataTables::Reload::Unchanged); // not reported again
	CHECK(again.Ok());
}

TEST_CASE("Min and max apply to floats, doubles and small integers", "[data]")
{
	Schema<Weather> schema;
	schema.Field("chance", &Weather::chance, {.min = 0, .max = 1})
	    .Field("wind", &Weather::wind, {.min = -10.5, .max = 10.5})
	    .Field("level", &Weather::level, {.min = 1, .max = 9});
	Table<Weather> table("weather", schema);
	ecs::Issues issues;
	CHECK(table.Load(Parse(R"({ "rows": { "ok": { "chance": 1.0, "wind": -10.5, "level": 9 } } })"), issues));
	CHECK_FALSE(table.Load(Parse(R"({ "rows": {
	  "a": { "chance": 1.5 },
	  "b": { "chance": -0.1 },
	  "c": { "wind": 11 },
	  "d": { "wind": -10.6 },
	  "e": { "level": 0 },
	  "f": { "level": 10 },
	  "g": { "level": 300 } } })"),
	                       issues));
	CHECK(HasError(issues, "weather.a.chance"));
	CHECK(HasError(issues, "weather.b.chance"));
	CHECK(HasError(issues, "weather.c.wind"));
	CHECK(HasError(issues, "weather.d.wind"));
	CHECK(HasError(issues, "weather.e.level"));
	CHECK(HasError(issues, "weather.f.level"));
	CHECK(HasError(issues, "weather.g.level")); // does not fit an unsigned char at all
	CHECK(table.Find("ok") != nullptr);         // the failed load changed nothing
}

TEST_CASE("Lookups work with a string_view of a longer text", "[data]")
{
	Table<Move> table("moves", MoveSchema());
	ecs::Issues issues;
	REQUIRE(table.Load(Parse(R"({ "rows": { "a_move_with_a_rather_long_identifier_name": { "name": "Long" } } })"),
	                   issues));
	const std::string text = "xx a_move_with_a_rather_long_identifier_name yy";
	const std::string_view id = std::string_view(text).substr(3, 41);
	CHECK(table.Contains(id));
	REQUIRE(table.Find(id) != nullptr);
	CHECK(table.Get(id).name == "Long");
	CHECK_FALSE(table.Contains(std::string_view(text).substr(3, 40)));
}

TEST_CASE("A file that appears later, is fixed, or is deleted triggers a reload", "[data][reload]")
{
	const TempFolder folder("reload2");
	folder.Write("types.json", kTypes);
	folder.Write("moves.json", kMoves);
	// monsters.json does not exist yet
	DataTables tables = MakeTables();
	ecs::Issues issues;
	CHECK(tables.ReloadIfChanged(folder.path, issues) == DataTables::Reload::Failed);
	CHECK(HasError(issues, "monsters"));
	ecs::Issues quiet;
	CHECK(tables.ReloadIfChanged(folder.path, quiet) == DataTables::Reload::Unchanged); // reported once

	folder.Write("monsters.json", "{ half written");
	std::filesystem::last_write_time(folder.path / "monsters.json",
	                                 std::filesystem::file_time_type::clock::now() + std::chrono::seconds(5));
	ecs::Issues broken;
	CHECK(tables.ReloadIfChanged(folder.path, broken) == DataTables::Reload::Failed); // it appeared, but is bad
	folder.Write("monsters.json", kMonsters);
	std::filesystem::last_write_time(folder.path / "monsters.json",
	                                 std::filesystem::file_time_type::clock::now() + std::chrono::seconds(10));
	ecs::Issues fixed;
	CHECK(tables.ReloadIfChanged(folder.path, fixed) == DataTables::Reload::Reloaded); // the fix is noticed
	CHECK(tables.Find<Monster>("monsters")->Size() == 2);

	std::filesystem::remove(folder.path / "monsters.json");
	ecs::Issues gone;
	CHECK(tables.ReloadIfChanged(folder.path, gone) == DataTables::Reload::Failed); // a deleted file is a change
	CHECK(HasError(gone, "monsters"));
	CHECK(tables.Find<Monster>("monsters")->Size() == 2); // the rows stay in use
}

TEST_CASE("A list of strings must hold only strings", "[data]")
{
	Table<Monster> table("monsters", MonsterSchema());
	ecs::Issues issues;
	CHECK_FALSE(table.Load(Parse(R"({ "rows": { "a": { "name": "A", "hp": 5, "moves": ["ember", 7] } } })"), issues));
	CHECK(HasError(issues, "monsters.a.moves"));
	CHECK_FALSE(table.Load(Parse(R"({ "rows": { "b": { "name": "B", "hp": 5, "moves": "ember" } } })"), issues));
	CHECK(HasError(issues, "monsters.b.moves"));
}

namespace
{
	enum class Element : int
	{
		Fire,
		Water
	};
} // namespace

namespace engine::ecs
{
	template <> struct FieldCodec<Element>
	{
		static constexpr FieldKind kind = FieldKind::Int;
		static bool Load(Element& out, const core::JsonValue& in, const IEntityIds&, std::string& error)
		{
			const auto value = in.AsInt();
			if (!value)
			{
				error = "expected a number";
				return false;
			}
			out = static_cast<Element>(*value);
			return true;
		}
		static bool Save(const Element& in, const IEntityIds&, core::JsonValue& out, std::string&)
		{
			out = static_cast<int>(in);
			return true;
		}
	};
} // namespace engine::ecs

namespace
{
	struct Kinds
	{
		bool flag = false;
		int whole = 0;
		unsigned count = 0;
		float ratio = 0;
		std::string text;
		std::vector<std::string> names;
		std::vector<int> levels;
		Element element = Element::Fire;
	};
} // namespace

TEST_CASE("Columns know their kind, and a schema is exported as JSON", "[data]")
{
	data::Schema<Kinds> schema;
	schema.Field("flag", &Kinds::flag)
	    .Field("whole", &Kinds::whole, {.required = true, .min = 0, .max = 9})
	    .Field("count", &Kinds::count)
	    .Field("ratio", &Kinds::ratio)
	    .Field("text", &Kinds::text)
	    .Field("names", &Kinds::names, {.refTable = "names"})
	    .Field("levels", &Kinds::levels)
	    .Field("element", &Kinds::element);
	const data::Table<Kinds> table("kinds", schema);

	const auto& columns = table.Columns();
	REQUIRE(columns.size() == 8);
	CHECK(columns[0].kind == data::ColumnKind::Bool);
	CHECK(columns[1].kind == data::ColumnKind::Integer);
	CHECK(columns[2].kind == data::ColumnKind::Integer); // unsigned
	CHECK(columns[3].kind == data::ColumnKind::Number);
	CHECK(columns[4].kind == data::ColumnKind::Text);
	CHECK(columns[5].kind == data::ColumnKind::TextList);
	CHECK(columns[6].kind == data::ColumnKind::IntegerList);
	CHECK(columns[7].kind == data::ColumnKind::Other); // an enum with a codec of its own

	const core::JsonValue json = data::SchemaToJson(table);
	CHECK(json.Find("table")->AsString() == "kinds");
	const core::JsonValue* list = json.Find("columns");
	REQUIRE(list->Size() == 8);
	CHECK((*list)[1].Find("required")->AsBool() == true);
	CHECK((*list)[1].Find("min")->AsDouble() == 0.0);
	CHECK((*list)[1].Find("max")->AsDouble() == 9.0);
	CHECK((*list)[0].Find("min") == nullptr);
	CHECK((*list)[5].Find("refTable")->AsString() == "names");
	CHECK((*list)[7].Find("type")->AsString() == "other");
}

TEST_CASE("A table file is written one row to a line and reads back the same", "[data]")
{
	const core::JsonResult parsed = core::ParseJson(R"({"rows":{"a":{"x":1,"y":[1,2]},"b":{"x":2}},"extra":true})");
	REQUIRE(parsed.value.has_value());
	const std::string text = data::FormatTableFile(*parsed.value);
	CHECK(text ==
	      "{\n  \"rows\": {\n    \"a\": {\"x\":1,\"y\":[1,2]},\n    \"b\": {\"x\":2}\n  },\n  \"extra\": true\n}");
	const core::JsonResult again = core::ParseJson(text);
	REQUIRE(again.value.has_value());
	CHECK(*again.value == *parsed.value);

	const core::JsonResult empty = core::ParseJson(R"({"rows":{}})");
	CHECK(data::FormatTableFile(*empty.value) == "{\n  \"rows\": {}\n}");
}

TEST_CASE("Tables load and reload from the current asset source, not the disk", "[data][reload][assets]")
{
	const std::filesystem::path folder = "no/such/folder/on/disk";
	test::MemorySource memory;
	memory.Put(folder / "types.json", kTypes);
	memory.Put(folder / "moves.json", kMoves);
	memory.Put(folder / "monsters.json", kMonsters);
	const core::ScopedAssetSource scope(memory);

	DataTables tables = MakeTables();
	ecs::Issues issues;
	CHECK(tables.ReloadIfChanged(folder, issues) == DataTables::Reload::Reloaded);
	CHECK(tables.ReloadIfChanged(folder, issues) == DataTables::Reload::Unchanged);
	CHECK(tables.Find<Monster>("monsters")->Find("embat")->hp == 40);

	memory.Put(folder / "monsters.json", R"({ "rows": { "embat": { "name": "Embat 2", "hp": 41 } } })");
	CHECK(tables.ReloadIfChanged(folder, issues) == DataTables::Reload::Reloaded);
	CHECK(tables.Find<Monster>("monsters")->Find("embat")->hp == 41);
	CHECK(issues.errors.empty());
}
