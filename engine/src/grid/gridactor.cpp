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
			const GridMotion* motion = registry.TryGetComponent<GridMotion>(entity);
			const Direction stepping = motion != nullptr ? motion->stepping : Direction::None;
			const bool standing = CellOf(other) == cell;
			const bool entering = stepping != Direction::None && Neighbour(CellOf(other), stepping) == cell;
			if (standing || entering) found = entity;
		});
		return found;
	}

	bool CanStep(ecs::Registry& registry, ecs::Entity entity, Direction direction)
	{
		const GridActor* actor = registry.TryGetComponent<GridActor>(entity);
		if (actor == nullptr || direction == Direction::None) return false;
		const GridMotion* motion = registry.TryGetComponent<GridMotion>(entity);
		const Direction stepping = motion != nullptr ? motion->stepping : Direction::None;
		const tilemap::Cell from = stepping == Direction::None ? CellOf(*actor) : Neighbour(CellOf(*actor), stepping);
		const tilemap::Cell target = Neighbour(from, direction);
		return CanEnterCell(registry, target, direction, actor->blockedBy) &&
		       ActorAt(registry, target, entity).IsNull();
	}

	void Request(ecs::Registry& registry, ecs::Entity entity, Direction direction, bool run)
	{
		if (!registry.IsAlive(entity) || !registry.HasComponent<GridActor>(entity)) return;
		if (GridMotion* motion = registry.TryGetComponent<GridMotion>(entity))
			Request(*motion, direction, run);
		else
		{
			GridMotion fresh;
			Request(fresh, direction, run);
			registry.Add<GridMotion>(entity, fresh);
		}
	}

	GridMotion MotionOf(ecs::Registry& registry, ecs::Entity entity)
	{
		const GridMotion* motion = registry.TryGetComponent<GridMotion>(entity);
		return motion != nullptr ? *motion : GridMotion{};
	}

	graphics::Position ActorPosition(const tilemap::MapGrid& grid, const GridActor& actor,
	                                 const GridMotion& motion) noexcept
	{
		graphics::Position position = grid.CellTopLeft(CellOf(actor));
		if (motion.stepping != Direction::None)
		{
			const float distance = motion.progress * Sign(motion.stepping);
			if (IsHorizontal(motion.stepping))
				position.x += distance * static_cast<float>(grid.tileWidth);
			else
				position.y += distance * static_cast<float>(grid.tileHeight);
		}
		return position;
	}

	graphics::Position ActorCentre(const tilemap::MapGrid& grid, const GridActor& actor,
	                               const GridMotion& motion) noexcept
	{
		const graphics::Position corner = ActorPosition(grid, actor, motion);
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
		for (const ecs::Entity entity : actors) // outside Each: this adds components
		{
			if (!registry.HasComponent<GridMotion>(entity)) registry.Add<GridMotion>(entity, GridMotion{});
		}
		const std::optional<tilemap::MapGrid> grid = tilemap::FindMapGrid(registry);

		for (const ecs::Entity entity : actors)
		{
			GridActor& actor = registry.GetComponent<GridActor>(entity);
			GridMotion& motion = registry.GetComponent<GridMotion>(entity);
			const Direction wanted = motion.wanted;
			motion.wanted = Direction::None;
			motion.bumped = false;
			motion.arrived = false;

			float remaining = std::max(seconds, 0.0f);
			for (int steps = 0; steps < kMaxStepsPerUpdate; ++steps)
			{
				if (motion.stepping == Direction::None)
				{
					if (wanted == Direction::None) break;
					actor.facing = wanted;
					if (!CanStep(registry, entity, wanted))
					{
						motion.bumped = true;
						break;
					}
					motion.stepping = wanted;
					motion.progress = 0.0f;
				}
				const float rate = motion.running ? actor.runSpeed : actor.speed;
				if (rate <= 0.0f) break;
				const float needed = std::max(1.0f - motion.progress - kProgressSlack, 0.0f) / rate;
				if (remaining < needed)
				{
					motion.progress += remaining * rate;
					break;
				}
				remaining -= needed;
				const tilemap::Cell arrivedAt = Neighbour(CellOf(actor), motion.stepping);
				actor.column = arrivedAt.column;
				actor.row = arrivedAt.row;
				motion.stepping = Direction::None;
				motion.progress = 0.0f;
				motion.arrived = true;
			}

			if (grid)
			{
				if (auto* transform = registry.TryGetComponent<graphics::Transform>(entity))
					transform->position = ActorPosition(*grid, actor, motion);
			}
		}
	}

	void SnapActorToCell(ecs::Registry& registry, ecs::Entity entity)
	{
		if (!registry.IsAlive(entity) || !registry.HasComponent<GridActor>(entity)) return;
		const std::optional<tilemap::MapGrid> grid = tilemap::FindMapGrid(registry);
		if (!grid) return;
		if (auto* transform = registry.TryGetComponent<graphics::Transform>(entity))
			transform->position =
			    ActorPosition(*grid, registry.GetComponent<GridActor>(entity), MotionOf(registry, entity));
	}

	void GridActorSystem(ecs::World& world, const ecs::FrameContext& context)
	{
		UpdateGridActors(world.registry, static_cast<float>(context.dt));
	}
} // namespace engine::grid
