#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <functional>
#include <string>
#include <vector>

#include "ecs/registry.hpp"
#include "ecs/world.hpp"
#include "graphics/transform.hpp"
#include "sequence/easing.hpp"
#include "sequence/sequencer.hpp"
#include "sequence/tweens.hpp"

namespace
{
	using namespace engine;
	using Catch::Matchers::WithinAbs;
	using sequence::Ease;
	using sequence::Sequencer;
} // namespace

TEST_CASE("Every easing starts at 0, ends at 1 and clamps outside", "[sequence][easing]")
{
	const Ease all[] = {Ease::Linear,   Ease::InQuad,     Ease::OutQuad, Ease::InOutQuad, Ease::InCubic,
	                    Ease::OutCubic, Ease::InOutCubic, Ease::OutBack, Ease::OutBounce, Ease::Smooth};
	for (const Ease ease : all)
	{
		CHECK_THAT(sequence::ApplyEase(ease, 0.0f), WithinAbs(0.0, 1e-6));
		CHECK_THAT(sequence::ApplyEase(ease, 1.0f), WithinAbs(1.0, 1e-5));
		CHECK_THAT(sequence::ApplyEase(ease, -3.0f), WithinAbs(0.0, 1e-6));
		CHECK_THAT(sequence::ApplyEase(ease, 7.0f), WithinAbs(1.0, 1e-5));
	}
}

TEST_CASE("Easings have the shapes their names say", "[sequence][easing]")
{
	CHECK_THAT(sequence::ApplyEase(Ease::Linear, 0.25f), WithinAbs(0.25, 1e-6));
	CHECK(sequence::ApplyEase(Ease::InQuad, 0.5f) < 0.5f);
	CHECK(sequence::ApplyEase(Ease::OutQuad, 0.5f) > 0.5f);
	CHECK_THAT(sequence::ApplyEase(Ease::InOutQuad, 0.5f), WithinAbs(0.5, 1e-6));
	CHECK_THAT(sequence::ApplyEase(Ease::InOutCubic, 0.5f), WithinAbs(0.5, 1e-6));
	CHECK(sequence::ApplyEase(Ease::OutBack, 0.8f) > 1.0f); // overshoots before settling
	CHECK_THAT(sequence::ApplyEase(Ease::Smooth, 0.5f), WithinAbs(0.5, 1e-6));
	CHECK_THAT(sequence::ApplyEase(Ease::Smooth, 0.25f), WithinAbs(0.15625, 1e-6)); // 3t^2 - 2t^3
	CHECK(sequence::ApplyEase(Ease::Smooth, 0.1f) < 0.1f);                             // gentle start
	CHECK_THAT(sequence::EaseBetween(10.0f, 20.0f, 0.5f), WithinAbs(15.0, 1e-5));
	CHECK_THAT(sequence::EaseBetween(20.0f, 10.0f, 0.5f), WithinAbs(15.0, 1e-5));
}

TEST_CASE("Steps run in order and an empty sequencer is not busy", "[sequence]")
{
	Sequencer sequencer;
	CHECK(sequencer.Empty());
	CHECK_FALSE(sequencer.Busy());

	std::string log;
	sequencer
	    .Call(
	        [&]
	{
		log += 'a';
	})
	    .Wait(1.0f)
	    .Call([&]
	{
		log += 'b';
	});
	CHECK(sequencer.Size() == 3);
	CHECK(sequencer.Busy());

	(void)sequencer.Update(0.0); // the first call takes no time
	CHECK(log == "a");
	(void)sequencer.Update(0.5);
	CHECK(log == "a");
	(void)sequencer.Update(0.5);
	CHECK(log == "ab");
	CHECK(sequencer.Empty());
}

TEST_CASE("Time carries over between steps", "[sequence]")
{
	Sequencer sequencer;
	std::string log;
	sequencer.Wait(1.0f)
	    .Call(
	        [&]
	{
		log += 'a';
	})
	    .Wait(1.0f)
	    .Call([&]
	{
		log += 'b';
	});

	// 0.75 s updates: the first wait ends at 1.0 (in the second update), the next at 2.0 (in the third).
	(void)sequencer.Update(0.75);
	CHECK(log.empty());
	(void)sequencer.Update(0.75);
	CHECK(log == "a");
	(void)sequencer.Update(0.75);
	CHECK(log == "ab");
}

