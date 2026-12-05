# Typed data tables

`data/table.hpp` (`engine::data`) loads a game's rows of data (monsters, moves, items) from JSON into plain structs
by id, and reports the mistakes a hand-edited file is full of with their place, instead of crashing the game later.
The game defines the row types and describes their fields; the engine supplies the loading and the checks.

```cpp
struct Monster { std::string name; int hp = 1; std::string type; std::vector<std::string> moves; };

data::Schema<Monster> monsters;
monsters.Field("name", &Monster::name, {.required = true})
    .Field("hp", &Monster::hp, {.required = true, .min = 1, .max = 999})
    .Field("type", &Monster::type, {.refTable = "types"})       // must name a row of "types"
    .Field("moves", &Monster::moves, {.refTable = "moves"});    // each must name a row of "moves"
monsters.Check([](const Monster& m, data::RowReport& report)    // anything about a whole row
{
    if (m.moves.size() > 4) report.Error("moves", "a monster knows at most 4 moves");
});

data::DataTables& tables = world.resources.Emplace<data::DataTables>();
tables.Add("types", typeSchema);  tables.Add("moves", moveSchema);  tables.Add("monsters", monsters);

ecs::Issues issues;
if (!tables.Load("assets/data", issues)) ReportAndStop(issues);          // reads types.json, moves.json, monsters.json
const Monster& embat = tables.Find<Monster>("monsters")->Get("embat");
```

## The files

Each table is one file, `<folder>/<name>.json`. A row's key is its id, so an id cannot be written twice (the JSON
reader rejects a repeated key), and rows keep the order of the file:

```json
{
  "rows": {
    "embat":   { "name": "Embat", "hp": 40, "type": "fire", "moves": ["ember", "splash"] },
    "dribble": { "name": "Dribble", "hp": 30, "type": "water" }
  }
}
```

A field left out keeps the struct's default (unless the column is `required`). A field the schema does not know is
a warning, not an error. Field types are the ones scenes use ([scenes.md](scenes.md)): bool, integers, floats,
strings, lists of integers and lists of strings. A nested struct or an enum needs a `FieldCodec` of your own, as for
components.

## What is checked

- `required`: the field must be in the file.
- `min` and `max` on a number.
- `refTable` on a string or a list of strings: each (non-empty) value must be an id in that table. An empty string
  means "none". References are checked across tables, so they can be in any order of loading.
- `Check`: your own function for a whole row, run on rows that read without errors.

Every problem has a path such as `monsters.embat.hp` or `monsters.embat.moves`, and is an `ecs::Issues` entry, the
same type the editor's Issues panel lists. A missing or unreadable file is an error under the table's name.

## Loading is all or nothing

`DataTables::Load` reads and checks every table first, and only if everything is good do the tables change. A
mistake leaves every table with the rows it had. So the same call serves the first load (stop and say what is
wrong) and a reload while the game runs.

## Hot reload

```cpp
// in a system, a few times a second:
ecs::Issues issues;
switch (tables.ReloadIfChanged("assets/data", issues))
{
case data::DataTables::Reload::Reloaded: RebuildWhatUsesTheRows(); break;   // or compare tables.Generation()
case data::DataTables::Reload::Failed:   ShowIssues(issues); break;         // the old rows are still in use
case data::DataTables::Reload::Unchanged: break;
}
```

It looks at the files' write times, and runs `Load` when any was written, added or removed. A mistake is
reported once, not on every call: nothing is tried again until a file changes. `Generation()` counts the loads that
changed the tables, so something built from the rows can tell it is stale. Rows are held by pointer-stable
`const T*` only until the next load: keep ids, not pointers, across a reload.

The editor does this for you: see *Data tables* in [docs/editor.md](editor.md).

`Table<T>::ToJson` writes the rows back in this format. `data::FormatTableFile` and `WriteTableFile` write a document one row to a line, the form the editor saves in. Each `Column` has a `kind` (`ColumnKind`), and `data::SchemaToJson(table)` / `SchemasToJson(tables)` give the fields, types, limits and references as JSON for tools outside the engine (a Python editor or a validator can read the schema instead of repeating it).

A single `Table<T>` can be used without `DataTables` (`Load(json, issues)`), but references to other tables are then
not checked.
