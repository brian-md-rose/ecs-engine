#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

#include "application/scheduledgame.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/states.hpp"
#include "ecs/world.hpp"
#include "input/input.hpp"

namespace
{
	using namespace engine::ecs;

	enum class Mode : std::uint8_t
	{
		Overworld,
		Menu,
		Dialogue,
		Battle
	};

	struct Log
	{
		std::vector<int> calls;
	};

	template <int N> void Record(World& world, const FrameContext&)
	{
		world.resources.Get<Log>().calls.push_back(N);
	}

	// Codes: 1x enter, 2x exit, 3x pause, 4x resume; the units say which Mode.
	// 91 = an update system run only on top in Overworld, 92 = one run while Overworld is on top or covered.
	void WalkOnTop(World& world, const FrameContext&)
	{
		world.resources.Get<Log>().calls.push_back(91);
	}
	void DrawBeneath(World& world, const FrameContext&)
	{
		world.resources.Get<Log>().calls.push_back(92);
	}

	struct Fixture
	{
		engine::application::ScheduledGame game;
		engine::input::Input input;

		Fixture()
		{
			game.world.resources.Emplace<Log>();
			game.scheduler.AddState(game.world, Mode::Overworld);
			game.scheduler.AddOnEnter(Mode::Overworld, "EnterOverworld", Record<10>);
			game.scheduler.AddOnEnter(Mode::Menu, "EnterMenu", Record<11>);
			game.scheduler.AddOnEnter(Mode::Dialogue, "EnterDialogue", Record<12>);
			game.scheduler.AddOnExit(Mode::Overworld, "ExitOverworld", Record<20>);
			game.scheduler.AddOnExit(Mode::Menu, "ExitMenu", Record<21>);
			game.scheduler.AddOnExit(Mode::Dialogue, "ExitDialogue", Record<22>);
			game.scheduler.AddOnPause(Mode::Overworld, "PauseOverworld", Record<30>);
			game.scheduler.AddOnPause(Mode::Menu, "PauseMenu", Record<31>);
			game.scheduler.AddOnResume(Mode::Overworld, "ResumeOverworld", Record<40>);
			game.scheduler.AddOnResume(Mode::Menu, "ResumeMenu", Record<41>);
			game.scheduler.Add(Phase::Update, "Walk", WalkOnTop, InState<Mode::Overworld>);
			game.scheduler.Add(Phase::Update, "Draw", DrawBeneath, InStateOrBeneath<Mode::Overworld>);
			Update(); // enters Overworld
			Calls().clear();
		}

		void Update() { game.Update(1.0 / 60.0, input); }
		[[nodiscard]] std::vector<int>& Calls() { return game.world.resources.Get<Log>().calls; }
		[[nodiscard]] State<Mode>& StateRes() { return game.world.resources.Get<State<Mode>>(); }
		[[nodiscard]] NextState<Mode>& Next() { return game.world.resources.Get<NextState<Mode>>(); }
	};
} // namespace

TEST_CASE("Push covers the current value without exiting it", "[ecs][states][stack]")
{
	Fixture f;
	f.Next().Push(Mode::Menu);
	f.Update();

	CHECK(f.StateRes().value == Mode::Menu);
	CHECK(f.StateRes().Depth() == 1);
	CHECK(f.StateRes().Is(Mode::Menu));
	CHECK_FALSE(f.StateRes().Is(Mode::Overworld));
	CHECK(f.StateRes().IsOrBeneath(Mode::Overworld));
	// pause first, then enter; no exit of the covered value
	CHECK(f.Calls() == std::vector<int>{30, 11, 92});
}

TEST_CASE("Pop exits the top and resumes the covered value without entering it again", "[ecs][states][stack]")
{
	Fixture f;
	f.Next().Push(Mode::Menu);
	f.Update();
	f.Calls().clear();

	f.Next().Pop();
	f.Update();
	CHECK(f.StateRes().value == Mode::Overworld);
	CHECK(f.StateRes().Depth() == 0);
	CHECK(f.Calls() == std::vector<int>{21, 40, 91, 92});
}

TEST_CASE("Only the top value's conditions are true, a covered one keeps its beneath condition", "[ecs][states][stack]")
{
	Fixture f;
	f.Next().Push(Mode::Menu);
	f.Update();
	f.Calls().clear();
	f.Update();
	CHECK(f.Calls() == std::vector<int>{92}); // Walk stopped, Draw continues
}

