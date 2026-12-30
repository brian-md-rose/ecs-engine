#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "collision/shapes.hpp"

namespace
{
	using Catch::Matchers::WithinAbs;
	using namespace engine::collision;
} // namespace

TEST_CASE("Boxes overlap only when they share area", "[collision]")
{
	const Box a{0, 0, 10, 10};
	CHECK(Overlaps(a, Box{5, 5, 10, 10}));
	CHECK(Overlaps(a, Box{2, 2, 2, 2})); // inside
	CHECK_FALSE(Overlaps(a, Box{10, 0, 5, 5})); // touching edges
	CHECK_FALSE(Overlaps(a, Box{0, 10, 5, 5}));
	CHECK_FALSE(Overlaps(a, Box{20, 20, 5, 5}));
}

TEST_CASE("Circles overlap when closer than their radii", "[collision]")
{
	const Circle a{0, 0, 5};
	CHECK(Overlaps(a, Circle{8, 0, 5}));
	CHECK_FALSE(Overlaps(a, Circle{10, 0, 5})); // touching
	CHECK_FALSE(Overlaps(a, Circle{20, 0, 5}));
	CHECK(Overlaps(a, Circle{0, 0, 0.5F})); // inside
}

TEST_CASE("A circle and a box overlap by the box's nearest point", "[collision]")
{
	const Box box{0, 0, 10, 10};
	CHECK(Overlaps(box, Circle{5, 5, 1}));     // centre inside
	CHECK(Overlaps(box, Circle{12, 5, 3}));    // reaches the right side
	CHECK_FALSE(Overlaps(box, Circle{13, 5, 3})); // touching the side
	CHECK_FALSE(Overlaps(box, Circle{13, 13, 4})); // the corner is at distance sqrt(18) = 4.24
	CHECK(Overlaps(box, Circle{13, 13, 5}));
	CHECK(Overlaps(Circle{12, 5, 3}, box)); // either order
}

TEST_CASE("Shapes of either kind compare, and have bounds", "[collision]")
{
	const Shape box = Shape::OfBox({0, 0, 10, 10});
	const Shape circle = Shape::OfCircle({12, 5, 3});
	CHECK(Overlaps(box, circle));
	CHECK(Overlaps(circle, box));
	CHECK(Overlaps(box, box));
	CHECK(Overlaps(circle, circle));
	CHECK(BoundsOf(circle) == Box{9, 2, 6, 6});
	CHECK(BoundsOf(box) == Box{0, 0, 10, 10});
}

TEST_CASE("Layer masks", "[collision]")
{
	CHECK(Layer(0) == 1u);
	CHECK(Layer(3) == 8u);
	CHECK(Layer(31) == 0x80000000u);
	CHECK(Layer(32) == 0u);
}

TEST_CASE("A sweep stops at the first contact", "[collision]")
{
	const Box target{20, 0, 10, 10};
	const SweepHit hit = Sweep({0, 0, 10, 10}, 30, 0, target);
	REQUIRE(hit.hit);
	CHECK_THAT(hit.time, WithinAbs(10.0 / 30.0, 1e-6));
	CHECK(hit.normalX == -1);
	CHECK(hit.normalY == 0);
}

TEST_CASE("A fast box does not tunnel through a thin wall", "[collision]")
{
	const Box wall{50, 0, 1, 100};
	const Box bullet{0, 40, 2, 2};
	// The end point is far past the wall, so a test of the end point alone would miss it.
	CHECK_FALSE(Overlaps(bullet.Moved(200, 0), wall));
	const SweepHit hit = Sweep(bullet, 200, 0, wall);
	REQUIRE(hit.hit);
	CHECK_THAT(hit.time, WithinAbs(48.0 / 200.0, 1e-6));
	CHECK(hit.normalX == -1);
}

TEST_CASE("A sweep lands on a floor from above and reports the top", "[collision]")
{
	const Box floor{0, 100, 200, 10};
	const SweepHit hit = Sweep({10, 80, 10, 10}, 0, 30, floor);
	REQUIRE(hit.hit);
	CHECK_THAT(hit.time, WithinAbs(10.0 / 30.0, 1e-6));
	CHECK(hit.normalY == -1);
	CHECK(hit.normalX == 0);
}

TEST_CASE("A box resting on a floor hits it at time zero when pushed down, and slides along it freely", "[collision]")
{
	const Box floor{0, 100, 200, 10};
	const Box resting{10, 90, 10, 10}; // bottom on the floor's top
	const SweepHit down = Sweep(resting, 0, 5, floor);
	REQUIRE(down.hit);
	CHECK(down.time == 0.0F);
	CHECK(down.normalY == -1);
	CHECK_FALSE(Sweep(resting, 40, 0, floor).hit); // sliding along it
	CHECK_FALSE(Sweep(resting, 0, -5, floor).hit); // moving away
}

TEST_CASE("A sweep misses when the path passes beside the target or stops short", "[collision]")
{
	const Box target{20, 0, 10, 10};
	CHECK_FALSE(Sweep({0, 20, 10, 10}, 30, 0, target).hit); // passes below
	CHECK_FALSE(Sweep({0, 0, 10, 10}, 5, 0, target).hit);   // stops short
	CHECK_FALSE(Sweep({0, 0, 10, 10}, -30, 0, target).hit); // moves away
	CHECK_FALSE(Sweep({40, 0, 10, 10}, 30, 0, target).hit); // target behind
	CHECK_FALSE(Sweep({0, 0, 10, 10}, 0, 0, target).hit);   // not moving
}

