#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <vector>

#include "collision/mover.hpp"

using namespace engine::collision;

namespace
{
	// 10 x 6 tiles of 16 px: a floor on row 5, a wall at column 8 rows 0 to 4.
	TileGrid MakeGrid()
	{
		TileGrid grid(10, 6, 16);
		for (int x = 0; x < 10; ++x) grid.Set(x, 5, Shapes::Solid());
		for (int y = 0; y < 5; ++y) grid.Set(8, y, Shapes::Solid());
		return grid;
	}
} // namespace

TEST_CASE("A body falls to the floor and stops", "[collision][mover]")
{
	const TileGrid grid = MakeGrid();
	const Scene scene{&grid, {}, nullptr};
	Body body{{16, 0, 10, 10}};
	const Contacts contacts = MoveY(body, 200.0F, scene);
	CHECK(contacts.down);
	CHECK_FALSE(contacts.up);
	CHECK(body.box.Bottom() == 80);
	CHECK(BlockedBelow(body, scene));
}

TEST_CASE("Fractions add up across updates", "[collision][mover]")
{
	const TileGrid grid = MakeGrid();
	const Scene scene{&grid, {}, nullptr};
	Body body{{16, 40, 10, 10}};
	for (int i = 0; i < 4; ++i) MoveX(body, 0.5F, scene);
	CHECK(body.box.x == 18);
	for (int i = 0; i < 4; ++i) MoveX(body, -0.5F, scene);
	CHECK(body.box.x == 16);
}

TEST_CASE("A wall stops a body and reports the side", "[collision][mover]")
{
	const TileGrid grid = MakeGrid();
	const Scene scene{&grid, {}, nullptr};
	Body body{{16, 40, 10, 10}, 0.0F, 0.0F};
	const Contacts contacts = MoveX(body, 500.0F, scene);
	CHECK(contacts.right);
	CHECK_FALSE(contacts.left);
	CHECK(body.box.Right() == 128);
	CHECK(body.remainderX == 0.0F);
	const Contacts back = MoveX(body, -500.0F, scene);
	CHECK(back.left);
	CHECK(body.box.x == 0); // the left edge of the map is a wall
}

TEST_CASE("A big step cannot tunnel through a thin solid", "[collision][mover]")
{
	TileGrid grid(10, 6, 16);
	const Solid door{{50, 0, 2, 96}, false};
	const Solid solids[] = {door};
	const Scene scene{&grid, solids, nullptr};
	Body body{{10, 40, 8, 8}};
	const Contacts contacts = MoveX(body, 1000.0F, scene);
	CHECK(contacts.right);
	CHECK(body.box.Right() == 50);
}

TEST_CASE("A top-only tile is landed on from above and passed through from below", "[collision][mover]")
{
	TileGrid grid(10, 6, 16);
	grid.Set(2, 3, Shapes::TopOnly());
	const Scene scene{&grid, {}, nullptr};
	Body rising{{32, 64, 10, 10}};
	const Contacts up = MoveY(rising, -40.0F, scene);
	CHECK_FALSE(up.up);
	CHECK(rising.box.y == 24);

	Body falling{{32, 0, 10, 10}};
	const Contacts down = MoveY(falling, 100.0F, scene);
	CHECK(down.down);
	CHECK(falling.box.Bottom() == 48);

	Body dropping{{32, 38, 10, 10}};
	MoveOptions drop;
	drop.dropThrough = true;
	MoveY(dropping, 100.0F, scene, drop);
	CHECK(dropping.box.y > 38);
}

TEST_CASE("A body walks up and down a slope with stepUp and snapDown", "[collision][mover]")
{
	TileGrid grid(10, 6, 16);
	for (int x = 0; x < 10; ++x) grid.Set(x, 5, Shapes::Solid());
	grid.Set(3, 4, Shapes::Slope(0, 16));
	grid.Set(4, 4, Shapes::Slope(16, 0));
	const Scene scene{&grid, {}, nullptr};
	MoveOptions walk;
	walk.stepUp = 1;
	walk.snapDown = 2;
	Body body{{16, 70, 8, 10}}; // standing on the floor
	REQUIRE(BlockedBelow(body, scene));
	const int startY = body.box.y;
	int highest = startY;
	for (int i = 0; i < 80; ++i)
	{
		MoveX(body, 1.0F, scene, walk);
		highest = std::min(highest, body.box.y);
		CHECK(BlockedBelow(body, scene)); // never in the air, up or down the hump
	}
	CHECK(body.box.x == 96);
	CHECK(highest <= startY - 8); // it climbed the hump
	CHECK(body.box.y == startY);  // and came back to the floor
}

