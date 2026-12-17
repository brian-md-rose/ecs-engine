#include "collision/platforms.hpp"

#include <algorithm>
#include <cmath>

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
		[[nodiscard]] bool CanShift(const Body& body, int dir, const std::vector<Placed>& crates, const Placed* self,
		                            const Scene& scene, int depth, int maxChain)
		{
			const PixelBox next = body.box.Moved(dir, 0);
			if (Blocked(next, scene)) return false;
			for (const Placed& crate : crates)
			{
				if (&crate == self || !Overlap(next, crate.body.box)) continue;
				if (depth >= maxChain) return false;
				if (!CanShift(crate.body, dir, crates, &crate, scene, depth + 1, maxChain)) return false;
			}
			return true;
		}

		void DoShift(Body& body, int dir, std::vector<Placed>& crates, const Placed* self)
		{
			const PixelBox next = body.box.Moved(dir, 0);
			for (Placed& crate : crates)
			{
				if (&crate == self || !Overlap(next, crate.body.box)) continue;
				DoShift(crate.body, dir, crates, &crate);
			}
			body.box = next;
		}
	} // namespace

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
			if (registry.HasComponent<RigidBody>(entity) || registry.HasComponent<PlatformRider>(entity))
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
		Contacts contacts;
		if (!registry.IsAlive(pusher)) return contacts;
		const graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(pusher);
		const Collider* collider = registry.TryGetComponent<Collider>(pusher);
		if (transform == nullptr || collider == nullptr) return contacts;
		const float originX = physics.tiles != nullptr ? physics.tiles->OriginX() : 0.0f;
		const float originY = physics.tiles != nullptr ? physics.tiles->OriginY() : 0.0f;

		Placed self = Place(pusher, *collider, *transform, originX, originY);
		std::vector<Placed> crates;
		registry.Each<graphics::Transform, Collider, Pushable>(
		    [&](ecs::Entity entity, const graphics::Transform& at, const Collider& box, const Pushable&)
		{
			if (entity != pusher) crates.push_back(Place(entity, box, at, originX, originY));
		});

		Scene scene;
		scene.grid = physics.tiles;
		scene.solids = physics.solids;

		const float total = self.body.remainderX + dx;
		const int pixels = static_cast<int>(std::trunc(total));
		self.body.remainderX = total - static_cast<float>(pixels);
		const int dir = pixels < 0 ? -1 : 1;
		for (int i = 0; i < std::abs(pixels); ++i)
		{
			if (!CanShift(self.body, dir, crates, nullptr, scene, 0, maxChain))
			{
				self.body.remainderX = 0.0f; // flush against whatever stopped it
				(dir < 0 ? contacts.left : contacts.right) = true;
				break;
			}
			DoShift(self.body, dir, crates, nullptr);
		}

		WriteBack(registry, self, originX, originY, true);
		for (const Placed& crate : crates)
			WriteBack(registry, crate, originX, originY);
		return contacts;
	}
} // namespace engine::collision
