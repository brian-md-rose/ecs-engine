# Saving a game

`save/save.hpp` (`engine::save`) is for the progress of a game: a versioned JSON file, in numbered slots, written so
that a crash or a bad save cannot lose everything, upgraded when the game's data changes, and able to hold
registered entities (a party, an inventory) without hand-written encoders. `core::SaveData` (flat `key value`
lines) stays for settings and high scores.

## The file

```json
{
  "format": 1,
  "version": 3,
  "meta": { "name": "Ada", "playtime": 5231 },
  "data": { "gold": 150 },
  "entities": { "format": 1, "entities": [ ... ] }
}
```

- `format` is the layout of this file, and the engine's. `version` is **your** data version: raise it whenever the
  shape of `data` or of a saved component changes.
- `meta` is what a slot picker shows (name, playtime, place); read it without loading the game.
- `data` is any JSON of your own. `entities` is a scene (see [scenes.md](scenes.md)) of the entities you chose to save.

## Writing and reading

```cpp
save::SaveDocument doc;
doc.version = kSaveVersion;
doc.meta.Set("name", player.name);
doc.data.Set("gold", gold);
ecs::Issues issues;
doc.entities = save::SaveEntities(registry, types, party, issues);   // the Entities to keep
save::WriteSave(save::SlotPath(saveFolder, slot), doc);

save::LoadedSave loaded = save::LoadSave(save::SlotPath(saveFolder, slot), kSaveVersion, migrations);
if (loaded.Ok()) {
    gold = *loaded.document.data.Find("gold")->AsInt();
    save::LoadEntities(registry, types, loaded.document);
}
```

`WriteSave` writes to a temporary file and renames it, so a crash leaves the old file whole. If the file already
holds a valid save it is first copied to `<file>.bak`; a file that is already bad is never copied over the good
backup. `LoadSave` falls back to the `.bak` when the main file is missing or unreadable (`usedBackup`).

`LoadStatus` says what happened: `Ok`, `Missing` (a new game), `Corrupt` (neither file could be read),
`TooNew` (written by a newer game: refused and left untouched so a downgrade does not destroy it; `WriteSave` refuses to overwrite one too) and `Failed`
(a migration failed). `message` explains.

## World state across room unloads (`save/worldstate.hpp`, Provisional)

A game that loads one room at a time loses a room's changes when the room unloads. `save::WorldState` keeps them
by map name and `ecs::StableId`: global flags (`SetFlag`/`Flag`), removed entities (`Remove` destroys the entity and
remembers it; `ApplyRemovals(registry, map)` after the room loads again), and per-entity integers
(`SetValue`/`Value`). `ToJson`/`FromJson` put it in a save's `data`, so a save holds the player, the flags and
this, not the whole world. `save::EntitiesWith<Ts...>(registry)` gives the entities to hand `SaveEntities` (a party,
an inventory) instead of every loaded entity.

## Migrations

```cpp
save::Migrations migrations;
migrations.Add(1, [](save::SaveDocument& doc, std::string&) {   // version 1 -> 2: silver was added
    doc.data.Set("silver", 0);
    return true;
});
migrations.Add(2, [](save::SaveDocument& doc, std::string& error) { ... });   // 2 -> 3
```

Each step turns version `n` into `n + 1`; `LoadSave` runs the steps from the file's version up to the current one
(`loaded.migrated`). The upgrade is in memory: save again to keep it. A step can change `data`, `meta` or the
`entities` scene, and returns false with a reason if it can't.

## Slots

`SlotPath(folder, n)` is `slot-n.json`. `ListSlots(folder, count)` gives each slot's status, version and `meta` for a
"load game" screen (it reads the backup if the main file is bad), and `DeleteSlot` removes a slot and its backup.
Where `folder` should be is up to the game (`core/paths.hpp` has the per-user data folder).

## What it does not do

It does not encrypt or sign saves, and does not force data to disk before the rename, so a power cut at the wrong
moment can still lose the newest write (the backup remains). Components that are not registered, or are
`Runtime`, are not saved, as in scenes.
