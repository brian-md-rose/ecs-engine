#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "data/table.hpp"
#include "ecs/typeregistry.hpp"
#include "ecs/world.hpp"
#include "graphics/font.hpp"
#include "tilemap/tilemap.hpp"

// A content validator: the mistakes in a game's data that only show when someone walks into them, found without
// opening a window. It reads what the game already has (maps as scene files or built by a function, data tables,
// text) and reports in the same ecs::Issues the editor's Issues panel lists, each with a path.
//
//     content::MapCheckOptions options;
//     options.maps = {"town", "cave"};
//     options.load = [&](std::string_view map, ecs::World& world, ecs::Issues& issues)
//     {
//         return LoadMyMapInto(world, map, issues);   // a scene file, or whatever the game does to enter a map
//     };
//     options.startMap = "town";  options.startSpawn = "home";
//     options.font = &font;
//     content::CheckMaps(options, issues);
//
// Checks a game needs besides these go in a Validator (Add), which runs them all. See docs/content-check.md.
namespace engine::content
{
	// Fills a fresh world with the entities of the map called `map`, as the game would when it enters it, and
	// reports why if it can't (false).
	using MapLoader = std::function<bool(std::string_view map, ecs::World& world, ecs::Issues& issues)>;

	// A MapLoader for maps that are scene files: it loads fileFor(map) into the world with maps::LoadMapScene (so
	// the entities carry MapOwner) and passes on every issue the load found, warnings included. `types` must
	// outlive the loader. Fails (false) when the load has an error.
	//
	//     options.load = content::SceneMapLoader(types, [](std::string_view map) { return MapFile(map); });
	[[nodiscard]] MapLoader SceneMapLoader(const ecs::TypeRegistry& types,
	                                       std::function<std::filesystem::path(std::string_view)> fileFor);

	struct MapCheckOptions
	{
		std::vector<std::string> maps; // the maps to check; a warp must lead to one of these
		MapLoader load;
		// What stops the player on foot. Ledges (the kOneWay flags) are one way, as in FindPath.
		std::uint32_t blockedBy = tilemap::kSolid | tilemap::kWater;
		// Where a new game starts: a map and one of its spawn points. Without a start map, whether places can be
		// reached is only judged in maps that a warp leads into.
		std::string startMap;
		std::string startSpawn;
		// Checks every Text in the maps for characters the font does not have.
		const graphics::BitmapFont* font = nullptr;
	};

	// What it checks, per map (paths look like "maps.cave.warps[1]"; the message gives the cell):
	// - the map loads, and has a tile layer;
	// - a warp, spawn point or character (GridActor) on a cell outside the map or one that stops the walker;
	// - a warp to a map that is not listed, to a spawn point its map does not have, or (without a spawn point) to a
	//   cell that is outside that map or blocked;
	// - two spawn points with one name in a map;
	// - with a start map, or a warp leading in: a warp, spawn point or character that cannot be walked to from where
	//   the player arrives (warnings: a place the game never sends you to is odd, not broken);
	// - a map no warp leads to and that is not the start map (warning);
	// - text with characters the font does not have (with `font`).
	void CheckMaps(const MapCheckOptions& options, ecs::Issues& issues);

	// Text (source, as it would be written in the game) with a character the font has no glyph for. With markup,
	// the tags are removed first. Spaces and line breaks are not looked up. One error per missing character.
	void CheckText(const graphics::BitmapFont& font, std::string_view path, std::string_view source, bool markup,
	               ecs::Issues& issues);

	// The text columns of data tables, as "table.column" (Text and text list columns): every value is checked
	// against the font. A name that is not a text column is an error, so a renamed column is not skipped silently.
	void CheckTableText(const data::DataTables& tables, std::span<const std::string> columns,
	                    const graphics::BitmapFont& font, ecs::Issues& issues);

	// A set of named checks, for a game to add its own beside the engine's.
	class Validator
	{
	public:
		using Check = std::function<void(ecs::Issues& issues)>;

		Validator& Add(std::string name, Check check)
		{
			checks.emplace_back(std::move(name), std::move(check));
			return *this;
		}

		// Runs every check, in the order added, into one Issues.
		[[nodiscard]] ecs::Issues Run() const
		{
			ecs::Issues issues;
			for (const auto& [name, check] : checks)
				check(issues);
			return issues;
		}

		[[nodiscard]] std::size_t CheckCount() const noexcept { return checks.size(); }

	private:
		std::vector<std::pair<std::string, Check>> checks;
	};
} // namespace engine::content
