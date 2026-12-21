#include "targeting.hpp"

#include <vector>

#include "gridmovement.hpp"

namespace game
{
	using engine::grid::Direction;

	std::optional<House> FindHouse(const TileMap& map)
	{
		const std::vector<TilePosition> doors = map.Find(Tile::Door);
		const std::vector<TilePosition> spawns = map.Find(Tile::EnemySpawn);
		if (doors.empty() || spawns.empty()) return std::nullopt;
		const TilePosition door = doors.front();

		// Compare against the spawns' centre without dividing: scale each side by the number of
		// spawns instead.
		const int count = static_cast<int>(spawns.size());
		int sumColumn = 0;
		int sumRow = 0;
		for (const TilePosition spawn : spawns)
		{
			sumColumn += static_cast<int>(spawn.column);
			sumRow += static_cast<int>(spawn.row);
		}

		std::optional<Direction> inward;
		int nearest = 0;
		for (const Direction direction : kTieBreakOrder)
		{
			const std::optional<TilePosition> side = Neighbour(map, door, direction);
			if (!side || !IsWalkable(map.At(*side))) continue;
			const int columns = static_cast<int>(side->column) * count - sumColumn;
			const int rows = static_cast<int>(side->row) * count - sumRow;
			const int distance = columns * columns + rows * rows;
			if (!inward || distance < nearest)
			{
				inward = direction;
				nearest = distance;
			}
		}
		if (!inward) return std::nullopt;

		const std::optional<TilePosition> home = Neighbour(map, door, *inward);
		const std::optional<TilePosition> exit = Neighbour(map, door, Opposite(*inward));
		if (!home || !exit || !IsWalkable(map.At(*exit))) return std::nullopt;
		return House{.exit = *exit, .home = *home};
	}
} // namespace game
