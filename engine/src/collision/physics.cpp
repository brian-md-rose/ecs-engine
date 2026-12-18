#include "collision/physics.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "collision/colliders.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/stableid.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"

namespace engine::collision
{
	namespace
	{
		// Reflects or stops `speed` after a hit that opposed its direction.
		float Rebound(float speed, float bounce, float restSpeed) noexcept
		{
			if (std::abs(speed) <= restSpeed) return 0.0f;
			return -speed * std::clamp(bounce, 0.0f, 1.0f);
		}

		struct BoxPlacement
		{
			float x = 0.0f; // top-left of the pixel box, relative to the grid origin
			float y = 0.0f;
			int w = 1;
			int h = 1;
			float shiftX = 0.0f; // Transform position + shift is the box's top-left
			float shiftY = 0.0f;
		};

		BoxPlacement PlaceBox(const Collider& collider, const graphics::Transform& transform, float originX,
		                      float originY) noexcept
		{
			BoxPlacement place;
			if (collider.kind == ColliderKind::Circle)
			{
				const int diameter = std::max(1, static_cast<int>(std::ceil(collider.radius * 2.0f)));
				place.w = diameter;
				place.h = diameter;
				place.shiftX = collider.offsetX - collider.radius;
				place.shiftY = collider.offsetY - collider.radius;
			}
			else
			{
				place.w = std::max(1, static_cast<int>(std::lround(collider.width)));
				place.h = std::max(1, static_cast<int>(std::lround(collider.height)));
				place.shiftX = collider.offsetX;
				place.shiftY = collider.offsetY;
			}
			place.x = transform.position.x + place.shiftX - originX;
			place.y = transform.position.y + place.shiftY - originY;
			return place;
		}
	} // namespace

	void StepPhysics(ecs::Registry& registry, const PhysicsWorld& physics, double dt)
	{
		const float step = static_cast<float>(dt);
		if (!(step > 0.0f)) return;
		const float originX = physics.tiles != nullptr ? physics.tiles->OriginX() : 0.0f;
		const float originY = physics.tiles != nullptr ? physics.tiles->OriginY() : 0.0f;
		Scene scene;
		scene.grid = physics.tiles;
		scene.solids = physics.solids;
		const bool hasWorld = physics.tiles != nullptr || !physics.solids.empty();

		struct Water
		{
			ecs::Entity entity;
			Box area;
			WaterZone zone;
		};
		std::vector<Water> waters;
		registry.Each<graphics::Transform, WaterZone>(
		    [&](ecs::Entity entity, const graphics::Transform& at, const WaterZone& zone)
		{
			if (zone.width > 0.0f && zone.height > 0.0f)
				waters.push_back({entity, {at.position.x, at.position.y, zone.width, zone.height}, zone});
		});
		// A body in overlapping zones takes the first in scene order, not whichever the pool lists first.
		if (waters.size() > 1)
			std::sort(waters.begin(), waters.end(), [&](const Water& a, const Water& b)
		{
			return ecs::SceneOrderLess(registry, a.entity, b.entity);
		});

		registry.Each<graphics::Transform, Velocity, RigidBody, ecs::Optional<Collider>, ecs::Optional<BodyContacts>,
		              ecs::Optional<Submerged>>(
		    [&](ecs::Entity, graphics::Transform& transform, Velocity& velocity, RigidBody& body,
		        const Collider* collider, BodyContacts* contacts, Submerged* submerged)
		{
			// Where the body is: its collider's box, or the Transform's point.
			Box extent{transform.position.x, transform.position.y, 0.0f, 0.0f};
			if (collider != nullptr) extent = BoundsOf(WorldShape(*collider, transform));
			const float centreX = extent.x + extent.w * 0.5f;
			const float centreY = extent.y + extent.h * 0.5f;
			float gravityScale = body.gravityScale;
			float drag = body.drag;
			float maxSpeed = body.maxSpeed;
			Submerged state;
			for (const Water& water : waters)
			{
				if (centreX < water.area.x || centreX >= water.area.Right() || centreY < water.area.y ||
				    centreY >= water.area.Bottom())
					continue;
				gravityScale *= water.zone.gravityScale;
				drag += water.zone.drag;
				if (water.zone.maxSpeed > 0.0f && (maxSpeed <= 0.0f || water.zone.maxSpeed < maxSpeed))
					maxSpeed = water.zone.maxSpeed;
				state.inWater = true;
				state.depth = 1.0f;
				if (extent.h > 0.0f)
				{
					const float top = std::max(extent.y, water.area.y);
					const float bottom = std::min(extent.Bottom(), water.area.Bottom());
					state.depth = std::clamp((bottom - top) / extent.h, 0.0f, 1.0f);
				}
				break;
			}
			if (submerged != nullptr) *submerged = state;

			velocity.x += physics.gravityX * gravityScale * step;
			velocity.y += physics.gravityY * gravityScale * step;
			if (drag > 0.0f)
			{
				const float keep = std::max(0.0f, 1.0f - drag * step);
				velocity.x *= keep;
				velocity.y *= keep;
			}
			if (maxSpeed > 0.0f)
			{
				const float speed = std::hypot(velocity.x, velocity.y);
				if (speed > maxSpeed)
				{
					const float scale = maxSpeed / speed;
					velocity.x *= scale;
					velocity.y *= scale;
				}
			}

			if (collider == nullptr || !body.collide || !hasWorld)
			{
				transform.position.x += velocity.x * step;
				transform.position.y += velocity.y * step;
				if (contacts != nullptr) *contacts = {};
				return;
			}

			// The box's pixel position is the floor of where it is, and the fraction rides in the remainder, so the
			// body's true position is always box + remainder and a slow body still gets there.
			const BoxPlacement place = PlaceBox(*collider, transform, originX, originY);
			Body mover;
			mover.box = {static_cast<int>(std::floor(place.x)), static_cast<int>(std::floor(place.y)), place.w,
			             place.h};
			mover.remainderX = place.x - std::floor(place.x);
			mover.remainderY = place.y - std::floor(place.y);

			const Contacts hitX = MoveX(mover, velocity.x * step, scene);
			const Contacts hitY = MoveY(mover, velocity.y * step, scene);
			// Something blocking the way leaves no use for a fraction of a pixel pushing into it: sit flush against it.
			if ((hitX.left && velocity.x < 0.0f) || (hitX.right && velocity.x > 0.0f)) mover.remainderX = 0.0f;
			if ((hitY.up && velocity.y < 0.0f) || (hitY.down && velocity.y > 0.0f)) mover.remainderY = 0.0f;

			transform.position.x = static_cast<float>(mover.box.x) + mover.remainderX + originX - place.shiftX;
			transform.position.y = static_cast<float>(mover.box.y) + mover.remainderY + originY - place.shiftY;

			// A body resting on something gains gravity * dt each step before it is stopped again, so that much is not
			// a hit worth bouncing off, however strong the gravity or slow the frame rate.
			const float restX = physics.restSpeed + std::abs(physics.gravityX * gravityScale) * step;
			const float restY = physics.restSpeed + std::abs(physics.gravityY * gravityScale) * step;
			if ((hitX.left && velocity.x < 0.0f) || (hitX.right && velocity.x > 0.0f))
			{
				velocity.x = Rebound(velocity.x, body.bounce, restX);
			}
			if ((hitY.up && velocity.y < 0.0f) || (hitY.down && velocity.y > 0.0f))
			{
				velocity.y = Rebound(velocity.y, body.bounce, restY);
			}
			if (contacts != nullptr)
			{
				// Probed after the move, so a body resting against a wall still reports it once its speed is 0.
				*contacts = BodyContacts{Blocked(mover.box.Moved(-1, 0), scene), Blocked(mover.box.Moved(1, 0), scene),
				                         Blocked(mover.box.Moved(0, -1), scene), BlockedBelow(mover, scene)};
			}
		});
	}