TEST_CASE("One large update runs everything that has come due", "[sequence]")
{
	Sequencer sequencer;
	int count = 0;
	sequencer.Wait(0.1f)
	    .Call(
	        [&]
	{
		++count;
	})
	    .Wait(0.1f)
	    .Call(
	        [&]
	{
		++count;
	})
	    .Wait(5.0f)
	    .Call([&]
	{
		++count;
	});
	const double leftOver = sequencer.Update(1.0);
	CHECK(count == 2);
	CHECK(leftOver == 0.0);
	CHECK(sequencer.Size() == 2);
}

TEST_CASE("Update returns the time left once the sequence has ended", "[sequence]")
{
	Sequencer sequencer;
	CHECK(sequencer.Update(0.5) == 0.5); // nothing to do: all of it is left
	sequencer.Wait(0.25f);
	CHECK_THAT(sequencer.Update(1.0), WithinAbs(0.75, 1e-9));
}

TEST_CASE("WaitUntil holds the sequence until the condition is true", "[sequence]")
{
	Sequencer sequencer;
	bool open = false;
	int asked = 0;
	bool after = false;
	sequencer
	    .WaitUntil(
	        [&]
	{
		++asked;
		return open;
	})
	    .Call([&]
	{
		after = true;
	});

	(void)sequencer.Update(1.0);
	(void)sequencer.Update(1.0);
	CHECK_FALSE(after);
	CHECK(asked == 2); // once per update
	open = true;
	(void)sequencer.Update(0.0);
	CHECK(after);
	CHECK(sequencer.Empty());
}

TEST_CASE("A WaitUntil that is already true takes no time", "[sequence]")
{
	Sequencer sequencer;
	bool after = false;
	sequencer
	    .WaitUntil(
	        []
	{
		return true;
	})
	    .Call([&]
	{
		after = true;
	});
	(void)sequencer.Update(0.0);
	CHECK(after);
}

TEST_CASE("A tween sets its start, steps through eased values and ends exactly on its end", "[sequence][tween]")
{
	Sequencer sequencer;
	std::vector<float> values;
	sequencer.Tween(10.0f, 20.0f, 1.0f, Ease::Linear, [&](float v)
	{
		values.push_back(v);
	});

	(void)sequencer.Update(0.25);
	(void)sequencer.Update(0.25);
	(void)sequencer.Update(1.0); // overshoots the end
	REQUIRE(values.size() >= 4);
	CHECK(values.front() == 10.0f);
	CHECK_THAT(values[1], WithinAbs(12.5, 1e-4));
	CHECK_THAT(values[2], WithinAbs(15.0, 1e-4));
	CHECK(values.back() == 20.0f); // exactly the end, never past it
	for (const float v : values)
		CHECK(v <= 20.0f);
	CHECK(sequencer.Empty());
}

TEST_CASE("A tween uses its ease and may overshoot between the ends", "[sequence][tween]")
{
	Sequencer sequencer;
	float seen = 0;
	float highest = 0;
	sequencer.Tween(0.0f, 1.0f, 1.0f, Ease::OutBack, [&](float v)
	{
		seen = v;
		if (v > highest) highest = v;
	});
	for (int i = 0; i < 20; ++i)
		(void)sequencer.Update(0.05);
	CHECK(highest > 1.0f);
	CHECK(seen == 1.0f);
}

TEST_CASE("A tween of no time sets its end at once and the next step follows in the same update", "[sequence][tween]")
{
	Sequencer sequencer;
	float value = 0;
	bool after = false;
	sequencer
	    .Tween(0.0f, 5.0f, 0.0f, Ease::Linear,
	           [&](float v)
	{
		value = v;
	})
	    .Call([&]
	{
		after = true;
	});
	(void)sequencer.Update(0.0);
	CHECK(value == 5.0f);
	CHECK(after);
}

