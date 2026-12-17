#include "content/validator.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <unordered_set>
#include <utility>

#include "core/utf8.hpp"
#include "ecs/name.hpp"
#include "graphics/font.hpp"
#include "graphics/textmarkup.hpp"
#include "grid/direction.hpp"
#include "grid/gridactor.hpp"
#include "maps/maps.hpp"

namespace engine::content
{
	namespace
	{
		using tilemap::Cell;

		std::string Describe(Cell cell)
		{
			return "(" + std::to_string(cell.column) + ", " + std::to_string(cell.row) + ")";
		}

		// What the checks keep of a map once its world is gone.
		struct Spot
		{
			Cell cell;
			std::string path;
			std::string label; // "warp to cave", "spawn point 'door'", "character"
			std::uint32_t blockedBy = 0;
		};

		struct MapInfo
		{
			std::string name;
			bool loaded = false;
			bool hasGrid = false;
			int columns = 0;
			int rows = 0;
			std::vector<std::uint32_t> flags; // columns * rows
			std::vector<Spot> warps;
			std::vector<maps::Warp> warpData;
			std::vector<Spot> spawns;
			std::vector<std::string> spawnNames;
			std::vector<Spot> actors;

			[[nodiscard]] bool In(Cell cell) const noexcept
			{
				return cell.column >= 0 && cell.row >= 0 && cell.column < columns && cell.row < rows;
			}
			// The position of a cell in flags (row by row); the cell must be In the map.
			[[nodiscard]] std::size_t Index(Cell cell) const noexcept
			{
				return static_cast<std::size_t>(cell.row) * static_cast<std::size_t>(columns) +
				       static_cast<std::size_t>(cell.column);
			}
			[[nodiscard]] std::size_t CellCount() const noexcept
			{
				return static_cast<std::size_t>(std::max(columns, 0)) * static_cast<std::size_t>(std::max(rows, 0));
			}
			[[nodiscard]] std::uint32_t Flags(Cell cell) const { return flags[Index(cell)]; }
			[[nodiscard]] const Cell* SpawnCell(std::string_view spawn) const
			{
				for (std::size_t i = 0; i < spawnNames.size(); ++i)
					if (spawnNames[i] == spawn) return &spawns[i].cell;
				return nullptr;
			}
		};

		std::string EntityLabel(ecs::Registry& registry, ecs::Entity entity, std::string fallback)
		{
			if (const auto* name = registry.TryGetComponent<ecs::Name>(entity); name != nullptr && !name->value.empty())
				return fallback + " '" + name->value + "'";
			return fallback;
		}

		// Whether a walker with `blockedBy` can step from one cell to the next one, in direction. Ledges (the
		// one-way flags) can only be entered by moving the way they say.
		bool CanEnter(std::uint32_t flags, std::uint32_t blockedBy, grid::Direction direction)
		{
			if ((flags & blockedBy &
			     ~(tilemap::kOneWayUp | tilemap::kOneWayDown | tilemap::kOneWayLeft | tilemap::kOneWayRight)) != 0)
				return false;
			if ((flags & tilemap::kOneWayUp) != 0 && direction != grid::Direction::Up) return false;
			if ((flags & tilemap::kOneWayDown) != 0 && direction != grid::Direction::Down) return false;
			if ((flags & tilemap::kOneWayLeft) != 0 && direction != grid::Direction::Left) return false;
			if ((flags & tilemap::kOneWayRight) != 0 && direction != grid::Direction::Right) return false;
			return true;
		}

		// The cells a walker can reach from the starts.
		std::vector<bool> Flood(const MapInfo& map, const std::vector<Cell>& starts, std::uint32_t blockedBy)
		{
			std::vector<bool> seen(map.CellCount(), false);
			std::deque<Cell> queue;
			for (const Cell start : starts)
			{
				if (!map.In(start)) continue;
				const std::size_t index = map.Index(start);
				if (seen[index]) continue;
				seen[index] = true;
				queue.push_back(start);
			}
			static constexpr std::array<std::pair<grid::Direction, Cell>, 4> kSteps = {
			    {{grid::Direction::Up, {0, -1}},
			     {grid::Direction::Down, {0, 1}},
			     {grid::Direction::Left, {-1, 0}},
			     {grid::Direction::Right, {1, 0}}}};
			while (!queue.empty())
			{
				const Cell at = queue.front();
				queue.pop_front();
				for (const auto& [direction, step] : kSteps)
				{
					const Cell next{at.column + step.column, at.row + step.row};
					if (!map.In(next)) continue;
					const std::size_t index = map.Index(next);
					if (seen[index] || !CanEnter(map.Flags(next), blockedBy, direction)) continue;
					seen[index] = true;
					queue.push_back(next);
				}
			}
			return seen;
		}

