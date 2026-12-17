#include "collision/platforms.hpp"

#include <algorithm>
#include <cmath>
#include <span>

#include "collision/colliders.hpp"
#include "graphics/transform.hpp"

namespace engine::collision
{
	namespace
	{
		struct Placed
		{
			ecs::Entity entity = ecs::Entity::Null;
			Body body;
			PixelBox start{};    // where it began, to write back only what moved
			float shiftX = 0.0f; // Transform position + shift is the box's top-left
			float shiftY = 0.0f;
		};

		[[nodiscard]] Placed Place(ecs::Entity entity, const Collider& collider, const graphics::Transform& transform,
		                           float originX, float originY)
		{
			Placed placed;
			placed.entity = entity;
			int w = 1;
			int h = 1;
			if (collider.kind == ColliderKind::Circle)
			{
				w = h = std::max(1, static_cast<int>(std::ceil(collider.radius * 2.0f)));
				placed.shiftX = collider.offsetX - collider.radius;
				placed.shiftY = collider.offsetY - collider.radius;
			}
			else
			{
				w = std::max(1, static_cast<int>(std::lround(collider.width)));
				h = std::max(1, static_cast<int>(std::lround(collider.height)));
				placed.shiftX = collider.offsetX;
				placed.shiftY = collider.offsetY;
			}
			const float x = transform.position.x + placed.shiftX - originX;
			const float y = transform.position.y + placed.shiftY - originY;
			placed.body.box = {static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)), w, h};
			placed.body.remainderX = x - std::floor(x);
			placed.body.remainderY = y - std::floor(y);
			placed.start = placed.body.box;
			return placed;
		}

		void WriteBack(ecs::Registry& registry, const Placed& placed, float originX, float originY, bool force = false)
		{
			graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(placed.entity);
			if (transform == nullptr || (!force && placed.body.box == placed.start)) return;
			transform->position.x =
			    static_cast<float>(placed.body.box.x) + placed.body.remainderX + originX - placed.shiftX;
			transform->position.y =
			    static_cast<float>(placed.body.box.y) + placed.body.remainderY + originY - placed.shiftY;
		}

		[[nodiscard]] bool Overlap(const PixelBox& a, const PixelBox& b) noexcept
		{
			return a.x < b.Right() && b.x < a.Right() && a.y < b.Bottom() && b.y < a.Bottom();
		}

		// Whether `body` can shift one pixel by dir, pushing the crates in its way (not `self`), `depth` crates deep.
		[[nodiscard]] bool CanShift(const Body& body, int dir, std::span<const Body> crates, const Body* self,
		                            const Scene& scene, int depth, int maxChain)
		{
			const PixelBox next = body.box.Moved(dir, 0);
			if (Blocked(next, scene)) return false;
			for (const Body& crate : crates)
			{
				if (&crate == self || !Overlap(next, crate.box)) continue;
				if (depth >= maxChain) return false;
				if (!CanShift(crate, dir, crates, &crate, scene, depth + 1, maxChain)) return false;
			}
			return true;
		}

		// Moves `body` one pixel by dir after the crates in its way. Each crate moves at most once per pixel step
		// (`moved`), however many bodies in the chain overlap it, since CanShift approved one pixel.
		void DoShift(Body& body, int dir, std::span<Body> crates, const Body* self, std::vector<const Body*>& moved)
		{
			const PixelBox next = body.box.Moved(dir, 0);
			std::vector<Body*> inTheWay;
			for (Body& crate : crates)
			{
				if (&crate == self || !Overlap(next, crate.box)) continue;
				inTheWay.push_back(&crate);
			}
			for (Body* crate : inTheWay)
			{
				if (std::find(moved.begin(), moved.end(), crate) != moved.end()) continue;
				moved.push_back(crate);
				DoShift(*crate, dir, crates, crate, moved);
			}
			body.box = next;
		}
	} // namespace

	Contacts PushMove(Body& pusher, float dx, std::span<Body> crates, const Scene& scene, int maxChain)
	{
		Contacts contacts;
		const float total = pusher.remainderX + dx;
		const int pixels = static_cast<int>(std::trunc(total));
		pusher.remainderX = total - static_cast<float>(pixels);
		const int dir = pixels < 0 ? -1 : 1;
		std::vector<const Body*> moved;
		for (int i = 0; i < std::abs(pixels); ++i)
		{
			if (!CanShift(pusher, dir, crates, nullptr, scene, 0, maxChain))
			{
				pusher.remainderX = 0.0f; // flush against whatever stopped it
				(dir < 0 ? contacts.left : contacts.right) = true;
				break;
			}
			moved.clear();
			DoShift(pusher, dir, crates, nullptr, moved);
		}
		return contacts;
	}

	std::vector<ecs::Entity> MovePlatform(ecs::Registry& registry, PhysicsWorld& physics, std::size_t solidIndex,
	                                      int dx, int dy)
	{
		std::vector<ecs::Entity> crushedEntities;
		if (solidIndex >= physics.solids.size()) return crushedEntities;
		const float originX = physics.tiles != nullptr ? physics.tiles->OriginX() : 0.0f;
		const float originY = physics.tiles != nullptr ? physics.tiles->OriginY() : 0.0f;

		std::vector<Placed> placed;
		registry.Each<graphics::Transform, Collider>(
		    [&](ecs::Entity entity, const graphics::Transform& transform, const Collider& collider)
		{
			if (registry.HasComponent<RigidBody>(entity) || registry.HasComponent<PlatformRider>(entity) ||
			    registry.HasComponent<Pushable>(entity))
				placed.push_back(Place(entity, collider, transform, originX, originY));
		});
		std::vector<Body> bodies;
		bodies.reserve(placed.size());
		for (const Placed& p : placed)
			bodies.push_back(p.body);

		Scene scene;
		scene.grid = physics.tiles;
		scene.solids = physics.solids;
		std::vector<std::size_t> crushed;
		MoveSolid(physics.solids[solidIndex], dx, dy, bodies, scene, crushed);

		for (std::size_t i = 0; i < placed.size(); ++i)
		{
			placed[i].body = bodies[i];
			WriteBack(registry, placed[i], originX, originY);
		}
		for (const std::size_t index : crushed)
			crushedEntities.push_back(placed[index].entity);
		return crushedEntities;
	}

	Contacts PushMove(ecs::Registry& registry, const PhysicsWorld& physics, ecs::Entity pusher, float dx, int maxChain)
	{
		if (!registry.IsAlive(pusher)) return {};
		const graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(pusher);
		const Collider* collider = registry.TryGetComponent<Collider>(pusher);
		if (transform == nullptr || collider == nullptr) return {};
		const float originX = physics.tiles != nullptr ? physics.tiles->OriginX() : 0.0f;
		const float originY = physics.tiles != nullptr ? physics.tiles->OriginY() : 0.0f;

		Placed self = Place(pusher, *collider, *transform, originX, originY);
		std::vector<Placed> crates;
		registry.Each<graphics::Transform, Collider, Pushable>(
		    [&](ecs::Entity entity, const graphics::Transform& at, const Collider& box, const Pushable&)
		    {
			    if (entity != pusher) crates.push_back(Place(entity, box, at, originX, originY));
		    });
		std::vector<Body> bodies;
		bodies.reserve(crates.size());
		for (const Placed& crate : crates)
			bodies.push_back(crate.body);

		Scene scene;
		scene.grid = physics.tiles;
		scene.solids = physics.solids;
		const Contacts contacts = PushMove(self.body, dx, bodies, scene, maxChain);

		WriteBack(registry, self, originX, originY, true);
		for (std::size_t i = 0; i < crates.size(); ++i)
		{
			crates[i].body = bodies[i];
			WriteBack(registry, crates[i], originX, originY);
		}
		return contacts;
	}

	std::size_t AppendBodySolids(const ecs::Registry& registry, std::vector<Solid>& solids, const TileGrid* grid,
	                             const BodySolidOptions& options)
	{
		const float originX = grid != nullptr ? grid->OriginX() : 0.0f;
		const float originY = grid != nullptr ? grid->OriginY() : 0.0f;
		std::size_t added = 0;
		for (const ecs::Entity entity : registry.AllEntities())
		{
			const graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(entity);
			const Collider* collider = registry.TryGetComponent<Collider>(entity);
			if (transform == nullptr || collider == nullptr) continue;
			const bool wanted = (options.pushables && registry.HasComponent<Pushable>(entity)) ||
			                    (options.riders && registry.HasComponent<PlatformRider>(entity)) ||
			                    (options.rigidBodies && registry.HasComponent<RigidBody>(entity));
			if (!wanted) continue;
			solids.push_back(Solid{Place(entity, *collider, *transform, originX, originY).body.box, false});
			++added;
		}
		return added;
	}
} // namespace engine::collision
