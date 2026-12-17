#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "core/json.hpp"
#include "data/table.hpp"
#include "editor/tableedit.hpp"

namespace
{
	using namespace engine;

	struct Move
	{
		int power = 1;
	};

	struct Monster
	{
		std::string name;
		int hp = 1;
		float speed = 1.0F;
		bool boss = false;
		std::string kind;
		std::vector<std::string> moves;
	};

	constexpr const char* kMonsters = R"({"rows":{
		"embat":{"name":"Embat","hp":20,"moves":["bite","glow"],"note":"kept"},
		"mossle":{"name":"Mossle","hp":35}}})";
	constexpr const char* kMoves = R"({"rows":{"bite":{"power":5},"glow":{"power":2}}})";

	struct Fixture
	{
		data::DataTables tables;
		std::filesystem::path folder = std::filesystem::temp_directory_path() / "engine_tableedit_tests";

		Fixture()
		{
			std::filesystem::create_directories(folder);
			Write("monsters.json", kMonsters);
			Write("moves.json", kMoves);
			data::Schema<Move> moves;
			moves.Field("power", &Move::power, {.required = true, .min = 1, .max = 9});
			data::Schema<Monster> monsters;
			monsters.Field("name", &Monster::name, {.required = true})
			    .Field("hp", &Monster::hp, {.min = 1, .max = 999})
			    .Field("speed", &Monster::speed)
			    .Field("boss", &Monster::boss)
			    .Field("moves", &Monster::moves, {.refTable = "moves"});
			tables.Add("moves", moves);
			tables.Add("monsters", monsters);
			ecs::Issues issues;
			REQUIRE(tables.Load(folder, issues));
		}
		~Fixture() { std::filesystem::remove_all(folder); }

		void Write(const std::string& file, const std::string& text) const
		{
			std::ofstream(folder / file, std::ios::binary) << text;
		}
		[[nodiscard]] std::string Read(const std::string& file) const
		{
			std::ifstream in(folder / file, std::ios::binary);
			std::stringstream text;
			text << in.rdbuf();
			return text.str();
		}
		[[nodiscard]] const data::TableBase& Monsters() const { return *tables.FindBase("monsters"); }
		[[nodiscard]] const data::TableBase& Moves() const { return *tables.FindBase("moves"); }
	};
} // namespace

TEST_CASE("A table edit shows the file's rows as text cells", "[editor][data]")
{
	Fixture f;
	std::string error;
	const editor::TableEdit edit = *editor::TableEdit::Open(f.Monsters(), f.folder, error);
	CHECK(error.empty());
	REQUIRE(edit.RowCount() == 2);
	CHECK(edit.Columns() == std::vector<std::string>{"id", "name", "hp", "speed", "boss", "moves"});
	CHECK(edit.Cell(0, 0) == "embat");
	CHECK(edit.Cell(0, 2) == "20");
	CHECK(edit.Cell(0, 5) == "bite, glow");
	CHECK(edit.Cell(1, 3).empty()); // left out of the file: shown empty
	CHECK_FALSE(edit.Dirty());
}

TEST_CASE("Editing cells turns text into the column's type", "[editor][data]")
{
	Fixture f;
	std::string error;
	editor::TableEdit edit = *editor::TableEdit::Open(f.Monsters(), f.folder, error);

	CHECK(edit.SetCell(0, 2, "42", f.tables, error));
	CHECK(edit.SetCell(0, 3, "1.5", f.tables, error));
	CHECK(edit.SetCell(0, 4, "true", f.tables, error));
	CHECK(edit.SetCell(0, 5, "glow", f.tables, error));
	CHECK(edit.Dirty());
	const core::JsonValue doc = edit.Document();
	const core::JsonValue* embat = doc.Find("rows")->Find("embat");
	CHECK(embat->Find("hp")->AsInt() == 42);
	CHECK(embat->Find("speed")->AsDouble() == 1.5);
	CHECK(embat->Find("boss")->AsBool() == true);
	CHECK(embat->Find("moves")->Size() == 1);
	CHECK(embat->Find("note") != nullptr); // a field the schema doesn't know is kept

	SECTION("text that is not the type is refused and changes nothing")
	{
		CHECK_FALSE(edit.SetCell(0, 2, "lots", f.tables, error));
		CHECK_FALSE(error.empty());
		CHECK(edit.Cell(0, 2) == "42");
		CHECK_FALSE(edit.SetCell(0, 4, "maybe", f.tables, error));
	}
	SECTION("an empty cell removes the field")
	{
		CHECK(edit.SetCell(0, 2, "", f.tables, error));
		CHECK(edit.Cell(0, 2).empty());
		CHECK(edit.Document().Find("rows")->Find("embat")->Find("hp") == nullptr);
	}
}

