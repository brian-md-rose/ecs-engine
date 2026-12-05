#include "grid/pathfinding.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <queue>
#include <unordered_map>

#include "ecs/registry.hpp"
#include "grid/gridactor.hpp"

namespace engine::grid
{
	namespace
	{
		constexpr std::array<Direction, 4> kDirections{{Direction::Up, Direction::Down, Direction::Left,
		                                               Direction::Right}};

		using Cell = tilemap::Cell;

		// A cell as one key: the map is far below 2^31 cells a side.
		[[nodiscard]] std::uint64_t Key(Cell cell) noexcept
		{
			return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(cell.column)) << 32U) |
			       static_cast<std::uint32_t>(cell.row);
		}

		[[nodiscard]] int Distance(Cell a, Cell b) noexcept
		{
			return std::abs(a.column - b.column) + std::abs(a.row - b.row);
		}

		struct Node
		{
			int estimate = 0; // steps so far + distance to the goal
			int steps = 0;
			Cell cell;
			// Ties go to the node that has walked further, which keeps the search heading for the goal.
			[[nodiscard]] bool operator>(const Node& other) const noexcept
			{
				return estimate != other.estimate ? estimate > other.estimate : steps < other.steps;
			}
		};
	} // namespace

	std::vector<Cell> FindPath(ecs::Registry& registry, Cell from, Cell to, const PathOptions& options)
	{
		const auto done = [&](Cell cell)
		{
			return options.reachAdjacent ? Distance(cell, to) == 1 : cell == to;
		};
		if (from == to || (options.reachAdjacent && Distance(from, to) == 1)) return {};
		// Steps still to go at best: to the goal, or to a cell next to it (one less), so the estimate never
		// overshoots and the first path found is the shortest.
		const auto estimate = [&](Cell cell)
		{
			return options.reachAdjacent ? std::max(0, Distance(cell, to) - 1) : Distance(cell, to);
		};

		struct Visit
		{
			int steps = 0;
			Cell parent;
		};
		std::unordered_map<std::uint64_t, Visit> seen;
		std::priority_queue<Node, std::vector<Node>, std::greater<>> open;
		seen[Key(from)] = {0, from};
		open.push({estimate(from), 0, from});

		std::size_t visited = 0;
		while (!open.empty())
		{
			const Node node = open.top();
			open.pop();
			if (seen[Key(node.cell)].steps != node.steps) continue; // a shorter way here was found since
			if (done(node.cell))
			{
				std::vector<Cell> path;
				for (Cell at = node.cell; !(at == from); at = seen[Key(at)].parent)
					path.push_back(at);
				std::ranges::reverse(path);
				return path;
			}
			if (++visited > options.maxVisited) return {};

			for (const Direction direction : kDirections)
			{
				const Cell next = Neighbour(node.cell, direction);
				if (!CanEnterCell(registry, next, direction, options.blockedBy)) continue;
				if (options.avoidActors && !(next == to) && !ActorAt(registry, next, options.ignore).IsNull()) continue;
				const int steps = node.steps + 1;
				const auto known = seen.find(Key(next));
				if (known != seen.end() && known->second.steps <= steps) continue;
				seen[Key(next)] = {steps, node.cell};
				open.push({steps + estimate(next), steps, next});
			}
		}
		return {};
	}

	Direction DirectionTo(Cell from, Cell to) noexcept
	{
		for (const Direction direction : kDirections)
			if (Neighbour(from, direction) == to) return direction;
		return Direction::None;
	}

	std::vector<Cell> LineCells(Cell a, Cell b)
	{
		std::vector<Cell> cells;
		const int dx = std::abs(b.column - a.column);
		const int dy = std::abs(b.row - a.row);
		const int stepX = a.column < b.column ? 1 : -1;
		const int stepY = a.row < b.row ? 1 : -1;
		int error = dx - dy;
		Cell at = a;
		cells.push_back(at);
		while (!(at == b))
		{
			const int doubled = 2 * error;
			if (doubled > -dy)
			{
				error -= dy;
				at.column += stepX;
			}
			if (doubled < dx)
			{
				error += dx;
				at.row += stepY;
			}
			cells.push_back(at);
		}
		return cells;
	}

	bool HasLineOfSight(ecs::Registry& registry, Cell from, Cell to, std::uint32_t opaque)
	{
		const std::vector<Cell> line = LineCells(from, to);
		for (std::size_t i = 1; i + 1 < line.size(); ++i)
			if ((tilemap::CellFlags(registry, line[i]) & opaque) != 0) return false;
		return true;
	}

	std::vector<Cell> CellsInFacing(ecs::Registry& registry, Cell from, Direction facing, int range,
	                                std::uint32_t opaque)
	{
		std::vector<Cell> seen;
		if (facing == Direction::None) return seen;
		Cell at = from;
		for (int i = 0; i < range; ++i)
		{
			at = Neighbour(at, facing);
			if ((tilemap::CellFlags(registry, at) & opaque) != 0) break;
			seen.push_back(at);
		}
		return seen;
	}

	bool SeesInFacing(ecs::Registry& registry, Cell from, Direction facing, int range, Cell target,
	                  std::uint32_t opaque)
	{
		const std::vector<Cell> seen = CellsInFacing(registry, from, facing, range, opaque);
		return std::ranges::find(seen, target) != seen.end();
	}
} // namespace engine::grid