		bool Reached(const MapInfo& map, const std::vector<bool>& seen, Cell cell)
		{
			return map.In(cell) && seen[map.Index(cell)];
		}

		void Report(ecs::Issues& issues, bool error, std::string path, std::string message)
		{
			(error ? issues.errors : issues.warnings).push_back({std::move(path), std::move(message)});
		}

		MapInfo Gather(const MapCheckOptions& options, const std::string& name, ecs::Issues& issues)
		{
			MapInfo info;
			info.name = name;
			const std::string path = "maps." + name;
			ecs::World world;
			ecs::Issues loadIssues;
			info.loaded = options.load && options.load(name, world, loadIssues);
			for (ecs::Issue& issue : loadIssues.errors)
				issues.errors.push_back(
				    {path + (issue.path.empty() ? "" : "." + issue.path), std::move(issue.message)});
			for (ecs::Issue& issue : loadIssues.warnings)
				issues.warnings.push_back(
				    {path + (issue.path.empty() ? "" : "." + issue.path), std::move(issue.message)});
			if (!info.loaded)
			{
				if (loadIssues.errors.empty()) Report(issues, true, path, "the map could not be loaded");
				return info;
			}
			ecs::Registry& registry = world.registry;
			const std::optional<tilemap::MapGrid> grid = tilemap::FindMapGrid(registry);
			if (!grid)
			{
				Report(issues, true, path,
				       "the map has no tile layer with properties on, so its cells can't be checked");
			}
			else
			{
				info.hasGrid = true;
				info.columns = grid->columns;
				info.rows = grid->rows;
				info.flags.resize(info.CellCount());
				for (int row = 0; row < info.rows; ++row)
					for (int column = 0; column < info.columns; ++column)
						info.flags[info.Index({column, row})] = tilemap::CellFlags(registry, {column, row});
			}

			registry.Each<maps::Warp>([&](ecs::Entity entity, maps::Warp& warp)
			{
				const std::string spot = path + ".warps[" + std::to_string(info.warps.size()) + "]";
				info.warps.push_back({.cell = {warp.column, warp.row},
				                      .path = spot,
				                      .label = EntityLabel(registry, entity, "warp to " + warp.toMap),
				                      .blockedBy = options.blockedBy});
				info.warpData.push_back(warp);
			});
			registry.Each<maps::SpawnPoint>([&](ecs::Entity entity, maps::SpawnPoint& spawn)
			{
				const std::string spot = path + ".spawns[" + std::to_string(info.spawns.size()) + "]";
				info.spawns.push_back({.cell = {spawn.column, spawn.row},
				                       .path = spot,
				                       .label = EntityLabel(registry, entity, "spawn point '" + spawn.name + "'"),
				                       .blockedBy = options.blockedBy});
				info.spawnNames.push_back(spawn.name);
			});
			registry.Each<grid::GridActor>([&](ecs::Entity entity, grid::GridActor& actor)
			{
				const std::string spot = path + ".characters[" + std::to_string(info.actors.size()) + "]";
				info.actors.push_back({.cell = {actor.column, actor.row},
				                       .path = spot,
				                       .label = EntityLabel(registry, entity, "character"),
				                       .blockedBy = actor.blockedBy});
			});
			if (options.font != nullptr)
			{
				std::size_t textIndex = 0;
				registry.Each<graphics::Text>([&](ecs::Entity entity, graphics::Text& text)
				{
					CheckText(*options.font,
					          path + "." + EntityLabel(registry, entity, "texts[" + std::to_string(textIndex++) + "]"),
					          text.value, text.markup, issues);
				});
			}
			return info;
		}
	} // namespace

