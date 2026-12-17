# Localization

String tables with language switching. Header `data/localization.hpp` (Provisional).

Put one JSON file per language in a folder, named by the language id (`en.json`, `fr.json`, `ru.json`):

```json
{ "name": "Français", "strings": { "menu.start": "Commencer", "hud.score": "Score : {0}" } }
```

`name` is optional (what the language calls itself, for a language menu). Text is UTF-8: Latin, Greek and Cyrillic are the scripts the engine supports, as long as your font has the glyphs (the stock font is ASCII only).

```cpp
data::Localization text;
ecs::Issues issues;
if (!text.Load("assets/text", issues)) ReportAndStop(issues);
text.SetLanguage("fr");
text.Text("menu.start");                      // "Commencer"
text.Format("hud.score", {"120"});            // "Score : 120"
for (const std::string& id : text.Languages()) AddMenuItem(text.DisplayName(id));
```

- **Fallback.** A key missing in the current language uses the fallback language (`en` if loaded, else the first by id; change it with `SetFallback`), then the key itself. `MissingKeys()` lists the keys nobody had, for a debug panel.
- **Loading is all or nothing**, like data tables: one bad file (not JSON, a non-string value, invalid UTF-8) leaves the loaded languages alone and `issues` says where. Keys that a language lacks, or has but the fallback does not, are warnings.
- **Placeholders** are `{0}`, `{1}`, ... filled from the arguments; `{{` and `}}` are literal braces; a placeholder with no argument stays as written. `data::FormatText` does the same for any string.
- `Generation()` changes when what `Text` returns changes, so a cached label can tell it is stale.
- Files are read through the current `AssetSource`, so they work from a `.pak`. Hot reload is not built: call `Load` again.
