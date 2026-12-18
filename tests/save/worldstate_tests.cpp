#include <catch2/catch_test_macros.hpp>

#include <string>

#include "ecs/hierarchy.hpp"
#include "ecs/registry.hpp"
#include "ecs/stableid.hpp"
#include "maps/maps.hpp"
#include "save/worldstate.hpp"

using namespace engine;
using namespace engine::save;

namespace
{
	ecs::Entity AddWall(ecs::Registry& r, const char* map, std::int64_t id)
	{
		const ecs::Entity e = r.Create();
		r.Add<maps::MapOwner>(e, maps::MapOwner{map});
		r.Add<ecs::StableId>(e, ecs::StableId{id});
		return e;
	}
} // namespace

TEST_CASE("A removed entity stays removed when its map loads again", "[save][world]")
{
	WorldState world;
	ecs::Registry first;
	const ecs::Entity wall = AddWall(first, "cave", 7);
	const ecs::Entity child = first.Create();
	first.Add<ecs::Parent>(child, ecs::Parent{wall});
	AddWall(first, "cave", 8);
	CHECK(world.Remove(first, wall));
	CHECK_FALSE(first.IsAlive(wall));
	CHECK_FALSE(first.IsAlive(child));
	CHECK(world.IsRemoved("cave", 7));
	CHECK_FALSE(world.IsRemoved("forest", 7)); // ids repeat between maps

	ecs::Registry second; // the room loads again, fresh
	const ecs::Entity again = AddWall(second, "cave", 7);
	const ecs::Entity other = AddWall(second, "cave", 8);
	const ecs::Entity elsewhere = AddWall(second, "forest", 7);
	CHECK(world.ApplyRemovals(second, "cave") == 1);
	CHECK_FALSE(second.IsAlive(again));
	CHECK(second.IsAlive(other));
	CHECK(second.IsAlive(elsewhere));
	CHECK(world.ApplyRemovals(second, "cave") == 0);
}

TEST_CASE("Remove refuses an entity that cannot be remembered", "[save][world]")
{
	WorldState world;
	ecs::Registry r;
	const ecs::Entity bare = r.Create();
	CHECK_FALSE(world.Remove(r, bare));
	CHECK(r.IsAlive(bare));
	const ecs::Entity noId = r.Create();
	r.Add<maps::MapOwner>(noId, maps::MapOwner{"cave"});
	CHECK_FALSE(world.Remove(r, noId));
	CHECK(world.Empty());
}

TEST_CASE("Flags and values read back and survive JSON", "[save][world]")
{
	WorldState world;
	CHECK(world.Flag("dash") == 0);
	CHECK(world.Flag("dash", -1) == -1);
	world.SetFlag("dash");
	world.SetFlag("coins", 12);
	world.SetFlag("boss", 0);
	world.MarkRemoved("cave", 3);
	world.MarkRemoved("cave", 1);
	world.SetValue("cave", 12, "open", 1);
	world.SetValue("forest", 2, "hits", 4);
	CHECK(world.HasFlag("boss"));
	CHECK_FALSE(world.HasFlag("nope"));
	CHECK(world.Value("cave", 12, "open") == std::optional<std::int64_t>{1});
	CHECK_FALSE(world.Value("cave", 12, "shut").has_value());

	const core::JsonValue json = world.ToJson();
	WorldState loaded;
	std::string error;
	REQUIRE(loaded.FromJson(*core::ParseJson(core::FormatJson(json)).value, error));
	CHECK(loaded.Flag("coins") == 12);
	CHECK(loaded.HasFlag("boss"));
	CHECK(loaded.IsRemoved("cave", 1));
	CHECK(loaded.IsRemoved("cave", 3));
	CHECK(loaded.Value("forest", 2, "hits") == std::optional<std::int64_t>{4});
	CHECK(loaded.ToJson() == json); // the same state writes the same text
}

TEST_CASE("FromJson refuses a bad document and keeps the state", "[save][world]")
{
	WorldState world;
	world.SetFlag("keep");
	std::string error;
	CHECK_FALSE(world.FromJson(core::JsonValue(5), error));
	CHECK_FALSE(world.FromJson(*core::ParseJson(R"({"removed":{"cave":["x"]}})").value, error));
	CHECK_FALSE(world.FromJson(*core::ParseJson(R"({"flags":{"a":"b"}})").value, error));
	CHECK_FALSE(error.empty());
	CHECK(world.HasFlag("keep"));
	CHECK(world.FromJson(core::JsonValue::Object(), error));
	CHECK(world.Empty());
}

TEST_CASE("ForgetMap clears one map and EntitiesWith filters", "[save][world]")
{
	WorldState world;
	world.MarkRemoved("a", 1);
	world.MarkRemoved("b", 1);
	world.ForgetMap("a");
	CHECK_FALSE(world.IsRemoved("a", 1));
	CHECK(world.IsRemoved("b", 1));

	ecs::Registry r;
	AddWall(r, "a", 1);
	const ecs::Entity both = AddWall(r, "a", 2);
	r.Add<ecs::Parent>(both, ecs::Parent{});
	CHECK(EntitiesWith<maps::MapOwner, ecs::StableId>(r).size() == 2);
	CHECK(EntitiesWith<ecs::Parent>(r).size() == 1);
}