	void CheckText(const graphics::BitmapFont& font, std::string_view path, std::string_view source, bool markup,
	               ecs::Issues& issues)
	{
		const std::string plain = markup ? graphics::ParseMarkup(source).text : std::string(source);
		std::unordered_set<char32_t> reported;
		std::string_view rest = plain;
		while (!rest.empty())
		{
			const core::DecodedCharacter decoded = core::DecodeUtf8(rest);
			rest.remove_prefix(std::max<std::size_t>(decoded.length, 1));
			const char32_t c = decoded.codePoint;
			if (c == U' ' || c == U'\n' || c == U'\r' || c == U'\t') continue;
			if (font.Glyph(c) != nullptr || !reported.insert(c).second) continue;
			std::array<char, 24> name{};
			std::snprintf(name.data(), name.size(), "U+%04X", static_cast<unsigned>(c));
			std::string shown;
			core::AppendUtf8(shown, c);
			issues.errors.push_back(
			    {std::string(path), "the font has no glyph for " + std::string(name.data()) + " (" + shown + ")"});
		}
	}

	void CheckTableText(const data::DataTables& tables, std::span<const std::string> columns,
	                    const graphics::BitmapFont& font, ecs::Issues& issues)
	{
		for (const std::string& wanted : columns)
		{
			const std::size_t dot = wanted.find('.');
			const data::TableBase* table =
			    dot == std::string::npos ? nullptr : tables.FindBase(std::string_view(wanted).substr(0, dot));
			const std::string_view field =
			    dot == std::string::npos ? std::string_view{} : std::string_view(wanted).substr(dot + 1);
			const auto column = table == nullptr ? std::vector<data::Column>::const_iterator{}
			                                     : std::ranges::find(table->Columns(), field, &data::Column::name);
			if (table == nullptr || column == table->Columns().end() ||
			    (column->kind != data::ColumnKind::Text && column->kind != data::ColumnKind::TextList))
			{
				issues.errors.push_back({wanted, "not a text column of a data table"});
				continue;
			}
			const core::JsonValue doc = table->ToJson();
			const core::JsonValue* rows = doc.Find("rows");
			const core::JsonObject* objects = rows != nullptr ? rows->AsObject() : nullptr;
			if (objects == nullptr) continue;
			for (const auto& [id, row] : *objects)
			{
				const core::JsonValue* value = row.Find(field);
				if (value == nullptr) continue;
				const std::string path = table->Name() + "." + id + "." + std::string(field);
				if (const auto text = value->AsString())
				{
					CheckText(font, path, *text, false, issues);
				}
				else if (const core::JsonArray* items = value->AsArray())
				{
					for (std::size_t i = 0; i < items->size(); ++i)
						if (const auto item = (*items)[i].AsString())
							CheckText(font, path + "[" + std::to_string(i) + "]", *item, false, issues);
				}
			}
		}
	}

	MapLoader SceneMapLoader(const ecs::TypeRegistry& types,
	                         std::function<std::filesystem::path(std::string_view)> fileFor)
	{
		return [&types, fileFor = std::move(fileFor)](std::string_view map, ecs::World& world, ecs::Issues& issues)
		{
			ecs::SceneLoadResult result = maps::LoadMapScene(world.registry, types, fileFor(map), map);
			for (ecs::Issue& issue : result.issues.errors)
				issues.errors.push_back(std::move(issue));
			for (ecs::Issue& issue : result.issues.warnings)
				issues.warnings.push_back(std::move(issue));
			return result.Ok();
		};
	}

