#include "collision/physics.hpp"

#include <algorithm>
#include <cmath>

#include "collision/colliders.hpp"
#include "ecs/registry.hpp"
#include "ecs/scheduler.hpp"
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

		registry.Each<graphics::Transform, Velocity, RigidBody, ecs::Optional<Collider>, ecs::Optional<BodyContacts>>(
		    [&](ecs::Entity, graphics::Transform& transform, Velocity& velocity, RigidBody& body,
		        const Collider* collider, BodyContacts* contacts)
		{
			velocity.x += physics.gravityX * body.gravityScale * step;
			velocity.y += physics.gravityY * body.gravityScale * step;
			if (body.drag > 0.0f)
			{
				const float keep = std::max(0.0f, 1.0f - body.drag * step);
				velocity.x *= keep;
				velocity.y *= keep;
			}
			if (body.maxSpeed > 0.0f)
			{
				const float speed = std::hypot(velocity.x, velocity.y);
				if (speed > body.maxSpeed)
				{
					const float scale = body.maxSpeed / speed;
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
			const float restX = physics.restSpeed + std::abs(physics.gravityX * body.gravityScale) * step;
			const float restY = physics.restSpeed + std::abs(physics.gravityY * body.gravityScale) * step;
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