TEST_CASE("Two tweens back to back take their summed time whatever the update size", "[sequence][tween]")
{
	Sequencer sequencer;
	float a = 0;
	float b = 0;
	sequencer
	    .Tween(0.0f, 1.0f, 1.0f, Ease::Linear,
	           [&](float v)
	{
		a = v;
	})
	    .Tween(0.0f, 1.0f, 1.0f, Ease::Linear, [&](float v)
	{
		b = v;
	});
	for (int i = 0; i < 7; ++i)
		(void)sequencer.Update(0.3); // 2.1 s
	CHECK(a == 1.0f);
	CHECK(b == 1.0f);
	CHECK(sequencer.Empty());

	Sequencer shorter;
	float c = 0;
	float d = 0;
	shorter
	    .Tween(0.0f, 1.0f, 1.0f, Ease::Linear,
	           [&](float v)
	{
		c = v;
	})
	    .Tween(0.0f, 1.0f, 1.0f, Ease::Linear, [&](float v)
	{
		d = v;
	});
	for (int i = 0; i < 5; ++i)
		(void)shorter.Update(0.3); // 1.5 s: the second one is about half way
	CHECK(c == 1.0f);
	CHECK_THAT(d, WithinAbs(0.5, 1e-4));
}

TEST_CASE("Steps appended by a call run after the queued ones", "[sequence]")
{
	Sequencer sequencer;
	std::string log;
	sequencer
	    .Call(
	        [&]
	{
		log += 'a';
		sequencer.Call([&]
		{
			log += 'c';
		});
	})
	    .Call([&]
	{
		log += 'b';
	});
	(void)sequencer.Update(0.0);
	CHECK(log == "abc");
}

TEST_CASE("Clear forgets the steps, also when a step asks for it", "[sequence]")
{
	Sequencer sequencer;
	int ran = 0;
	sequencer.Wait(1.0f).Call([&]
	{
		++ran;
	});
	sequencer.Clear();
	CHECK(sequencer.Empty());
	(void)sequencer.Update(5.0);
	CHECK(ran == 0);

	sequencer
	    .Call(
	        [&]
	{
		++ran;
		sequencer.Clear();
	})
	    .Call([&]
	{
		ran += 10;
	});
	(void)sequencer.Update(0.0);
	CHECK(ran == 1);
	CHECK(sequencer.Empty());
}

TEST_CASE("Skip runs the calls, ends the tweens on their end values and ignores waits", "[sequence]")
{
	Sequencer sequencer;
	std::string log;
	float value = 0;
	bool asked = false;
	sequencer
	    .Call(
	        [&]
	{
		log += 'a';
	})
	    .Wait(100.0f)
	    .Tween(0.0f, 3.0f, 100.0f, Ease::Linear,
	           [&](float v)
	{
		value = v;
	})
	    .WaitUntil(
	        [&]
	{
		asked = true;
		return false;
	})
	    .Call([&]
	{
		log += 'b';
	});
	sequencer.Skip();
	CHECK(log == "ab");
	CHECK(value == 3.0f);
	CHECK_FALSE(asked);
	CHECK(sequencer.Empty());
}

TEST_CASE("A step may skip the sequence it is in", "[sequence]")
{
	Sequencer sequencer;
	std::string log;
	sequencer
	    .Call(
	        [&]
	{
		log += 'a';
		sequencer.Skip();
	})
	    .Wait(50.0f)
	    .Call([&]
	{
		log += 'b';
	});
	(void)sequencer.Update(0.0);
	CHECK(log == "ab"); // a ran once, not twice
	CHECK(sequencer.Empty());
}

TEST_CASE("Together runs sequences side by side and ends with the last", "[sequence]")
{
	Sequencer sequencer;
	std::string log;
	Sequencer first;
	first.Wait(1.0f).Call([&]
	{
		log += 'a';
	});
	Sequencer second;
	second.Wait(2.0f).Call([&]
	{
		log += 'b';
	});
	sequencer.Together(std::move(first), std::move(second))
	    .Call([&]
	{
		log += 'c';
	});

	(void)sequencer.Update(1.0);
	CHECK(log == "a");
	(void)sequencer.Update(0.5);
	CHECK(log == "a");
	(void)sequencer.Update(0.5);
	CHECK(log == "abc"); // after both, in the same update
	CHECK(sequencer.Empty());
}