TEST_CASE("Stacks go several deep and come back in order", "[ecs][states][stack]")
{
	Fixture f;
	f.Next().Push(Mode::Menu);
	f.Update();
	f.Next().Push(Mode::Dialogue);
	f.Update();
	CHECK(f.StateRes().Depth() == 2);
	CHECK(f.StateRes().IsOrBeneath(Mode::Overworld));
	CHECK(f.StateRes().IsOrBeneath(Mode::Menu));
	CHECK_FALSE(f.StateRes().IsOrBeneath(Mode::Battle));

	f.Calls().clear();
	f.Next().Pop();
	f.Update();
	CHECK(f.StateRes().value == Mode::Menu);
	CHECK(f.Calls() == std::vector<int>{22, 41, 92});
	f.Next().Pop();
	f.Update();
	CHECK(f.StateRes().value == Mode::Overworld);
	CHECK(f.StateRes().Depth() == 0);
}

TEST_CASE("Set replaces only the top value and leaves what is beneath", "[ecs][states][stack]")
{
	Fixture f;
	f.Next().Push(Mode::Menu);
	f.Update();
	f.Calls().clear();
	f.Next().Set(Mode::Dialogue);
	f.Update();
	CHECK(f.StateRes().value == Mode::Dialogue);
	CHECK(f.StateRes().Depth() == 1);
	CHECK(f.StateRes().IsOrBeneath(Mode::Overworld));
	CHECK(f.Calls() == std::vector<int>{21, 12, 92}); // the menu exits, the dialogue enters, the overworld is untouched
}

TEST_CASE("A pop with nothing beneath is ignored", "[ecs][states][stack]")
{
	Fixture f;
	f.Next().Pop();
	f.Update();
	CHECK(f.StateRes().value == Mode::Overworld);
	CHECK_FALSE(f.Next().Pending());
	CHECK(f.Calls() == std::vector<int>{91, 92});
}

TEST_CASE("The last request of any kind wins", "[ecs][states][stack]")
{
	Fixture f;
	f.Next().Push(Mode::Menu);
	f.Next().Set(Mode::Dialogue);
	CHECK(f.Next().Pending());
	f.Update();
	CHECK(f.StateRes().value == Mode::Dialogue);
	CHECK(f.StateRes().Depth() == 0);

	f.Next().Set(Mode::Menu);
	f.Next().Pop();
	f.Update();
	CHECK(f.StateRes().value == Mode::Dialogue); // a pop with nothing beneath does nothing
}

TEST_CASE("DespawnOnExit removes the popped screen's entities, not the covered screen's", "[ecs][states][stack]")
{
	Fixture f;
	const Entity overworldThing = f.game.world.registry.Create();
	f.game.world.registry.Add<DespawnOnExit<Mode>>(overworldThing, DespawnOnExit<Mode>{Mode::Overworld});
	f.Next().Push(Mode::Menu);
	f.Update();
	const Entity menuThing = f.game.world.registry.Create();
	f.game.world.registry.Add<DespawnOnExit<Mode>>(menuThing, DespawnOnExit<Mode>{Mode::Menu});

	f.Next().Pop();
	f.Update();
	CHECK(f.game.world.registry.IsAlive(overworldThing));
	CHECK_FALSE(f.game.world.registry.IsAlive(menuThing));
}

TEST_CASE("Pushing the value that is already on top stacks another copy", "[ecs][states][stack]")
{
	Fixture f;
	f.Next().Push(Mode::Menu);
	f.Update();
	f.Next().Push(Mode::Menu);
	f.Update();
	CHECK(f.StateRes().Depth() == 2);
	f.Next().Pop();
	f.Update();
	CHECK(f.StateRes().value == Mode::Menu);
	CHECK(f.StateRes().Depth() == 1);
}

TEST_CASE("Pending sees every kind of request and Clear drops them all", "[ecs][states][stack]")
{
	Fixture f;
	CHECK_FALSE(f.Next().Pending());
	f.Next().Push(Mode::Menu);
	CHECK(f.Next().Pending());
	CHECK_FALSE(f.Next().requested.has_value()); // requested is the Set request only
	f.Next().Clear();
	CHECK_FALSE(f.Next().Pending());
	f.Next().Pop();
	CHECK(f.Next().Pending());
	f.Next().Clear();
	CHECK_FALSE(f.Next().Pending());
}

TEST_CASE("SetAll leaves every pushed value, top first, and enters the new one", "[ecs][states][stack]")
{
	Fixture f;
	f.Next().Push(Mode::Menu);
	f.Update();
	f.Next().Push(Mode::Dialogue);
	f.Update();
	f.Calls().clear();

	f.Next().SetAll(Mode::Battle);
	f.Update();
	CHECK(f.StateRes().value == Mode::Battle);
	CHECK(f.StateRes().Depth() == 0);
	// Dialogue, Menu, then Overworld exit; Battle has no systems of its own here.
	CHECK(f.Calls() == std::vector<int>{22, 21, 20});
}

TEST_CASE("SetAll with nothing beneath behaves like Set", "[ecs][states][stack]")
{
	Fixture f;
	f.Update();
	f.Calls().clear();
	f.Next().SetAll(Mode::Overworld);
	f.Update();
	CHECK(f.Calls() == std::vector<int>{91, 92});
}
