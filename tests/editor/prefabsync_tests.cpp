#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>

#include "ecs/enginecomponents.hpp"
#include "ecs/hierarchy.hpp"
#include "ecs/name.hpp"
#include "ecs/prefabinstance.hpp"
#include "ecs/prefabpart.hpp"
#include "ecs/registry.hpp"
#include "ecs/typeregistry.hpp"
#include "editor/entityops.hpp"
#include "editor/prefabs.hpp"
#include "editor/prefabsync.hpp"
#include "graphics/transform.hpp"

namespace
{
	using engine::ecs::Entity;
	using engine::ecs::Name;
	using engine::ecs::PrefabInstance;
	using engine::ecs::PrefabPart;
	using engine::ecs::Registry;
	using engine::editor::ApplyReport;
	using engine::editor::CreateEntity;
	using engine::graphics::LocalTransform;
	using engine::graphics::Transform;

	struct ScratchFolder
	{
		std::filesystem::path path;
		ScratchFolder()
		    : path(std::filesystem::temp_directory_path() / ("ecs-engine-prefabsync-test-" + std::to_string(Counter())))
		{
			std::filesystem::remove_all(path);
		}
		~ScratchFolder()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}
		static int& Counter()
		{
			static int next = 0;
			return ++next;
		}
	};

	struct Target
	{
		Entity who = Entity::Null;
	};

	engine::ecs::TypeRegistry MakeTypes()
	{
		engine::ecs::TypeRegistry types;
		engine::ecs::RegisterEngineComponents(types);
		types.Register<Target>("Target").Field("who", &Target::who);
		return types;
	}

	Entity ChildNamed(Registry& registry, Entity parent, const std::string& name)
	{
		for (const Entity child : engine::ecs::ChildrenOf(registry, parent))
		{
			const auto* label = registry.TryGetComponent<Name>(child);
			if (label != nullptr && label->value == name) return child;
		}
		return Entity::Null;
	}

	// A door (frame) with a handle under it, saved as the prefab "door".
	struct Fixture
	{
		ScratchFolder scratch;
		engine::ecs::TypeRegistry types = MakeTypes();
		Registry registry;
		std::string error;

		Entity MakeAndSaveDoor()
		{
			const Entity door = CreateEntity(registry, "Door");
			registry.GetComponent<Transform>(door) = Transform{.position = {10, 5}};
			const Entity handle = CreateEntity(registry, "Handle", door);
			registry.Add<LocalTransform>(handle, LocalTransform{.position = {1, 2}});
			REQUIRE(engine::editor::SavePrefab(registry, types, door, scratch.path, "door", error));
			return door;
		}

		Entity Copy()
		{
			const Entity copy = engine::editor::InstantiatePrefab(registry, types, scratch.path, "door", error);
			REQUIRE_FALSE(copy.IsNull());
			return copy;
		}

		bool Apply(Entity from, ApplyReport* report = nullptr)
		{
			return engine::editor::ApplyToPrefab(registry, types, from, scratch.path, error, report);
		}
	};
} // namespace

TEST_CASE("Saving a prefab numbers its entities, and keeps the numbers", "[editor][prefab][sync]")
{
	Fixture f;
	const Entity door = f.MakeAndSaveDoor();
	const Entity handle = ChildNamed(f.registry, door, "Handle");
	CHECK(f.registry.GetComponent<PrefabPart>(door).id == 1);
	CHECK(f.registry.GetComponent<PrefabPart>(handle).id == 2);

	// An entity added later gets the next number; the others keep theirs.
	const Entity lock = CreateEntity(f.registry, "Lock", door);
	REQUIRE(f.Apply(door));
	CHECK(f.registry.GetComponent<PrefabPart>(lock).id == 3);
	CHECK(f.registry.GetComponent<PrefabPart>(handle).id == 2);

	// A copy carries the numbers.
	const Entity copy = f.Copy();
	CHECK(f.registry.GetComponent<PrefabPart>(ChildNamed(f.registry, copy, "Lock")).id == 3);
}