	void CheckMaps(const MapCheckOptions& options, ecs::Issues& issues)
	{
		std::vector<MapInfo> maps;
		maps.reserve(options.maps.size());
		for (const std::string& name : options.maps)
			maps.push_back(Gather(options, name, issues));

		const auto find = [&](std::string_view name) -> const MapInfo*
		{
			const auto it = std::ranges::find(maps, name, &MapInfo::name);
			return it == maps.end() ? nullptr : &*it;
		};

		// Where the player can arrive in each map: the start, and everywhere a warp lands.
		std::map<std::string, std::vector<Cell>, std::less<>> arrivals;
		std::unordered_set<std::string> reachedByWarp;
		if (!options.startMap.empty())
		{
			const MapInfo* start = find(options.startMap);
			if (start == nullptr)
			{
				Report(issues, true, "maps." + options.startMap, "the start map is not in the list of maps");
			}
			else if (start->loaded)
			{
				const Cell* spawn = start->SpawnCell(options.startSpawn);
				if (spawn == nullptr)
					Report(issues, true, "maps." + options.startMap,
					       "the start map has no spawn point called '" + options.startSpawn + "'");
				else
					arrivals[options.startMap].push_back(*spawn);
			}
		}

		for (const MapInfo& map : maps)
		{
			if (!map.loaded) continue;

			std::unordered_set<std::string> names;
			for (std::size_t i = 0; i < map.spawns.size(); ++i)
			{
				if (!names.insert(map.spawnNames[i]).second)
					Report(issues, true, map.spawns[i].path,
					       map.spawns[i].label + " is a second spawn point with that name");
			}

			const auto checkCell = [&](const Spot& spot)
			{
				if (!map.hasGrid) return; // reported once, above
				if (!map.In(spot.cell))
					Report(issues, true, spot.path, spot.label + " is at " + Describe(spot.cell) + ", outside the map");
				else if ((map.Flags(spot.cell) & spot.blockedBy) != 0)
					Report(issues, true, spot.path,
					       spot.label + " is at " + Describe(spot.cell) + ", on a cell that blocks the walker");
			};
			for (const Spot& spot : map.warps)
				checkCell(spot);
			for (const Spot& spot : map.spawns)
				checkCell(spot);
			for (const Spot& spot : map.actors)
				checkCell(spot);

			for (std::size_t i = 0; i < map.warps.size(); ++i)
			{
				const maps::Warp& warp = map.warpData[i];
				const std::string& path = map.warps[i].path;
				const MapInfo* target = find(warp.toMap);
				if (target == nullptr)
				{
					Report(issues, true, path,
					       map.warps[i].label + " leads to '" + warp.toMap + "', which is not one of the maps");
					continue;
				}
				if (!target->loaded || !target->hasGrid) continue;
				if (!warp.toSpawn.empty())
				{
					const Cell* spawn = target->SpawnCell(warp.toSpawn);
					if (spawn == nullptr)
						Report(issues, true, path,
						       map.warps[i].label + " leads to spawn point '" + warp.toSpawn + "', which '" +
						           warp.toMap + "' does not have");
					else
						arrivals[warp.toMap].push_back(*spawn);
					reachedByWarp.insert(warp.toMap);
					continue;
				}
				const Cell cell{warp.toColumn, warp.toRow};
				if (!target->In(cell))
					Report(issues, true, path,
					       map.warps[i].label + " lands at " + Describe(cell) + ", outside '" + warp.toMap + "'");
				else if ((target->Flags(cell) & options.blockedBy) != 0)
					Report(issues, true, path,
					       map.warps[i].label + " lands at " + Describe(cell) + ", on a cell in '" + warp.toMap +
					           "' that blocks the walker");
				else
					arrivals[warp.toMap].push_back(cell);
				reachedByWarp.insert(warp.toMap);
			}
		}

		for (const MapInfo& map : maps)
		{
			if (!map.loaded || !map.hasGrid) continue;
			const auto found = arrivals.find(map.name);
			if (found == arrivals.end())
			{
				const bool judged = !options.startMap.empty() || !reachedByWarp.empty();
				if (judged && map.name != options.startMap)
					Report(issues, false, "maps." + map.name, "no warp leads to this map and it is not the start map");
				continue;
			}
			const std::vector<bool> seen = Flood(map, found->second, options.blockedBy);
			for (const Spot& spot : map.warps)
				if (map.In(spot.cell) && !Reached(map, seen, spot.cell))
					Report(issues, false, spot.path,
					       spot.label + " at " + Describe(spot.cell) +
					           " cannot be reached from where the player arrives");
			for (const Spot& spot : map.spawns)
				if (map.In(spot.cell) && !Reached(map, seen, spot.cell))
					Report(issues, false, spot.path,
					       spot.label + " at " + Describe(spot.cell) +
					           " cannot be reached from where the player arrives");
			for (const Spot& spot : map.actors)
			{
				if (!map.In(spot.cell)) continue;
				// The player talks to a character from the next cell, so a neighbour counts.
				bool near = Reached(map, seen, spot.cell);
				for (const Cell step : {Cell{0, -1}, Cell{0, 1}, Cell{-1, 0}, Cell{1, 0}})
					near = near || Reached(map, seen, {spot.cell.column + step.column, spot.cell.row + step.row});
				if (!near)
					Report(issues, false, spot.path,
					       spot.label + " at " + Describe(spot.cell) +
					           " cannot be reached from where the player arrives");
			}
		}
	}
} // namespace engine::content