TEST_CASE("Rows can be added, duplicated, moved and deleted", "[editor][data]")
{
	Fixture f;
	std::string error;
	editor::TableEdit edit = *editor::TableEdit::Open(f.Monsters(), f.folder, error);

	CHECK(edit.AddRow("fizz", error));
	CHECK(edit.RowCount() == 3);
	CHECK_FALSE(edit.AddRow("fizz", error)); // taken
	CHECK_FALSE(edit.AddRow("  ", error));
	CHECK(edit.FreshId("fizz") == "fizz_2");

	CHECK(edit.DuplicateRow(0, "embat_2", error));
	CHECK(edit.IdOf(1) == "embat_2");
	CHECK(edit.Cell(1, 1) == "Embat");

	CHECK(edit.MoveRow(1, -1));
	CHECK(edit.IdOf(0) == "embat_2");
	CHECK_FALSE(edit.MoveRow(0, -1)); // already first

	CHECK(edit.DeleteRow(0, f.tables, error));
	CHECK(edit.IdOf(0) == "embat");
	CHECK(edit.RowCount() == 3);
}

TEST_CASE("A row another table refers to cannot be deleted or renamed", "[editor][data]")
{
	Fixture f;
	std::string error;
	editor::TableEdit moves = *editor::TableEdit::Open(f.Moves(), f.folder, error);

	CHECK_FALSE(moves.DeleteRow(0, f.tables, error)); // "bite" is in embat's moves
	CHECK(error.find("monsters.embat.moves") != std::string::npos);
	CHECK_FALSE(moves.SetCell(0, 0, "nibble", f.tables, error));
	CHECK(moves.IdOf(0) == "bite");
	CHECK(moves.RowCount() == 2);
}

TEST_CASE("Saving checks the schema, writes one row to a line, and keeps unknown fields", "[editor][data]")
{
	Fixture f;
	std::string error;
	editor::TableEdit edit = *editor::TableEdit::Open(f.Monsters(), f.folder, error);

	SECTION("a value outside its range is refused and nothing is written")
	{
		REQUIRE(edit.SetCell(0, 2, "5000", f.tables, error));
		ecs::Issues issues;
		CHECK_FALSE(edit.Save(f.Monsters(), f.folder, issues));
		REQUIRE_FALSE(issues.errors.empty());
		CHECK(issues.errors[0].path == "monsters.embat.hp");
		CHECK(f.Read("monsters.json").find("5000") == std::string::npos);
		CHECK(edit.Dirty());
	}

	SECTION("a required field left empty is refused")
	{
		REQUIRE(edit.AddRow("blank", error));
		ecs::Issues issues;
		CHECK_FALSE(edit.Save(f.Monsters(), f.folder, issues));
	}

	SECTION("a good edit is written, one row to a line, and loads back")
	{
		REQUIRE(edit.SetCell(1, 2, "36", f.tables, error));
		ecs::Issues issues;
		REQUIRE(edit.Save(f.Monsters(), f.folder, issues));
		CHECK_FALSE(edit.Dirty());

		const std::string text = f.Read("monsters.json");
		CHECK(text.find("\"note\"") != std::string::npos);
		std::size_t lines = 0;
		for (const char c : text)
			lines += c == '\n' ? 1 : 0;
		CHECK(lines == 6); // {, "rows": {, two rows, }, } each end in a newline
		ecs::Issues loadIssues;
		REQUIRE(f.tables.Load(f.folder, loadIssues));
		CHECK(f.tables.Find<Monster>("monsters")->Get("mossle").hp == 36);
	}

	SECTION("saving without changes writes nothing")
	{
		const std::string before = f.Read("monsters.json");
		ecs::Issues issues;
		CHECK(edit.Save(f.Monsters(), f.folder, issues));
		CHECK(f.Read("monsters.json") == before);
	}

	SECTION("a file saved without changes is unchanged once it is in the written form")
	{
		REQUIRE(edit.SetCell(1, 2, "36", f.tables, error));
		ecs::Issues issues;
		REQUIRE(edit.Save(f.Monsters(), f.folder, issues));
		const std::string once = f.Read("monsters.json");
		editor::TableEdit again = *editor::TableEdit::Open(f.Monsters(), f.folder, error);
		CHECK(data::FormatTableFile(again.Document(), once) + "\n" == once); // stable once written
	}
}

TEST_CASE("A table's schema is exported as JSON", "[editor][data]")
{
	Fixture f;
	const core::JsonValue schema = data::SchemaToJson(f.Monsters());
	CHECK(schema.Find("table")->AsString() == "monsters");
	const core::JsonValue* columns = schema.Find("columns");
	REQUIRE(columns->Size() == 5);
	CHECK((*columns)[1].Find("name")->AsString() == "hp");
	CHECK((*columns)[1].Find("type")->AsString() == "integer");
	CHECK((*columns)[1].Find("max")->AsDouble() == 999.0);
	CHECK((*columns)[4].Find("type")->AsString() == "text list");
	CHECK((*columns)[4].Find("refTable")->AsString() == "moves");
	CHECK(data::SchemasToJson(f.tables).Find("tables")->Size() == 2);
}