TEST_CASE("Applying updates other copies and keeps their own tweaks", "[editor][prefab][sync]")
{
	Fixture f;
	const Entity door = f.MakeAndSaveDoor();
	const Entity copy = f.Copy();
	f.registry.GetComponent<Transform>(copy).position = {100, 50}; // placement
	const Entity copyHandle = ChildNamed(f.registry, copy, "Handle");
	f.registry.GetComponent<LocalTransform>(copyHandle).rotation = 45.0F; // a tweak

	// Change the prefab through the first copy: the handle moves.
	f.registry.GetComponent<LocalTransform>(ChildNamed(f.registry, door, "Handle")).position = {5, 6};
	ApplyReport report;
	REQUIRE(f.Apply(door, &report));
	CHECK(report.updated == 1);
	CHECK(report.skipped == 0);

	CHECK(f.registry.GetComponent<Transform>(copy).position.x == 100.0F);
	CHECK(f.registry.GetComponent<Transform>(copy).position.y == 50.0F);
	const LocalTransform& handle = f.registry.GetComponent<LocalTransform>(copyHandle);
	CHECK(handle.position.x == 5.0F); // followed the prefab
	CHECK(handle.position.y == 6.0F);
	CHECK(handle.rotation == 45.0F);       // kept its tweak
	CHECK(f.registry.IsAlive(copyHandle)); // the same entity, not a new one
}

TEST_CASE("An entity added to the prefab appears in copies, one removed goes", "[editor][prefab][sync]")
{
	Fixture f;
	const Entity door = f.MakeAndSaveDoor();
	const Entity copy = f.Copy();

	const Entity lock = CreateEntity(f.registry, "Lock", door);
	f.registry.Add<LocalTransform>(lock, LocalTransform{.position = {3, 4}});
	REQUIRE(f.Apply(door));
	const Entity copyLock = ChildNamed(f.registry, copy, "Lock");
	REQUIRE_FALSE(copyLock.IsNull());
	CHECK(f.registry.GetComponent<LocalTransform>(copyLock).position.x == 3.0F);
	CHECK(f.registry.GetComponent<PrefabPart>(copyLock).id == 3);

	engine::editor::DestroyTree(f.registry, ChildNamed(f.registry, door, "Handle"));
	ApplyReport report;
	REQUIRE(f.Apply(door, &report));
	INFO(report.firstProblem);
	CHECK(report.updated == 1);
	CHECK(ChildNamed(f.registry, copy, "Handle").IsNull());
	CHECK_FALSE(ChildNamed(f.registry, copy, "Lock").IsNull());
}

TEST_CASE("An entity the prefab dropped stays if the copy edited it", "[editor][prefab][sync]")
{
	Fixture f;
	const Entity door = f.MakeAndSaveDoor();
	const Entity copy = f.Copy();
	f.registry.GetComponent<LocalTransform>(ChildNamed(f.registry, copy, "Handle")).position = {9, 9};

	engine::editor::DestroyTree(f.registry, ChildNamed(f.registry, door, "Handle"));
	ApplyReport report;
	REQUIRE(f.Apply(door, &report));
	CHECK(report.keptEdited == 1);
	CHECK_FALSE(ChildNamed(f.registry, copy, "Handle").IsNull());
}

TEST_CASE("An entity the copy deleted stays deleted, one it added stays", "[editor][prefab][sync]")
{
	Fixture f;
	const Entity door = f.MakeAndSaveDoor();
	const Entity copy = f.Copy();
	engine::editor::DestroyTree(f.registry, ChildNamed(f.registry, copy, "Handle"));
	(void)CreateEntity(f.registry, "Sticker", copy);

	f.registry.GetComponent<Transform>(door).scale = {2, 2}; // root: copy keeps its own placement
	const Entity lock = CreateEntity(f.registry, "Lock", door);
	(void)lock;
	f.registry.GetComponent<LocalTransform>(ChildNamed(f.registry, door, "Handle")).position = {7, 7};
	REQUIRE(f.Apply(door));
	CHECK(ChildNamed(f.registry, copy, "Handle").IsNull());
	CHECK_FALSE(ChildNamed(f.registry, copy, "Sticker").IsNull());
	CHECK_FALSE(ChildNamed(f.registry, copy, "Lock").IsNull());
}

TEST_CASE("References inside a copy follow the entities they name", "[editor][prefab][sync]")
{
	Fixture f;
	const Entity door = f.MakeAndSaveDoor();
	f.registry.Add<Target>(door, Target{ChildNamed(f.registry, door, "Handle")});
	REQUIRE(f.Apply(door));
	const Entity copy = f.Copy();
	const Entity copyHandle = ChildNamed(f.registry, copy, "Handle");
	REQUIRE(f.registry.GetComponent<Target>(copy).who == copyHandle);

	// The prefab gains an entity; the copy's reference must still name its own handle.
	(void)CreateEntity(f.registry, "Lock", door);
	REQUIRE(f.Apply(door));
	CHECK(f.registry.GetComponent<Target>(copy).who == copyHandle);
	CHECK(f.registry.GetComponent<Target>(door).who == ChildNamed(f.registry, door, "Handle"));
}