	void PhysicsSystem(ecs::World& world, const ecs::FrameContext& context)
	{
		const PhysicsWorld* physics = world.resources.TryGet<PhysicsWorld>();
		if (physics != nullptr) StepPhysics(world.registry, *physics, context.dt);
	}
} // namespace engine::collision

namespace engine::collision
{
	std::optional<WaterHit> FindWaterZone(const ecs::Registry& registry, const PixelBox& box)
	{
		const float top = static_cast<float>(box.y);
		const float bottom = static_cast<float>(box.Bottom());
		const float centreX = static_cast<float>(box.x) + static_cast<float>(box.w) * 0.5f;
		const float centreY = (top + bottom) * 0.5f;
		std::optional<WaterHit> found;
		for (const ecs::Entity entity : registry.EntitiesOf<WaterZone>())
		{
			const WaterZone* zone = registry.TryGetComponent<WaterZone>(entity);
			const graphics::Transform* at = registry.TryGetComponent<graphics::Transform>(entity);
			if (zone == nullptr || at == nullptr || !(zone->width > 0.0f) || !(zone->height > 0.0f)) continue;
			const float left = at->position.x;
			const float zoneTop = at->position.y;
			if (centreX < left || centreX >= left + zone->width || centreY < zoneTop ||
			    centreY >= zoneTop + zone->height)
				continue;
			// Overlapping zones: the first in scene order wins, not the lowest entity number.
			if (found.has_value() && !ecs::SceneOrderLess(registry, entity, found->entity)) continue;
			WaterHit hit;
			hit.entity = entity;
			hit.zone = *zone;
			hit.depth = 1.0f;
			if (box.h > 0)
			{
				const float overlap = std::min(bottom, zoneTop + zone->height) - std::max(top, zoneTop);
				hit.depth = std::clamp(overlap / static_cast<float>(box.h), 0.0f, 1.0f);
			}
			found = hit;
		}
		return found;
	}
} // namespace engine::collision
