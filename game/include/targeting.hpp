#pragma once
#include <cstddef>
#include <optional>

#include "enemytuning.hpp"
#include "tilemap.hpp"

// The enemies' personalities and their house. Where each enemy aims and which way it turns is decided in Lua
// (assets/scripts/ai.lua, luarules.hpp).
namespace game
{
	// Component: which of the four enemies this is (enemytuning.hpp).
	struct EnemyPersonality
	{
		Personality kind = Personality::Grit;
	};

	// The personality of the enemy at the given spawn, counting spawns in reading order from 0.
	[[nodiscard]] constexpr Personality PersonalityForSpawn(std::size_t spawnIndex) noexcept
	{
		return static_cast<Personality>(spawnIndex % kPersonalityCount);
	}

	// The enemy house's way in and out, found from its door.
	struct House
	{
		TilePosition exit; // just outside the door: leaving enemies are out once they get here
		TilePosition home; // just inside the door: returning enemies are home once they get here
	};

	// The house of the first door in reading order. Its inside is the side of the door nearer
	// the enemy spawns, and its outside the opposite side. Nothing if the maze has no door, or
	// the door doesn't have open floor on two opposite sides.
	[[nodiscard]] std::optional<House> FindHouse(const TileMap& map);
} // namespace game
