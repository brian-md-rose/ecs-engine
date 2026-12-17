# Content check

`engine::content` (`content/validator.hpp`) finds the mistakes in a game's content that otherwise show up when
someone walks into them: a door to a map that doesn't exist, a character standing in a wall, a line of dialogue with
a letter the font can't draw. It needs no window, so it runs in a test, in CI or from the editor. Results are
`ecs::Issues`, the same list the editor's Issues panel shows, each with a path.

```cpp
content::MapCheckOptions options;
options.maps = {"town", "cave"};
options.load = [&](std::string_view map, ecs::World& world, ecs::Issues& issues)
{
    return LoadMyMapInto(world, map, issues);      // a scene file, or whatever the game does to enter a map
};
options.startMap = "town";  options.startSpawn = "home";   // where a new game starts
options.font = &font;                                      // check every Text in the maps
ecs::Issues issues;
content::CheckMaps(options, issues);
```

If every map is a scene file, `options.load = content::SceneMapLoader(types, [](std::string_view map) { return path; })`
does it: it loads with `maps::LoadMapScene` and passes on every error and warning of the load (so scene warnings
show up in the report).

## What `CheckMaps` checks

Each map is loaded into a fresh `ecs::World` by your `load`, read, and dropped. Paths look like `maps.cave.warps[1]`;
the message gives the cell.

| Problem | Kind |
| --- | --- |
| a map that fails to load, or has no tile layer with `properties` on | error |
| a warp, spawn point or character (`GridActor`) outside the map, or on a cell that blocks the walker | error |
| a warp to a map that is not in `maps`, to a spawn point the target lacks, or (no spawn point) to a cell outside the target or blocked | error |
| two spawn points with the same name in one map | error |
| a warp, spawn point or character that cannot be walked to from where the player arrives | warning |
| a map no warp leads to that is not the start map | warning |
| text with a character the font has no glyph for | error |

"Where the player arrives" is the start spawn point plus every cell a warp lands on, so a part of a map that is only
reached by a warp from elsewhere counts. Walking uses the cells' flags: `blockedBy` (default solid and water), and
ledges (the one-way flags) can only be entered the way they point, as in `FindPath`. A character counts as reached
when the player can stand on it or on a neighbouring cell. Judged as warnings because a place the game never sends
the player to is odd, not broken (a cutscene may use it).

## Text

`CheckText(font, path, text, markup, issues)` checks one string (with `markup`, the tags are removed first; spaces
and line breaks are not looked up) and gives one error per missing character. `CheckTableText(tables, columns, font,
issues)` checks the text columns of data tables: name them as `"table.column"`. A name that is not a text column is
an error, so a renamed column doesn't silently stop being checked. Data references between tables, ranges and
required fields are already checked when the tables load ([data-tables.md](data-tables.md)).

## Sheets

`content::CheckSheets(folder, issues)` (`content/sheetcheck.hpp`, in `engine::platform` because it reads the PNGs)
loads every `.sheet` manifest under a folder and reports what the loader finds: a manifest that doesn't parse, a PNG
that is missing or the wrong size for its frames, a name used twice.

## Your own checks, and the editor

```cpp
content::Validator validator;
validator.Add("maps", [&](ecs::Issues& issues) { content::CheckMaps(options, issues); })
         .Add("sheets", [&](ecs::Issues& issues) { content::CheckSheets("game/assets", issues); })
         .Add("trainers", CheckTrainerTeams);                       // anything of the game's own
const ecs::Issues issues = validator.Run();                          // in a test, or at the end of a CI step
```

Set `EditorGameConfig::contentCheck = [&] { return validator.Run(); }` and the Issues panel gets a **Check content**
button that lists the results.