TEST_CASE("A diagonal sweep reports the side hit first", "[collision]")
{
	const Box target{20, 20, 10, 10};
	// Already level with the target in y, so the left face is the one reached.
	const SweepHit hit = Sweep({0, 12, 10, 10}, 30, 3, target);
	REQUIRE(hit.hit);
	CHECK(hit.normalX == -1);
	CHECK(hit.normalY == 0);
	// Already over the target in x, so the top face is the one reached.
	const SweepHit top = Sweep({12, 0, 10, 10}, 3, 30, target);
	REQUIRE(top.hit);
	CHECK(top.normalY == -1);
	CHECK(top.normalX == 0);
}

TEST_CASE("A box already overlapping the target hits at time zero with no side", "[collision]")
{
	const SweepHit hit = Sweep({0, 0, 10, 10}, 5, 0, {5, 5, 10, 10});
	REQUIRE(hit.hit);
	CHECK(hit.time == 0.0F);
	CHECK(hit.normalX == 0);
	CHECK(hit.normalY == 0);
}

TEST_CASE("A diagonal sweep into a corner reports the side entered last", "[collision]")
{
	const Box target{20, 20, 10, 10};
	// x range is entered at 1/3, y range at 2/3: the box meets the target when it enters the y range, on the top.
	const SweepHit hit = Sweep({0, 8, 10, 10}, 30, 3, target);
	REQUIRE(hit.hit);
	CHECK_THAT(hit.time, WithinAbs(2.0 / 3.0, 1e-6));
	CHECK(hit.normalY == -1);
}

TEST_CASE("A path that only grazes a corner is not a hit", "[collision]")
{
	// The boxes touch at one corner at time 0 and then move apart: touching is not overlapping.
	CHECK_FALSE(Sweep({0, 0, 10, 10}, 10, 10, {10, -10, 10, 10}).hit);
	// Moving into the corner's neighbour area does hit, at time 0.
	const SweepHit hit = Sweep({0, 0, 10, 10}, 10, -10, {10, -10, 10, 10});
	REQUIRE(hit.hit);
	CHECK(hit.time == 0.0F);
}

TEST_CASE("A path that meets a corner at one instant is not a hit", "[collision]")
{
	// At time 0.5 the two corners meet at (15, 5), then the box moves on past: entry and exit are equal.
	CHECK_FALSE(Sweep({0, 0, 10, 10}, 10, -10, {15, 5, 10, 10}).hit);
}

TEST_CASE("SegmentVsBox reports where a segment enters a box", "[collision][segment]")
{
	const Box box{10, 10, 10, 10};

	SECTION("crossing through")
	{
		const SegmentHit hit = SegmentVsBox(0, 15, 30, 15, box);
		CHECK(hit.hit);
		CHECK_THAT(hit.time, WithinAbs(1.0F / 3.0F, 1e-5));
	}
	SECTION("running the other way, and diagonally")
	{
		CHECK(SegmentVsBox(30, 15, 0, 15, box).hit);
		const SegmentHit diagonal = SegmentVsBox(0, 0, 30, 30, box);
		CHECK(diagonal.hit);
		CHECK_THAT(diagonal.time, WithinAbs(1.0F / 3.0F, 1e-5));
	}
	SECTION("ending inside")
	{
		const SegmentHit hit = SegmentVsBox(0, 15, 12, 15, box);
		CHECK(hit.hit);
		CHECK_THAT(hit.time, WithinAbs(10.0F / 12.0F, 1e-5));
	}
	SECTION("short of it, or past it")
	{
		CHECK_FALSE(SegmentVsBox(0, 15, 9, 15, box).hit);
		CHECK_FALSE(SegmentVsBox(0, 5, 30, 5, box).hit);
		CHECK_FALSE(SegmentVsBox(0, 0, 30, 5, box).hit);
	}
	SECTION("touching an edge or corner does not count")
	{
		CHECK_FALSE(SegmentVsBox(0, 15, 10, 15, box).hit);   // ends on the left edge
		CHECK_FALSE(SegmentVsBox(20, 15, 30, 15, box).hit);  // starts on the right edge
		CHECK_FALSE(SegmentVsBox(0, 10, 30, 10, box).hit);   // along the top edge
		CHECK_FALSE(SegmentVsBox(10, 0, 10, 30, box).hit);   // along the left edge
		CHECK_FALSE(SegmentVsBox(0, 0, 10, 10, box).hit);    // ends on the corner
		CHECK_FALSE(SegmentVsBox(0, 20, 20, 0, box).hit);    // only touches the corner at (10, 10)
	}
	SECTION("clipping a corner by a little still hits")
	{
		CHECK(SegmentVsBox(0, 22, 22, 0, box).hit); // x + y = 22 cuts the top-left corner by a little
		CHECK_FALSE(SegmentVsBox(0, 20, 20, 0, box).hit); // x + y = 20 passes through the corner point only
	}
	SECTION("parallel to a side, outside and inside the box")
	{
		CHECK_FALSE(SegmentVsBox(15, 0, 15, 5, box).hit);
		CHECK(SegmentVsBox(15, 0, 15, 30, box).hit);
		CHECK_FALSE(SegmentVsBox(5, 0, 5, 30, box).hit);
	}
	SECTION("wholly inside hits at time 0")
	{
		const SegmentHit hit = SegmentVsBox(12, 12, 18, 18, box);
		CHECK(hit.hit);
		CHECK(hit.time == 0.0F);
	}
	SECTION("a zero-length segment is a point")
	{
		CHECK(SegmentVsBox(15, 15, 15, 15, box).hit);
		CHECK_FALSE(SegmentVsBox(10, 15, 10, 15, box).hit); // on the edge
		CHECK_FALSE(SegmentVsBox(5, 5, 5, 5, box).hit);
	}
}
