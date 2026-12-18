#include "save/worldstate.hpp"

#include <charconv>

#include "ecs/hierarchy.hpp"
#include "ecs/stableid.hpp"
#include "maps/maps.hpp"

namespace engine::save
{
	namespace
	{
		void DestroyAll(ecs::Registry& registry, const ecs::Entity entity)
		{
			for (const ecs::Entity child : ecs::DescendantsOf(registry, entity))
				if (registry.IsAlive(child)) registry.Destroy(child);
			if (registry.IsAlive(entity)) registry.Destroy(entity);
		}

		[[nodiscard]] bool ReadInt(const core::JsonValue& value, std::int64_t& out)
		{
			const auto number = value.AsInt();
			if (!number) return false;
			out = *number;
			return true;
		}

		[[nodiscard]] bool ParseId(std::string_view text, std::int64_t& out)
		{
			const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
			return error == std::errc{} && end == text.data() + text.size();
		}
	} // namespace

	void WorldState::SetFlag(std::string_view key, std::int64_t value)
	{
		flags[std::string(key)] = value;
	}

	std::int64_t WorldState::Flag(std::string_view key, std::int64_t fallback) const
	{
		const auto it = flags.find(std::string(key));
		return it == flags.end() ? fallback : it->second;
	}

	bool WorldState::HasFlag(std::string_view key) const
	{
		return flags.contains(std::string(key));
	}

	bool WorldState::Remove(ecs::Registry& registry, const ecs::Entity entity)
	{
		if (!registry.IsAlive(entity)) return false;
		const maps::MapOwner* owner = registry.TryGetComponent<maps::MapOwner>(entity);
		const ecs::StableId* id = registry.TryGetComponent<ecs::StableId>(entity);
		if (owner == nullptr || id == nullptr || id->value <= 0) return false;
		MarkRemoved(owner->map, id->value);
		DestroyAll(registry, entity);
		return true;
	}

	void WorldState::MarkRemoved(std::string_view map, std::int64_t id)
	{
		if (id > 0) removed[std::string(map)].insert(id);
	}

	bool WorldState::IsRemoved(std::string_view map, std::int64_t id) const
	{
		const auto it = removed.find(std::string(map));
		return it != removed.end() && it->second.contains(id);
	}

	std::size_t WorldState::ApplyRemovals(ecs::Registry& registry, std::string_view map) const
	{
		const auto it = removed.find(std::string(map));
		if (it == removed.end()) return 0;
		std::vector<ecs::Entity> doomed;
		registry.Each<maps::MapOwner, ecs::StableId>(
		    [&](ecs::Entity entity, const maps::MapOwner& owner, const ecs::StableId& id)
		{
			if (owner.map == map && it->second.contains(id.value)) doomed.push_back(entity);
		});
		std::size_t count = 0;
		for (const ecs::Entity entity : doomed)
		{
			if (!registry.IsAlive(entity)) continue;
			DestroyAll(registry, entity);
			++count;
		}
		return count;
	}

	void WorldState::SetValue(std::string_view map, std::int64_t id, std::string_view key, std::int64_t value)
	{
		if (id > 0) values[std::string(map)][id][std::string(key)] = value;
	}

	std::optional<std::int64_t> WorldState::Value(std::string_view map, std::int64_t id, std::string_view key) const
	{
		const auto mapIt = values.find(std::string(map));
		if (mapIt == values.end()) return std::nullopt;
		const auto idIt = mapIt->second.find(id);
		if (idIt == mapIt->second.end()) return std::nullopt;
		const auto keyIt = idIt->second.find(std::string(key));
		if (keyIt == idIt->second.end()) return std::nullopt;
		return keyIt->second;
	}

	void WorldState::ForgetMap(std::string_view map)
	{
		removed.erase(std::string(map));
		values.erase(std::string(map));
	}

	void WorldState::Clear() noexcept
	{
		flags.clear();
		removed.clear();
		values.clear();
	}

	core::JsonValue WorldState::ToJson() const
	{
		core::JsonValue out = core::JsonValue::Object();
		if (!flags.empty())
		{
			core::JsonValue object = core::JsonValue::Object();
			for (const auto& [key, value] : flags)
				object.Set(key, value);
			out.Set("flags", std::move(object));
		}
		if (!removed.empty())
		{
			core::JsonValue object = core::JsonValue::Object();
			for (const auto& [map, ids] : removed)
			{
				core::JsonValue list = core::JsonValue::Array();
				for (const std::int64_t id : ids)
					list.Append(id);
				object.Set(map, std::move(list));
			}
			out.Set("removed", std::move(object));
		}
		if (!values.empty())
		{
			core::JsonValue object = core::JsonValue::Object();
			for (const auto& [map, entities] : values)
			{
				core::JsonValue perMap = core::JsonValue::Object();
				for (const auto& [id, keys] : entities)
				{
					core::JsonValue perEntity = core::JsonValue::Object();
					for (const auto& [key, value] : keys)
						perEntity.Set(key, value);
					perMap.Set(std::to_string(id), std::move(perEntity));
				}
				object.Set(map, std::move(perMap));
			}
			out.Set("values", std::move(object));
		}
		return out;
	}

	bool WorldState::FromJson(const core::JsonValue& json, std::string& error)
	{
		if (!json.IsObject())
		{
			error = "world state is not an object";
			return false;
		}
		WorldState loaded;
		if (const core::JsonValue* section = json.Find("flags"))
		{
			if (!section->IsObject())
			{
				error = "world state: flags is not an object";
				return false;
			}
			for (const auto& [key, value] : *section->AsObject())
			{
				std::int64_t number = 0;
				if (!ReadInt(value, number))
				{
					error = "world state: flag '" + key + "' is not an integer";
					return false;
				}
				loaded.flags[key] = number;
			}
		}
		if (const core::JsonValue* section = json.Find("removed"))
		{
			if (!section->IsObject())
			{
				error = "world state: removed is not an object";
				return false;
			}
			for (const auto& [map, list] : *section->AsObject())
			{
				if (!list.IsArray())
				{
					error = "world state: removed '" + map + "' is not a list";
					return false;
				}
				for (const core::JsonValue& item : *list.AsArray())
				{
					std::int64_t id = 0;
					if (!ReadInt(item, id) || id <= 0)
					{
						error = "world state: removed '" + map + "' holds something that is not an id";
						return false;
					}
					loaded.removed[map].insert(id);
				}
			}
		}
		if (const core::JsonValue* section = json.Find("values"))
		{
			if (!section->IsObject())
			{
				error = "world state: values is not an object";
				return false;
			}
			for (const auto& [map, entities] : *section->AsObject())
			{
				if (!entities.IsObject())
				{
					error = "world state: values '" + map + "' is not an object";
					return false;
				}
				for (const auto& [idText, keys] : *entities.AsObject())
				{
					std::int64_t id = 0;
					if (!ParseId(idText, id) || id <= 0 || !keys.IsObject())
					{
						error = "world state: values '";
						error += map;
						error += "' has a bad entry '";
						error += idText;
						error += "'";
						return false;
					}
					for (const auto& [key, value] : *keys.AsObject())
					{
						std::int64_t number = 0;
						if (!ReadInt(value, number))
						{
							error = "world state: value '" + key + "' is not an integer";
							return false;
						}
						loaded.values[map][id][key] = number;
					}
				}
			}
		}
		*this = std::move(loaded);
		return true;
	}
} // namespace engine::save
