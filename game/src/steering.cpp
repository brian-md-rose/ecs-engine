#include "steering.hpp"

#include <cstddef>
#include <optional>
#include <vector>

#include "enemytuning.hpp"
#include "gridmovement.hpp"

namespace game
{
	using engine::grid::Direction;

	int DistanceSquared(TilePosition from, Target to) noexcept
	{
		const int columns = static_cast<int>(from.column) - to.column;
		const int rows = static_cast<int>(from.row) - to.row;
		return columns * columns + rows * rows;
	}

	Exits OpenExits(const TileMap& map, TilePosition tile, Direction heading, bool throughDoor)
	{
		Exits exits;
		const Direction back = Opposite(heading);
		bool canGoBack = false;
		for (const Direction direction : kTieBreakOrder)
		{
			if (!CanEnter(map, tile, direction, throughDoor)) continue;
			if (direction == back)
			{
				canGoBack = true;
				continue;
			}
			exits.directions[exits.count] = direction;
			++exits.count;
		}
		if (exits.count == 0 && canGoBack)
		{
			exits.directions[0] = back;
			exits.count = 1;
		}
		return exits;
	}

	Direction SteerTowards(const TileMap& map, TilePosition tile, Direction heading, Target target, bool throughDoor)
	{
		const Exits exits = OpenExits(map, tile, heading, throughDoor);
		Direction best = Direction::None;
		int bestDistance = 0;
		for (std::size_t i = 0; i < exits.count; ++i)
		{
			const Direction direction = exits.directions[i];
			const std::optional<TilePosition> next = Neighbour(map, tile, direction);
			if (!next) continue; // can't happen: OpenExits only lists enterable neighbours
			const int distance = DistanceSquared(*next, target);
			// Strictly closer only, so the earlier exit in kTieBreakOrder keeps a tie.
			if (best == Direction::None || distance < bestDistance)
			{
				best = direction;
				bestDistance = distance;
			}
		}
		return best;
	}

	Direction SteerAlongPath(const TileMap& map, TilePosition tile, Direction heading, Target target, bool throughDoor)
	{
		const auto columns = static_cast<int>(map.Width());
		const auto rows = static_cast<int>(map.Height());
		if (target.column < 0 || target.row < 0 || target.column >= columns || target.row >= rows)
			return SteerTowards(map, tile, heading, target, throughDoor);

		// Steps from each tile to the target, found outwards from the target; -1 where not reached.
		const auto index = [columns](TilePosition at)
		{
			return at.row * static_cast<std::size_t>(columns) + at.column;
		};
		std::vector<int> steps(map.Width() * map.Height(), -1);
		std::vector<TilePosition> queue;
		const TilePosition goal{.column = static_cast<std::size_t>(target.column),
		                        .row = static_cast<std::size_t>(target.row)};
		steps[index(goal)] = 0;
		queue.push_back(goal);
		for (std::size_t head = 0; head < queue.size(); ++head)
		{
			const TilePosition at = queue[head];
			for (const Direction direction : kTieBreakOrder)
			{
				if (!CanEnter(map, at, direction, throughDoor)) continue;
				const std::optional<TilePosition> next = Neighbour(map, at, direction);
				if (!next || steps[index(*next)] >= 0) continue;
				steps[index(*next)] = steps[index(at)] + 1;
				queue.push_back(*next);
			}
		}

		const Exits exits = OpenExits(map, tile, heading, throughDoor);
		Direction best = Direction::None;
		int bestSteps = 0;
		for (std::size_t i = 0; i < exits.count; ++i)
		{
			const std::optional<TilePosition> next = Neighbour(map, tile, exits.directions[i]);
			if (!next || steps[index(*next)] < 0) continue;
			if (best == Direction::None || steps[index(*next)] < bestSteps)
			{
				best = exits.directions[i];
				bestSteps = steps[index(*next)];
			}
		}
		return best != Direction::None ? best : SteerTowards(map, tile, heading, target, throughDoor);
	}

	Direction SteerRandomly(const TileMap& map, TilePosition tile, Direction heading, bool throughDoor,
	                        std::uint32_t roll)
	{
		const Exits exits = OpenExits(map, tile, heading, throughDoor);
		if (exits.count == 0) return Direction::None;
		return exits.directions[roll % exits.count];
	}
} // namespace game
