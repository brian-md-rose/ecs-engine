#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "collision/colliders.hpp"
#include "collision/physics.hpp"
#include "collision/platforms.hpp"
#include <vector>

#include "ecs/registry.hpp"
#include "graphics/transform.hpp"

using namespace engine;
using namespace engine::collision;
using Catch::Approx;

namespace
{
	ecs::Entity Make(ecs::Registry& r, float x, float y, float w, float h)
	{
		const ecs::Entity e = r.Create();
		r.Add<graphics::Transform>(e, graphics::Transform{.position = {x, y}});
		r.Add<Collider>(e, Collider{ColliderKind::Box, 0, 0, w, h, 0, 0});
		return e;
	}
	float Y(ecs::Registry& r, ecs::Entity e)
	{
		return r.GetComponent<graphics::Transform>(e).position.y;
	}


	float X(ecs::Registry& r, ecs::Entity e)
	{
		return r.GetComponent<graphics::Transform>(e).position.x;
	}
} // namespace

TEST_CASE("A moving platform carries riders and pushes bodies in its way", "[collision][platforms]")
{
	ecs::Registry r;
	PhysicsWorld physics;
	physics.solids.push_back(Solid{{0, 100, 40, 8}, false});
	const ecs::Entity rider = Make(r, 10, 92, 8, 8); // standing on the platform
	r.Add<PlatformRider>(rider);
	const ecs::Entity ball = Make(r, 44, 96, 8, 8); // beside the platform's right edge
	r.Add<Velocity>(ball, Velocity{});
	r.Add<RigidBody>(ball, RigidBody{});
	const ecs::Entity bystander = Make(r, 200, 92, 8, 8); // no RigidBody or PlatformRider: left alone
	r.GetComponent<graphics::Transform>(bystander).position.x = 40.5f;

	const auto crushed = MovePlatform(r, physics, 0, 6, 0);
	CHECK(crushed.empty());
	CHECK(physics.solids[0].box.x == 6);
	CHECK(X(r, rider) == Approx(16.0f));
	CHECK(X(r, ball) >= 46.0f); // pushed clear of the platform's new right edge (46)
	CHECK(X(r, bystander) == Approx(40.5f));
	CHECK(MovePlatform(r, physics, 5, 1, 0).empty()); // no such solid
}

TEST_CASE("A platform crushes a body that has nowhere to go", "[collision][platforms]")
{
	ecs::Registry r;
	PhysicsWorld physics;
	physics.solids.push_back(Solid{{0, 100, 20, 8}, false});
	physics.solids.push_back(Solid{{30, 90, 10, 30}, false}); // a wall
	const ecs::Entity ball = Make(r, 22, 96, 8, 8);           // between the platform and the wall
	r.Add<PlatformRider>(ball);
	const auto crushed = MovePlatform(r, physics, 0, 4, 0);
	REQUIRE(crushed.size() == 1);
	CHECK(crushed[0] == ball);
}

TEST_CASE("PushMove shoves a crate, a chain of crates, and stops at a wall", "[collision][platforms]")
{
	ecs::Registry r;
	PhysicsWorld physics;
	physics.solids.push_back(Solid{{60, 0, 10, 200}, false}); // wall at x 60
	const ecs::Entity player = Make(r, 0, 0, 8, 16);
	const ecs::Entity a = Make(r, 10, 0, 8, 8);
	const ecs::Entity b = Make(r, 18, 0, 8, 8);
	r.Add<Pushable>(a);
	r.Add<Pushable>(b);

	CHECK_FALSE(PushMove(r, physics, player, 5.0f).right);
	CHECK(X(r, player) == Approx(5.0f));
	CHECK(X(r, a) == Approx(13.0f)); // shoved ahead of the player (right edge 13)
	CHECK(X(r, b) == Approx(21.0f)); // and it shoved the next one
}

TEST_CASE("PushMove keeps the fraction, and a crate against a wall blocks the pusher", "[collision][platforms]")
{
	ecs::Registry r;
	PhysicsWorld physics;
	physics.solids.push_back(Solid{{60, 0, 10, 200}, false});
	const ecs::Entity player = Make(r, 40, 0, 8, 16);
	const ecs::Entity crate = Make(r, 50, 0, 8, 8); // 50..58, wall at 60
	r.Add<Pushable>(crate);

	CHECK_FALSE(PushMove(r, physics, player, 4.0f).right); // the crate is shoved to the wall, no further
	CHECK(X(r, crate) <= 52.0f);
	const Contacts hit = PushMove(r, physics, player, 20.0f);
	CHECK(hit.right);
	CHECK(X(r, crate) == Approx(52.0f));
	CHECK(X(r, player) == Approx(44.0f));
	// pushing the other way moves freely
	CHECK_FALSE(PushMove(r, physics, player, -3.5f).left);
	CHECK(X(r, player) == Approx(40.5f));
}