TEST_CASE("Time left by the last of a Together goes to the step after it", "[sequence]")
{
	Sequencer sequencer;
	float tween = 0;
	Sequencer one;
	one.Wait(1.0f);
	Sequencer two;
	two.Wait(0.5f);
	sequencer.Together(std::move(one), std::move(two))
	    .Tween(0.0f, 1.0f, 1.0f, Ease::Linear, [&](float v)
	{
		tween = v;
	});
	(void)sequencer.Update(1.5); // 1.0 for the Together, 0.5 into the tween
	CHECK_THAT(tween, WithinAbs(0.5, 1e-4));
}

TEST_CASE("A step that keeps appending itself is stopped rather than hanging", "[sequence]")
{
	Sequencer sequencer;
	int calls = 0;
	std::function<void()> again = [&]
	{
		++calls;
		sequencer.Call(again);
	};
	sequencer.Call(again);
	(void)sequencer.Update(0.0);
	CHECK(calls > 100);
	CHECK(calls <= 10001);
	CHECK(sequencer.Busy());
	sequencer.Clear();
}

TEST_CASE("SequencerSystem drains the sequencer resource", "[sequence]")
{
	ecs::World world;
	Sequencer& sequencer = world.resources.Emplace<Sequencer>();
	bool done = false;
	sequencer.Wait(0.5f).Call([&]
	{
		done = true;
	});
	ecs::FrameContext context;
	context.dt = 0.25;
	sequence::SequencerSystem(world, context);
	CHECK_FALSE(done);
	sequence::SequencerSystem(world, context);
	CHECK(done);

	ecs::World bare; // no resource: nothing happens
	sequence::SequencerSystem(bare, context);
}

TEST_CASE("Entity tweens start from where the entity is when the step begins", "[sequence][tween]")
{
	ecs::World world;
	const ecs::Entity entity = world.registry.Create();
	world.registry.Add<graphics::Transform>(entity, graphics::Position{0, 0});

	Sequencer sequencer;
	sequencer.Call([&]
	{
		world.registry.GetComponent<graphics::Transform>(entity).position = {100, 0};
	});
	sequence::TweenPosition(sequencer, world.registry, entity, {200, 40}, 1.0f);
	sequence::TweenRotation(sequencer, world.registry, entity, 90.0f, 1.0f);
	sequence::TweenScale(sequencer, world.registry, entity, {2, 3}, 1.0f);

	(void)sequencer.Update(0.5); // half way along the position tween, which began at 100
	const graphics::Transform& transform = world.registry.GetComponent<graphics::Transform>(entity);
	CHECK_THAT(transform.position.x, WithinAbs(150.0, 1e-3));
	CHECK_THAT(transform.position.y, WithinAbs(20.0, 1e-3));
	(void)sequencer.Update(0.5);
	CHECK(transform.position.x == 200.0f);
	(void)sequencer.Update(1.0);
	CHECK(transform.rotation == 90.0f);
	(void)sequencer.Update(1.0);
	CHECK(transform.scale.x == 2.0f);
	CHECK(transform.scale.y == 3.0f);
	CHECK(sequencer.Empty());
}

TEST_CASE("An entity tween does nothing once the entity is gone", "[sequence][tween]")
{
	ecs::World world;
	const ecs::Entity entity = world.registry.Create();
	world.registry.Add<graphics::Transform>(entity, graphics::Position{0, 0});

	Sequencer sequencer;
	bool after = false;
	sequence::TweenPosition(sequencer, world.registry, entity, {10, 10}, 1.0f);
	sequencer.Call([&]
	{
		after = true;
	});
	(void)sequencer.Update(0.25);
	world.registry.Destroy(entity);
	(void)sequencer.Update(2.0);
	CHECK(after);
	CHECK(sequencer.Empty());
}