TEST_CASE("A moving platform carries a rider", "[collision][mover]")
{
	TileGrid grid(20, 6, 16);
	Solid platform{{32, 60, 40, 8}, false};
	Body rider{{40, 50, 10, 10}};
	Body bystander{{40, 20, 10, 10}};
	Body bodies[] = {rider, bystander};
	REQUIRE(RidesOn(bodies[0], platform));
	REQUIRE_FALSE(RidesOn(bodies[1], platform));
	std::vector<std::size_t> crushed;
	const Scene scene{&grid, {}, nullptr};
	MoveSolid(platform, 6, 0, bodies, scene, crushed);
	CHECK(platform.box.x == 38);
	CHECK(bodies[0].box.x == 46);
	CHECK(bodies[1].box.x == 40);
	MoveSolid(platform, 0, -10, bodies, scene, crushed);
	CHECK(platform.box.y == 50);
	CHECK(bodies[0].box.y == 40);
	MoveSolid(platform, 0, 14, bodies, scene, crushed);
	CHECK(bodies[0].box.Bottom() == platform.box.y);
	CHECK(crushed.empty());
}

TEST_CASE("A solid pushes a body in its way, and crushes one against a wall", "[collision][mover]")
{
	TileGrid grid(10, 6, 16);
	grid.Set(6, 1, Shapes::Solid()); // a wall block at x 96..112
	Solid block{{0, 16, 20, 16}, false};
	Body body{{30, 16, 10, 10}};
	Body bodies[] = {body};
	std::vector<std::size_t> crushed;
	const Scene scene{&grid, {}, nullptr};
	MoveSolid(block, 14, 0, bodies, scene, crushed); // right edge 34 overlaps the body at 30
	CHECK(bodies[0].box.x == 34);
	CHECK(crushed.empty());

	bodies[0].box.x = 80;
	block.box.x = 40; // right edge 60
	MoveSolid(block, 25, 0, bodies, scene, crushed); // edge 85: the body is pushed to 85, its edge at 95
	CHECK(bodies[0].box.x == 85);
	CHECK(crushed.empty());
	MoveSolid(block, 5, 0, bodies, scene, crushed); // edge 90, the wall stops the body at 86
	CHECK(crushed.size() == 1);
	CHECK(crushed[0] == 0);
}

TEST_CASE("A one-way solid is stood on, not pushed against", "[collision][mover]")
{
	TileGrid grid(10, 6, 16);
	const Solid ledge{{20, 40, 40, 4}, true};
	const Solid solids[] = {ledge};
	const Scene scene{&grid, solids, nullptr};
	Body below{{30, 60, 10, 10}};
	const Contacts up = MoveY(below, -50.0F, scene);
	CHECK_FALSE(up.up);
	CHECK(below.box.y == 10);
	Body above{{30, 0, 10, 10}};
	const Contacts down = MoveY(above, 100.0F, scene);
	CHECK(down.down);
	CHECK(above.box.Bottom() == 40);
	Body side{{0, 38, 10, 10}};
	MoveX(side, 100.0F, scene);
	CHECK(side.box.x > 50);
}

TEST_CASE("Odd amounts move nothing", "[collision][mover]")
{
	const TileGrid grid = MakeGrid();
	const Scene scene{&grid, {}, nullptr};
	Body body{{16, 40, 10, 10}};
	MoveX(body, std::numeric_limits<float>::quiet_NaN(), scene);
	MoveY(body, std::numeric_limits<float>::infinity(), scene);
	CHECK(body.box.x == 16);
	CHECK(body.box.y == 40);
}

TEST_CASE("A one-way solid carries riders but never pushes", "[collision][mover]")
{
	TileGrid grid(20, 6, 16);
	Solid ledge{{32, 60, 40, 4}, true};
	Body bodies[] = {Body{{40, 50, 10, 10}}, Body{{50, 58, 10, 10}}}; // on top, and one overlapping it
	std::vector<std::size_t> crushed;
	const Scene scene{&grid, {}, nullptr};
	MoveSolid(ledge, 8, 0, bodies, scene, crushed);
	CHECK(bodies[0].box.x == 48);
	CHECK(bodies[1].box.x == 50);
	CHECK(crushed.empty());
}

TEST_CASE("A solid dropping onto a body crushes it against the floor", "[collision][mover]")
{
	TileGrid grid(10, 6, 16);
	for (int x = 0; x < 10; ++x) grid.Set(x, 5, Shapes::Solid());
	Solid press{{16, 20, 30, 10}, false};
	Body bodies[] = {Body{{20, 70, 10, 10}}}; // standing on the floor at y 80
	std::vector<std::size_t> crushed;
	const Scene scene{&grid, {}, nullptr};
	MoveSolid(press, 0, 45, bodies, scene, crushed); // bottom reaches 75: pushes the body down into the floor
	CHECK(crushed.size() == 1);
	MoveSolid(press, 3, 5, bodies, scene, crushed); // still overlapping on both axes: reported once
	CHECK(crushed.size() == 1);
}

