#include "pickups.hpp"

#include <string_view>
#include <utility>

#include "core/log.hpp"
#include "core/text.hpp"
#include "ecs/typeregistry.hpp"

namespace game
{
	void AddPickupTables(engine::data::DataTables& tables)
	{
		engine::data::Schema<Effect> effects;
		effects.Field("description", &Effect::description, {.required = true})
		    .Field("seconds", &Effect::seconds, {.min = 0, .max = 60});
		tables.Add("effects", std::move(effects));
		engine::data::Schema<Pickup> pickups;
		pickups.Field("name", &Pickup::name, {.required = true})
		    .Field("points", &Pickup::points, {.min = 0, .max = 10000})
		    .Field("effect", &Pickup::effect, {.refTable = "effects"});
		tables.Add("pickups", std::move(pickups));
	}

	std::optional<PickupPoints> LoadPickupPoints(const std::filesystem::path& folder)
	{
		engine::data::DataTables tables;
		AddPickupTables(tables);
		engine::ecs::Issues issues;
		const bool loaded = tables.Load(folder, issues);
		const std::string source = engine::core::PathText(folder);
		for (const engine::ecs::Issue& issue : issues.warnings)
		{
			engine::core::LogWarning(source + ": " + issue.path + ": " + issue.message);
		}
		for (const engine::ecs::Issue& issue : issues.errors)
		{
			engine::core::LogError(source + ": " + issue.path + ": " + issue.message);
		}
		if (!loaded) return std::nullopt;

		const engine::data::Table<Pickup>& rows = *tables.Find<Pickup>("pickups");
		PickupPoints points;
		bool found = true;
		for (const auto& [id, value] : {std::pair<std::string_view, int*>{"pellet", &points.pellet},
		                                std::pair<std::string_view, int*>{"power_pellet", &points.powerPellet},
		                                std::pair<std::string_view, int*>{"fruit", &points.fruit}})
		{
			if (const Pickup* row = rows.Find(id); row != nullptr)
			{
				*value = row->points;
				continue;
			}
			engine::core::LogError(engine::core::PathText(folder / "pickups.json") + ": no \"" + std::string(id) +
			                       "\" row");
			found = false;
		}
		if (!found) return std::nullopt;
		return points;
	}
} // namespace game
