#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

#include "ecs/commandbuffer.hpp"
#include "ecs/entity.hpp"
#include "ecs/hierarchy.hpp"
#include "ecs/registry.hpp"

namespace
{
	using engine::ecs::CommandBuffer;
	using engine::ecs::Entity;
	using engine::ecs::Parent;
	using engine::ecs::Registry;

	bool Contains(const std::vector<Entity>& entities, Entity entity)
	{
		return std::ranges::find(entities, entity) != entities.end();
	}
} // namespace

TEST_CASE("ChildrenOf and DescendantsOf follow Parent links", "[ecs][hierarchy]")
{
	Registry registry;
	const Entity panel = registry.Create();
	const Entity label = registry.Create();
	const Entity icon = registry.Create();
	const Entity iconShadow = registry.Create();
	const Entity elsewhere = registry.Create();
	registry.Add<Parent>(label, Parent{panel});
	registry.Add<Parent>(icon, Parent{panel});
	registry.Add<Parent>(iconShadow, Parent{icon});

	const std::vector<Entity> children = ChildrenOf(registry, panel);
	CHECK(children.size() == 2);
	CHECK(Contains(children, label));
	CHECK(Contains(children, icon));

	const std::vector<Entity> all = DescendantsOf(registry, panel);
	CHECK(all.size() == 3);
	CHECK(Contains(all, iconShadow));
	CHECK_FALSE(Contains(all, elsewhere));
	CHECK_FALSE(Contains(all, panel));

	CHECK(ChildrenOf(registry, elsewhere).empty());
}

TEST_CASE("DestroyWithChildren records the whole tree and nothing else", "[ecs][hierarchy]")
{
	Registry registry;
	const Entity panel = registry.Create();
	const Entity label = registry.Create();
	const Entity grandchild = registry.Create();
	const Entity other = registry.Create();
	registry.Add<Parent>(label, Parent{panel});
	registry.Add<Parent>(grandchild, Parent{label});

	CommandBuffer commands;
	DestroyWithChildren(registry, commands, panel);
	CHECK(registry.IsAlive(panel)); // only recorded so far
	commands.Apply(registry);

	CHECK_FALSE(registry.IsAlive(panel));
	CHECK_FALSE(registry.IsAlive(label));
	CHECK_FALSE(registry.IsAlive(grandchild));
	CHECK(registry.IsAlive(other));
}

TEST_CASE("WouldMakeParentLoop refuses a parent that is the child or below it", "[ecs][hierarchy]")
{
	Registry registry;
	const Entity a = registry.Create();
	const Entity b = registry.Create();
	const Entity c = registry.Create();
	const Entity stranger = registry.Create();
	registry.Add<Parent>(b, Parent{a});
	registry.Add<Parent>(c, Parent{b});

	CHECK(engine::ecs::WouldMakeParentLoop(registry, a, a));                 // itself
	CHECK(engine::ecs::WouldMakeParentLoop(registry, a, b));                 // a child of its own child
	CHECK(engine::ecs::WouldMakeParentLoop(registry, a, c));                 // under its own grandchild
	CHECK_FALSE(engine::ecs::WouldMakeParentLoop(registry, c, a));           // moving a leaf up is fine
	CHECK_FALSE(engine::ecs::WouldMakeParentLoop(registry, a, stranger));    // an unrelated entity
	CHECK_FALSE(engine::ecs::WouldMakeParentLoop(registry, a, Entity::Null)); // no parent at all
}

TEST_CASE("WouldMakeParentLoop answers true for a loop that is already there instead of hanging", "[ecs][hierarchy]")
{
	Registry registry;
	const Entity a = registry.Create();
	const Entity b = registry.Create();
	const Entity outsider = registry.Create();
	registry.Add<Parent>(a, Parent{b});
	registry.Add<Parent>(b, Parent{a}); // a loop that does not involve `outsider`

	CHECK(engine::ecs::WouldMakeParentLoop(registry, outsider, a));
}