TEST_CASE("A file's other top-level keys survive a save", "[editor][data]")
{
	Fixture f;
	f.Write("monsters.json", R"({"version":2,"rows":{"embat":{"name":"Embat","hp":20}},"notes":["a","b"]})");
	std::string error;
	editor::TableEdit edit = *editor::TableEdit::Open(f.Monsters(), f.folder, error);
	REQUIRE(edit.SetCell(0, 2, "21", f.tables, error));
	ecs::Issues issues;
	REQUIRE(edit.Save(f.Monsters(), f.folder, issues));

	const core::JsonResult written = core::ParseJson(f.Read("monsters.json"));
	REQUIRE(written.value.has_value());
	CHECK(written.value->Find("version")->AsInt() == 2);
	CHECK(written.value->Find("notes")->Size() == 2);
	CHECK(written.value->Find("rows")->Find("embat")->Find("hp")->AsInt() == 21);
	// Written once, it reads back as the same document.
	CHECK(data::FormatTableFile(*written.value) + "\n" == f.Read("monsters.json"));
}

TEST_CASE("Putting a cell back to what it was is not a change", "[editor][data]")
{
	Fixture f;
	std::string error;
	editor::TableEdit edit = *editor::TableEdit::Open(f.Monsters(), f.folder, error);
	REQUIRE(edit.SetCell(0, 2, "21", f.tables, error));
	CHECK(edit.Dirty());
	REQUIRE(edit.SetCell(0, 2, "20", f.tables, error));
	CHECK_FALSE(edit.Dirty());
}

TEST_CASE("A key written before rows stays before it", "[editor][data]")
{
	Fixture f;
	f.Write("monsters.json", R"({"version":2,"rows":{"embat":{"name":"Embat"}},"notes":1})");
	std::string error;
	editor::TableEdit edit = *editor::TableEdit::Open(f.Monsters(), f.folder, error);
	CHECK_FALSE(edit.Dirty());
	REQUIRE(edit.SetCell(0, 2, "3", f.tables, error));
	ecs::Issues issues;
	REQUIRE(edit.Save(f.Monsters(), f.folder, issues));
	const std::string text = f.Read("monsters.json");
	CHECK(text.find("\"version\"") < text.find("\"rows\""));
	CHECK(text.find("\"rows\"") < text.find("\"notes\""));
}

TEST_CASE("A document with no rows is written with an empty rows", "[editor][data]")
{
	const core::JsonResult doc = core::ParseJson(R"({"version":1})");
	REQUIRE(doc.value.has_value());
	CHECK(data::FormatTableFile(*doc.value) == "{\n  \"rows\": {},\n  \"version\": 1\n}");
}

TEST_CASE("A file that cannot be read is not opened for editing", "[editor][data]")
{
	Fixture f;
	f.Write("monsters.json", "{ not json");
	std::string error;
	CHECK_FALSE(editor::TableEdit::Open(f.Monsters(), f.folder, error).has_value());
	CHECK_FALSE(error.empty());

	SECTION("a missing file opens with the loaded rows")
	{
		std::filesystem::remove(f.folder / "monsters.json");
		error.clear();
		const auto edit = editor::TableEdit::Open(f.Monsters(), f.folder, error);
		REQUIRE(edit.has_value());
		CHECK(edit->RowCount() == 2);
		CHECK(error.empty());
	}
}

TEST_CASE("Integer lists and JSON cells are read from text", "[editor][data]")
{
	struct Spawn
	{
		std::vector<int> levels;
	};
	data::Schema<Spawn> schema;
	schema.Field("levels", &Spawn::levels);
	data::Table<Spawn> table("spawns", schema);
	data::DataTables none;
	std::string error;
	editor::TableEdit edit(table, *core::ParseJson(R"({"rows":{"a":{}}})").value);
	CHECK(edit.KindOf(1) == data::ColumnKind::IntegerList);
	REQUIRE(edit.SetCell(0, 1, "3, 5,8", none, error));
	CHECK(edit.Cell(0, 1) == "3, 5, 8");
	CHECK_FALSE(edit.SetCell(0, 1, "3, x", none, error));
	CHECK(edit.Cell(0, 1) == "3, 5, 8");
}

TEST_CASE("Saving one cell leaves the other rows' hand formatting alone", "[editor][data]")
{
	Fixture f;
	f.Write("monsters.json",
	        "{\n  \"rows\": {\n    \"embat\":  { \"name\":  \"Embat\",  \"hp\": 20 },\n"
	        "    \"mossle\": { \"name\":  \"Mossle\", \"hp\": 35 }\n  }\n}\n");
	std::string error;
	editor::TableEdit edit = *editor::TableEdit::Open(f.Monsters(), f.folder, error);
	REQUIRE(edit.SetCell(0, 2, "21", f.tables, error));
	ecs::Issues issues;
	REQUIRE(edit.Save(f.Monsters(), f.folder, issues));

	CHECK(f.Read("monsters.json") ==
	      "{\n  \"rows\": {\n    \"embat\": {\"name\":\"Embat\",\"hp\":21},\n"
	      "    \"mossle\": { \"name\":  \"Mossle\", \"hp\": 35 }\n  }\n}\n");
}
