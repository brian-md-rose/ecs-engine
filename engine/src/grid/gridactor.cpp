#include "grid/gridactor.hpp"

#include <algorithm>
#include <optional>
#include <vector>

#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"

namespace engine::grid
{
	namespace
	{
		constexpr std::uint32_t kOneWayMask =
		    tilemap::kOneWayUp | tilemap::kOneWayDown | tilemap::kOneWayLeft | tilemap::kOneWayRight;
		// Steps one call can finish; more only happens with absurd speeds or a huge frame.
		constexpr int kMaxStepsPerUpdate = 8;
		// A step within this much of a whole cell counts as finished, so rounding in the sum of many small
		// updates (which differs between compilers) cannot leave an actor a hair short of its arrival.
		constexpr float kProgressSlack = 1.0e-4f;

		[[nodiscard]] std::uint32_t OneWayFlag(Direction direction) noexcept
		{
			switch (direction)
			{
			case Direction::Up:
				return tilemap::kOneWayUp;
			case Direction::Down:
				return tilemap::kOneWayDown;
			case Direction::Left:
				return tilemap::kOneWayLeft;
			case Direction::Right:
				return tilemap::kOneWayRight;
			case Direction::None:
				break;
			}
			return 0;
		}
	} // namespace

	bool CanEnterCell(ecs::Registry& registry, tilemap::Cell target, Direction direction, std::uint32_t blockedBy)
	{
		const std::uint32_t flags = tilemap::CellFlags(registry, target);
		if ((flags & blockedBy) != 0) return false;
		return (flags & kOneWayMask) == 0 || (flags & OneWayFlag(direction)) != 0;
	}

	ecs::Entity ActorAt(ecs::Registry& registry, tilemap::Cell cell, ecs::Entity except)
	{
		ecs::Entity found = ecs::Entity::Null;
		registry.Each<GridActor>([&](ecs::Entity entity, const GridActor& other)
		{
			if (!found.IsNull() || !other.solid || entity == except) return;
			const bool standing = CellOf(other) == cell;
			const bool entering = other.stepping != Direction::None && Neighbour(CellOf(other), other.stepping) == cell;
			if (standing || entering) found = entity;
		});
		return found;
	}

	bool CanStep(ecs::Registry& registry, ecs::Entity entity, Direction direction)
	{
		const GridActor* actor = registry.TryGetComponent<GridActor>(entity);
		if (actor == nullptr || direction == Direction::None) return false;
		const tilemap::Cell from =
		    actor->stepping == Direction::None ? CellOf(*actor) : Neighbour(CellOf(*actor), actor->stepping);
		const tilemap::Cell target = Neighbour(from, direction);
		return CanEnterCell(registry, target, direction, actor->blockedBy) &&
		       ActorAt(registry, target, entity).IsNull();
	}

	graphics::Position ActorPosition(const tilemap::MapGrid& grid, const GridActor& actor) noexcept
	{
		graphics::Position position = grid.CellTopLeft(CellOf(actor));
		if (actor.stepping != Direction::None)
		{
			const float distance = actor.progress * Sign(actor.stepping);
			if (IsHorizontal(actor.stepping))
				position.x += distance * static_cast<float>(grid.tileWidth);
			else
				position.y += distance * static_cast<float>(grid.tileHeight);
		}
		return position;
	}

	graphics::Position ActorCentre(const tilemap::MapGrid& grid, const GridActor& actor) noexcept
	{
		const graphics::Position corner = ActorPosition(grid, actor);
		return {corner.x + static_cast<float>(grid.tileWidth) / 2.0f,
		        corner.y + static_cast<float>(grid.tileHeight) / 2.0f};
	}

	void UpdateGridActors(ecs::Registry& registry, float seconds)
	{
		// Collected first so a step started by one actor is seen by the ones after it, and nothing is held
		// across a change.
		// A scratch list reused from one update to the next.
		thread_local std::vector<ecs::Entity> actors;
		actors.clear();
		registry.Each<GridActor>([&](ecs::Entity entity, const GridActor&)
		{
			actors.push_back(entity);
		});
		if (actors.empty()) return;
		const std::optional<tilemap::MapGrid> grid = tilemap::FindMapGrid(registry);

		for (const ecs::Entity entity : actors)
		{
			GridActor& actor = registry.GetComponent<GridActor>(entity);
			const Direction wanted = actor.wanted;
			actor.wanted = Direction::None;
			actor.bumped = false;
			actor.arrived = false;

			float remaining = std::max(seconds, 0.0f);
			for (int steps = 0; steps < kMaxStepsPerUpdate; ++steps)
			{
				if (actor.stepping == Direction::None)
				{
					if (wanted == Direction::None) break;
					actor.facing = wanted;
					if (!CanStep(registry, entity, wanted))
					{
						actor.bumped = true;
						break;
					}
					actor.stepping = wanted;
					actor.progress = 0.0f;
				}
				const float rate = actor.running ? actor.runSpeed : actor.speed;
				if (rate <= 0.0f) break;
				const float needed = std::max(1.0f - actor.progress - kProgressSlack, 0.0f) / rate;
				if (remaining < needed)
				{
					actor.progress += remaining * rate;
					break;
				}
				remaining -= needed;
				const tilemap::Cell arrivedAt = Neighbour(CellOf(actor), actor.stepping);
				actor.column = arrivedAt.column;
				actor.row = arrivedAt.row;
				actor.stepping = Direction::None;
				actor.progress = 0.0f;
				actor.arrived = true;
			}

			if (grid)
			{
				if (auto* transform = registry.TryGetComponent<graphics::Transform>(entity))
					transform->position = ActorPosition(*grid, actor);
			}
		}
	}

	void SnapActorToCell(ecs::Registry& registry, ecs::Entity entity)
	{
		if (!registry.IsAlive(entity) || !registry.HasComponent<GridActor>(entity)) return;
		const std::optional<tilemap::MapGrid> grid = tilemap::FindMapGrid(registry);
		if (!grid) return;
		if (auto* transform = registry.TryGetComponent<graphics::Transform>(entity))
			transform->position = ActorPosition(*grid, registry.GetComponent<GridActor>(entity));
	}

	void GridActorSystem(ecs::World& world, const ecs::FrameContext& context)
	{
		UpdateGridActors(world.registry, static_cast<float>(context.dt));
	}
} // namespace engine::grid
