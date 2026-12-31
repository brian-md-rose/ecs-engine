#pragma once
#include <filesystem>
#include <optional>
#include <string>

#include "data/table.hpp"
#include "scoring.hpp"

// The data tables in assets/data (docs/data-tables.md): effects.json and pickups.json. The game reads what the
// pellet, power pellet and fruit are worth from pickups.json; the editor's Data tables panel edits both with these
// schemas.
namespace game
{
	struct Effect
	{
		std::string description;
		int seconds = 0;
	};

	struct Pickup
	{
		std::string name;
		int points = 0;
		std::string effect; // a row of effects, or empty
	};

	// Adds the "effects" and "pickups" tables, with their schemas, to tables.
	void AddPickupTables(engine::data::DataTables& tables);

	// Resource: points read from pickups.json. The default is what the tests run with.
	struct PickupPoints
	{
		int pellet = kPelletPoints;
		int powerPellet = kPowerPelletPoints;
		int fruit = kFruitPoints;
	};

	// Loads the tables from folder (assets/data) and returns the points they give, or nothing after logging every
	// mistake, including a missing "pellet", "power_pellet" or "fruit" row.
	[[nodiscard]] std::optional<PickupPoints> LoadPickupPoints(const std::filesystem::path& folder);
} // namespace game