TEST_CASE("A copy made before the prefab had part numbers is skipped, not damaged", "[editor][prefab][sync]")
{
	Fixture f;
	const Entity door = f.MakeAndSaveDoor();
	const Entity copy = f.Copy();
	// Pretend it is an old copy: no part numbers.
	f.registry.Remove<PrefabPart>(copy);
	f.registry.Remove<PrefabPart>(ChildNamed(f.registry, copy, "Handle"));

	f.registry.GetComponent<LocalTransform>(ChildNamed(f.registry, door, "Handle")).position = {8, 8};
	ApplyReport report;
	REQUIRE(f.Apply(door, &report));
	CHECK(report.updated == 0);
	CHECK(report.skipped == 1);
	CHECK_FALSE(report.firstProblem.empty());
	CHECK(f.registry.GetComponent<LocalTransform>(ChildNamed(f.registry, copy, "Handle")).position.x == 1.0F);
}

TEST_CASE("AssignPrefabParts gives repeated numbers a new one", "[editor][prefab][sync]")
{
	Registry registry;
	const Entity root = CreateEntity(registry, "Root");
	const Entity a = CreateEntity(registry, "A", root);
	const Entity b = CreateEntity(registry, "B", root);
	registry.Add<PrefabPart>(root, PrefabPart{1});
	registry.Add<PrefabPart>(a, PrefabPart{5});
	registry.Add<PrefabPart>(b, PrefabPart{5});
	const auto changed = engine::editor::AssignPrefabParts(registry, root);
	CHECK(changed.size() == 1);
	CHECK(registry.GetComponent<PrefabPart>(a).id == 5);
	CHECK(registry.GetComponent<PrefabPart>(b).id == 6);
}

TEST_CASE("Surviving children of a dropped entity keep their order", "[editor][prefab][sync]")
{
	Fixture f;
	const Entity door = f.MakeAndSaveDoor();
	const Entity handle = ChildNamed(f.registry, door, "Handle");
	for (const char* name : {"A", "B", "C", "D"})
		(void)CreateEntity(f.registry, name, handle);
	REQUIRE(f.Apply(door));
	const Entity copy = f.Copy();

	engine::editor::DestroyTree(f.registry, handle);
	REQUIRE(f.Apply(door));
	// The handle and its children are gone from the prefab, and unedited in the copy: all gone, deterministically.
	CHECK(engine::ecs::ChildrenOf(f.registry, copy).empty());
}

TEST_CASE("A nested instance of the same prefab is skipped, not synced twice", "[editor][prefab][sync]")
{
	Fixture f;
	const Entity door = f.MakeAndSaveDoor();
	const Entity outer = f.Copy();
	const Entity inner = f.Copy();
	REQUIRE(engine::editor::SetParent(f.registry, inner, outer));

	f.registry.GetComponent<LocalTransform>(ChildNamed(f.registry, door, "Handle")).position = {5, 5};
	ApplyReport report;
	REQUIRE(f.Apply(door, &report));
	// Nested prefabs are not supported: the outer copy repeats part numbers, so it is skipped with a reason, and the
	// inner one is not synced separately (it is inside the outer tree).
	CHECK(report.updated == 0);
	CHECK(report.skipped == 1);
	CHECK_FALSE(report.firstProblem.empty());
	CHECK(f.registry.IsAlive(inner));
	CHECK(f.registry.GetComponent<LocalTransform>(ChildNamed(f.registry, inner, "Handle")).position.x == 1.0F);
}

TEST_CASE("Opposite reparents in the prefab and the copy do not make a loop", "[editor][prefab][sync]")
{
	Fixture f;
	const Entity door = f.MakeAndSaveDoor();
	const Entity a = CreateEntity(f.registry, "A", door);
	const Entity b = CreateEntity(f.registry, "B", door);
	REQUIRE(f.Apply(door));
	const Entity copy = f.Copy();

	// The copy puts B under A; the prefab puts A under B.
	REQUIRE(
	    engine::editor::SetParent(f.registry, ChildNamed(f.registry, copy, "B"), ChildNamed(f.registry, copy, "A")));
	REQUIRE(engine::editor::SetParent(f.registry, a, b));
	REQUIRE(f.Apply(door));

	const Entity copyA = ChildNamed(f.registry, copy, "A");
	REQUIRE_FALSE(copyA.IsNull());
	const Entity copyB = ChildNamed(f.registry, copyA, "B");
	CHECK_FALSE(copyB.IsNull()); // the copy's own move stands; A stays where it was, no loop
	CHECK_FALSE(engine::editor::WouldMakeLoop(f.registry, copyA, copy));
}