TEST_CASE("stepUp climbs low steps but not under a ceiling", "[collision][mover]")
{
	TileGrid grid(10, 6, 16);
	for (int x = 0; x < 10; ++x) grid.Set(x, 5, Shapes::Solid());
	const Solid step{{40, 78, 16, 2}, false}; // a 2 px step on the floor
	const Solid solids[] = {step};
	const Scene scene{&grid, solids, nullptr};
	MoveOptions options;
	options.stepUp = 1;
	Body low{{20, 70, 10, 10}};
	CHECK(MoveX(low, 40.0F, scene, options).right); // 2 px is too tall for stepUp 1
	options.stepUp = 2;
	Body body{{20, 70, 10, 10}};
	MoveX(body, 40.0F, scene, options);
	CHECK(body.box.x == 60);
	CHECK(body.box.y == 68);
	const Solid ceiling{{0, 64, 200, 6}, false}; // too low to climb under
	const Solid both[] = {step, ceiling};
	const Scene tight{&grid, both, nullptr};
	Body under{{20, 70, 10, 10}};
	CHECK(MoveX(under, 40.0F, tight, options).right);
}

TEST_CASE("cornerSlip slides a rising body past the edge of a ceiling", "[collision][mover]")
{
	// A ceiling block over x 30..70, y 20..30. The body's top is at 30, so it can't rise, and 4 pixels of it are under
	// the block's left edge.
	const std::vector<Solid> solids{{{30, 20, 40, 10}, false}};
	const Scene scene{nullptr, solids, nullptr};
	const Body start{{24, 30, 10, 10}};

	SECTION("0 leaves the body stuck, as before")
	{
		Body body = start;
		const Contacts contacts = MoveY(body, -3.0F, scene);
		CHECK(contacts.up);
		CHECK(body.box == PixelBox{24, 30, 10, 10});
	}

	SECTION("it slips the fewest pixels, to the left here, and keeps rising")
	{
		MoveOptions options;
		options.cornerSlip = 8;
		Body body = start;
		const Contacts contacts = MoveY(body, -3.0F, scene, options);
		CHECK_FALSE(contacts.up);
		CHECK(body.box.x == 20);
		CHECK(body.box.y == 27);
	}

	SECTION("the preferred side wins when both work")
	{
		// Directly under a 10-wide block: 10 pixels either way.
		const std::vector<Solid> centred{{{30, 20, 10, 10}, false}};
		const Scene sceneCentred{nullptr, centred, nullptr};
		MoveOptions options;
		options.cornerSlip = 12;
		Body right{{30, 30, 10, 10}};
		MoveY(right, -1.0F, sceneCentred, options);
		CHECK(right.box.x == 40);
		options.cornerSlipFirst = -1;
		Body left{{30, 30, 10, 10}};
		MoveY(left, -1.0F, sceneCentred, options);
		CHECK(left.box.x == 20);
	}

	SECTION("it stops when the corner is further than cornerSlip")
	{
		MoveOptions options;
		options.cornerSlip = 3;
		Body body = start;
		const Contacts contacts = MoveY(body, -3.0F, scene, options);
		CHECK(contacts.up);
		CHECK(body.box == PixelBox{24, 30, 10, 10});
	}

	SECTION("it does not slip into a wall")
	{
		const std::vector<Solid> walled{{{30, 20, 40, 10}, false}, {{10, 25, 10, 20}, false}};
		const Scene sceneWalled{nullptr, walled, nullptr};
		MoveOptions options;
		options.cornerSlip = 8;
		Body body = start;
		MoveY(body, -1.0F, sceneWalled, options);
		CHECK(body.box.x == 20); // 4 pixels left clears the block and just touches the wall
		CHECK_FALSE(Blocked(body.box, sceneWalled));
	}
}

TEST_CASE("cornerSlip does not hop over a thin wall", "[collision][mover]")
{
	// The ceiling corner is 4 pixels to the left, but a 2 pixel pillar stands in the way at x 20..22.
	const std::vector<Solid> solids{{{30, 20, 40, 10}, false}, {{21, 30, 2, 10}, false}};
	const Scene scene{nullptr, solids, nullptr};
	MoveOptions options;
	options.cornerSlip = 8;
	options.cornerSlipFirst = -1;
	Body body{{24, 30, 10, 10}};
	const Contacts contacts = MoveY(body, -3.0F, scene, options);
	// Left is closed by the pillar (landing at x 20 would hop over it) and right is too far, so it stays stuck.
	CHECK(contacts.up);
	CHECK(body.box.x == 24);
}
