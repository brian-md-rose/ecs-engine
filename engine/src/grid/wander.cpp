#include "grid/wander.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <span>
#include <utility>
#include <vector>

#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"
#include "grid/gridactor.hpp"

namespace engine::grid
{
	bool WanderAllows(ecs::Registry& registry, const Wander& wander, tilemap::Cell cell)
	{
		if (wander.radius >= 0 && (std::abs(cell.column - wander.homeColumn) > wander.radius ||
		                           std::abs(cell.row - wander.homeRow) > wander.radius))
			return false;
		if (wander.onlyOn == 0 && wander.avoid == 0) return true;
		const std::uint32_t flags = tilemap::CellFlags(registry, cell);
		if (wander.onlyOn != 0 && (flags & wander.onlyOn) == 0) return false;
		return (flags & wander.avoid) == 0;
	}

	void UpdateWanderers(ecs::Registry& registry, float seconds, core::Random& random, const WanderRule& allowed)
	{
		// Steps are asked for after the loop: Request may add a GridMotion, which Each does not allow.
		std::vector<std::pair<ecs::Entity, Direction>> requests;
		registry.Each<GridActor, Wander>(
		    [&](ecs::Entity entity, GridActor& actor, Wander& wander)
		    {
			    if (!wander.homeSet)
			    {
				    wander.homeColumn = actor.column;
				    wander.homeRow = actor.row;
				    wander.homeSet = true;
			    }
			    const GridMotion* motion = registry.TryGetComponent<GridMotion>(entity);
			    if (wander.paused || (motion != nullptr && motion->stepping != Direction::None)) return;
			    if (wander.wait < 0.0f)
			    {
				    const float low = std::max(wander.minPause, 0.0f);
				    const float high = std::max(wander.maxPause, low);
				    wander.wait = low + (high - low) * random.Unit();
			    }
			    wander.wait -= seconds;
			    if (wander.wait > 0.0f) return;
			    wander.wait = -1.0f;

			    std::array<Direction, 4> directions{{Direction::Up, Direction::Down, Direction::Left, Direction::Right}};
			    random.Shuffle(std::span<Direction>(directions));
			    for (const Direction direction : directions)
			    {
				    const tilemap::Cell target = Neighbour(CellOf(actor), direction);
				    if (!WanderAllows(registry, wander, target)) continue;
				    if (!CanStep(registry, entity, direction)) continue;
				    if (allowed && !allowed(entity, target)) continue;
				    requests.emplace_back(entity, direction);
				    return;
			    }
		    });
		for (const auto& [entity, direction] : requests)
			Request(registry, entity, direction);
	}

	void WanderSystem(ecs::World& world, const ecs::FrameContext& context)
	{
		WanderRandom* resource = world.resources.TryGet<WanderRandom>();
		if (resource == nullptr) resource = &world.resources.Emplace<WanderRandom>();
		UpdateWanderers(world.registry, static_cast<float>(context.dt), resource->random);
	}
} // namespace engine::grid
