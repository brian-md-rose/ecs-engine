#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <optional>
#include <string_view>

#include "enemytuning.hpp"
#include "targeting.hpp"
#include "tilemap.hpp"

namespace
{
	using game::Personality;
	using game::TileMap;
	using game::TilePosition;

	[[nodiscard]] TileMap Parse(std::string_view text)
	{
		game::TileMapResult result = game::ParseTileMap(text);
		REQUIRE(result.map.has_value());
		return *result.map;
	}

	[[nodiscard]] TilePosition At(std::size_t column, std::size_t row)
	{
		return {.column = column, .row = row};
	}
} // namespace

TEST_CASE("Spawns get the four personalities in turn", "[game][targeting]")
{
	CHECK(game::PersonalityForSpawn(0) == Personality::Grit);
	CHECK(game::PersonalityForSpawn(1) == Personality::Snare);
	CHECK(game::PersonalityForSpawn(2) == Personality::Clasp);
	CHECK(game::PersonalityForSpawn(3) == Personality::Wisp);
	CHECK(game::PersonalityForSpawn(4) == Personality::Grit);
}

TEST_CASE("The four personalities differ in name, look, corner and release time", "[game][targeting]")
{
	for (std::size_t a = 0; a < game::kPersonalityCount; ++a)
	{
		for (std::size_t b = a + 1; b < game::kPersonalityCount; ++b)
		{
			CAPTURE(a, b);
			const game::PersonalityTuning& first = game::kPersonalities[a];
			const game::PersonalityTuning& second = game::kPersonalities[b];
			CHECK(first.name != second.name);
			CHECK(first.corner != second.corner);
			CHECK(first.releaseSeconds < second.releaseSeconds);
			CHECK(first.sprite != second.sprite);
		}
	}
}

TEST_CASE("The house is found from its door, inside towards the enemy spawns", "[game][targeting]")
{
	const std::optional<game::House> below = game::FindHouse(Parse("#######\n"
	                                                               "#..P..#\n"
	                                                               "###-###\n"
	                                                               "#.E.E.#\n"
	                                                               "#######\n"));
	REQUIRE(below.has_value());
	CHECK(below->exit == At(3, 1));
	CHECK(below->home == At(3, 3));

	// The example from docs/maze-format.md: the house is above its door.
	const std::optional<game::House> above = game::FindHouse(Parse("#############\n"
	                                                               "#o....#....o#\n"
	                                                               "#.##.###.##.#\n"
	                                                               "#....#E#....#\n"
	                                                               "T.##.#-#.##.T\n"
	                                                               "#.....P.....#\n"
	                                                               "#o#.#####.#o#\n"
	                                                               "#...........#\n"
	                                                               "#############\n"));
	REQUIRE(above.has_value());
	CHECK(above->exit == At(6, 5));
	CHECK(above->home == At(6, 3));

	CHECK_FALSE(game::FindHouse(Parse("#####\n"
	                                  "#P.E#\n"
	                                  "#####\n"))
	                .has_value());
}