TEST_CASE("PushMove stops when too many crates are in a row", "[collision][platforms]")
{
	ecs::Registry r;
	PhysicsWorld physics;
	const ecs::Entity player = Make(r, 0, 0, 8, 8);
	for (int i = 0; i < 4; ++i)
	{
		const ecs::Entity crate = Make(r, 8.0f + 8.0f * static_cast<float>(i), 0, 8, 8);
		r.Add<Pushable>(crate);
	}
	CHECK(PushMove(r, physics, player, 3.0f, 3).right); // four in a row is more than 3
	CHECK(X(r, player) == Approx(0.0f));
	CHECK_FALSE(PushMove(r, physics, player, 3.0f, 4).right);
	CHECK(X(r, player) == Approx(3.0f));
}

TEST_CASE("PushMove works on plain Bodies, with no entities", "[collision][platforms]")
{
	PhysicsWorld physics;
	physics.solids.push_back(Solid{{60, 0, 10, 200}, false});
	Scene scene;
	scene.solids = physics.solids;
	Body player;
	player.box = {40, 0, 8, 16};
	std::vector<Body> crates(1);
	crates[0].box = {50, 0, 8, 8};
	CHECK_FALSE(PushMove(player, 4.0f, crates, scene).right);
	CHECK(player.box.x == 44);
	CHECK(crates[0].box.x == 52); // 52 + 8 = 60, flush with the wall; the player's edge is 52
	const Contacts hit = PushMove(player, 10.0f, crates, scene);
	CHECK(hit.right);
	CHECK(player.box.x == 44);
	CHECK_FALSE(PushMove(player, -3.0f, crates, scene).left);
	CHECK(player.box.x == 41);
}

TEST_CASE("AppendBodySolids turns crates and riders into Solids for a plain-Body scene", "[collision][platforms]")
{
	ecs::Registry r;
	const ecs::Entity crate = Make(r, 10, 20, 8, 8);
	r.Add<Pushable>(crate);
	const ecs::Entity rider = Make(r, 30, 40, 6, 6);
	r.Add<PlatformRider>(rider);
	Make(r, 50, 60, 4, 4); // a plain collider: left out

	std::vector<Solid> solids{Solid{{0, 0, 1, 1}, true}};
	CHECK(AppendBodySolids(r, solids) == 1); // pushables only by default
	REQUIRE(solids.size() == 2);
	CHECK(solids[1].box == PixelBox{10, 20, 8, 8});
	CHECK_FALSE(solids[1].oneWay);
	CHECK(solids[0].oneWay); // what was there is untouched
	CHECK(AppendBodySolids(r, solids, nullptr, BodySolidOptions{.pushables = false, .riders = true}) == 1);
	CHECK(solids[2].box == PixelBox{30, 40, 6, 6});

	Scene scene;
	scene.solids = solids;
	Body walker;
	walker.box = {0, 20, 8, 8};
	CHECK(Blocked(walker.box.Moved(6, 0), scene)); // the crate stops a body stepped by other code
}

TEST_CASE("A one-way platform carries a rider on top and ignores a body beside it", "[collision][platforms]")
{
	ecs::Registry r;
	PhysicsWorld physics;
	physics.solids.push_back(Solid{{0, 100, 40, 4}, true});
	const ecs::Entity rider = Make(r, 10, 92, 8, 8);
	r.Add<PlatformRider>(rider);
	const ecs::Entity inside = Make(r, 20, 100, 8, 8); // overlapping the one-way box: it passes through, not pushed
	r.Add<PlatformRider>(inside);
	const auto crushed = MovePlatform(r, physics, 0, 5, 0);
	CHECK(crushed.empty());
	CHECK(physics.solids[0].oneWay);
	CHECK(X(r, rider) == Approx(15.0f));
	CHECK(X(r, inside) == Approx(20.0f));
}

TEST_CASE("A platform carries a Pushable crate that has no RigidBody", "[collision][platforms]")
{
	ecs::Registry r;
	PhysicsWorld physics;
	physics.solids.push_back(Solid{{0, 100, 40, 8}, false});
	const ecs::Entity crate = Make(r, 10, 92, 8, 8);
	r.Add<Pushable>(crate);
	CHECK(MovePlatform(r, physics, 0, 0, -4).empty()); // up: the crate on top rides with it
	CHECK(Y(r, crate) == Approx(88.0f));
}

TEST_CASE("A wide pusher against two crates moves each crate once, or not at all", "[collision][platforms]")
{
	PhysicsWorld physics;
	Scene scene;
	scene.solids = physics.solids;
	Body pusher;
	pusher.box = {0, 0, 16, 24}; // tall: it touches both crates
	std::vector<Body> crates(2);
	crates[0].box = {16, 0, 8, 8};
	crates[1].box = {16, 12, 8, 8}; // beside the first, not touching it
	CHECK_FALSE(PushMove(pusher, 3.0f, crates, scene).right);
	CHECK(pusher.box.x == 3);
	CHECK(crates[0].box.x == 19); // each moved exactly as far as the pusher, not twice
	CHECK(crates[1].box.x == 19);

	// Crates that already overlap each other cannot be pushed apart or along safely: the push stops, nothing moves.
	pusher.box = {0, 0, 16, 16};
	crates[0].box = {16, 0, 8, 8};
	crates[1].box = {16, 6, 8, 8};
	CHECK(PushMove(pusher, 1.0f, crates, scene).right);
	CHECK(pusher.box.x == 0);
	CHECK(crates[0].box.x == 16);
	CHECK(crates[1].box.x == 16);
}
