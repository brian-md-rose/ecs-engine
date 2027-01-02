// Lua: Save (world state flags and values), Loc (localization), Tween and Scene.
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/log.hpp"
#include "data/localization.hpp"
#include "entityref.hpp"
#include "save/worldstate.hpp"
#include "scripting/scriptmanager.hpp"
#include "sequence/easing.hpp"
#include "sequence/sequencer.hpp"
#include "sequence/tweens.hpp"

namespace engine::scripting
{
	namespace
	{
		using detail::EntityRef;

		std::optional<sequence::Ease> EaseByName(const std::string& name)
		{
			using sequence::Ease;
			static const std::array<std::pair<const char*, Ease>, 10> table{{
			    {"Linear", Ease::Linear},     {"InQuad", Ease::InQuad},       {"OutQuad", Ease::OutQuad},
			    {"InOutQuad", Ease::InOutQuad}, {"InCubic", Ease::InCubic},   {"OutCubic", Ease::OutCubic},
			    {"InOutCubic", Ease::InOutCubic}, {"OutBack", Ease::OutBack}, {"OutBounce", Ease::OutBounce},
			    {"Smooth", Ease::Smooth}}};
			for (const auto& [text, ease] : table)
				if (name == text) return ease;
			return std::nullopt;
		}

		// A whole number from Lua, or nothing for NaN, infinity or a value too large for 64 bits.
		std::optional<std::int64_t> WholeNumber(double value)
		{
			if (!std::isfinite(value) || std::fabs(value) > 9.0e15) return std::nullopt;
			return static_cast<std::int64_t>(std::llround(value));
		}
	} // namespace

	void ScriptManager::TickTweens(double dt)
	{
		for (auto& added : newTweens) tweens.push_back(std::move(added));
		newTweens.clear();
		// By index: a callback that starts a tween adds to newTweens, never to this list.
		ticking = true;
		for (std::size_t i = 0; i < tweens.size() && !stopTweens; ++i) (void)tweens[i]->Update(dt);
		ticking = false;
		if (stopTweens)
		{
			// Tween.StopAll was called from a callback: drop the running ones now that none is updating. Tweens
			// started after the call wait in newTweens and are kept.
			stopTweens = false;
			tweens.clear();
			return;
		}
		std::erase_if(tweens, [](const std::unique_ptr<sequence::Sequencer>& tween) { return tween->Empty(); });
	}

	void ScriptManager::BindGameApi()
	{
		sol::state& lua = state.Lua();

		// Save: the world's save::WorldState resource (flags, and values on entities of a map, by StableId).
		sol::table saveApi = lua.create_table();
		auto worldState = [this]() { return world->resources.TryGet<save::WorldState>(); };
		saveApi.set_function("Flag", [worldState](const std::string& key, sol::optional<double> fallback)
		{
			auto* saved = worldState();
			const auto fallbackValue = WholeNumber(fallback.value_or(0.0));
			const std::int64_t base = fallbackValue.value_or(0);
			return static_cast<double>(saved != nullptr ? saved->Flag(key, base) : base);
		});
		saveApi.set_function("HasFlag", [worldState](const std::string& key)
		{
			auto* saved = worldState();
			return saved != nullptr && saved->HasFlag(key);
		});
		saveApi.set_function("SetFlag", [worldState](const std::string& key, sol::optional<double> value)
		{
			auto* saved = worldState();
			const auto whole = WholeNumber(value.value_or(1.0));
			if (saved == nullptr || !whole) return false;
			saved->SetFlag(key, *whole);
			return true;
		});
		// Value(map, id) -> number or nil. Values and removals are keyed by the map's name and an entity's StableId.
		saveApi.set_function("Value", [worldState](const std::string& map, double id, const std::string& key,
		                                         sol::this_state view) -> sol::object
		{
			auto* saved = worldState();
			const auto stable = WholeNumber(id);
			if (saved == nullptr || !stable) return sol::make_object(view, sol::lua_nil);
			const auto found = saved->Value(map, *stable, key);
			if (!found) return sol::make_object(view, sol::lua_nil);
			return sol::make_object(view, static_cast<double>(*found));
		});
		saveApi.set_function("SetValue", [worldState](const std::string& map, double id, const std::string& key,
		                                            double value)
		{
			auto* saved = worldState();
			const auto stable = WholeNumber(id);
			const auto whole = WholeNumber(value);
			if (saved == nullptr || !stable || !whole) return false;
			saved->SetValue(map, *stable, key, *whole);
			return true;
		});
		saveApi.set_function("IsRemoved", [worldState](const std::string& map, double id)
		{
			auto* saved = worldState();
			const auto stable = WholeNumber(id);
			return saved != nullptr && stable && saved->IsRemoved(map, *stable);
		});
		saveApi.set_function("MarkRemoved", [worldState](const std::string& map, double id)
		{
			auto* saved = worldState();
			const auto stable = WholeNumber(id);
			if (saved == nullptr || !stable) return false;
			saved->MarkRemoved(map, *stable);
			return true;
		});
		lua["Save"] = std::move(saveApi);

		// Loc: the world's data::Localization resource. With none, Get returns the key itself.
		sol::table loc = lua.create_table();
		auto localization = [this]() { return world->resources.TryGet<data::Localization>(); };
		loc.set_function("Get", [localization](const std::string& key)
		{
			const auto* table = localization();
			return table != nullptr ? std::string(table->Text(key)) : key;
		});
		loc.set_function("Has", [localization](const std::string& key)
		{
			const auto* table = localization();
			return table != nullptr && table->Has(key);
		});
		// Format(key, a, b, ...) replaces {0}, {1}, ... ; up to 4 arguments, each a string or a number.
		loc.set_function("Format", [localization](const std::string& key, sol::variadic_args args)
		{
			const auto* table = localization();
			if (table == nullptr) return key;
			std::vector<std::string> text;
			for (const sol::stack_proxy argument : args)
			{
				if (text.size() == 4) break;
				if (argument.get_type() == sol::type::string) text.push_back(argument.as<std::string>());
				else if (argument.get_type() == sol::type::number)
				{
					const double number = argument.as<double>();
					std::array<char, 40> buffer{};
					const int written = std::snprintf(buffer.data(), buffer.size(), "%.15g", number);
					text.emplace_back(buffer.data(), written > 0 ? static_cast<std::size_t>(written) : 0U);
				}
				else text.emplace_back();
			}
			switch (text.size())
			{
			case 0: return table->Format(key, {});
			case 1: return table->Format(key, {text[0]});
			case 2: return table->Format(key, {text[0], text[1]});
			case 3: return table->Format(key, {text[0], text[1], text[2]});
			default: return table->Format(key, {text[0], text[1], text[2], text[3]});
			}
		});
		loc.set_function("Language", [localization]()
		{
			const auto* table = localization();
			return table != nullptr ? table->Language() : std::string();
		});
		loc.set_function("SetLanguage", [localization](const std::string& id)
		{
			auto* table = localization();
			return table != nullptr && table->SetLanguage(id);
		});
		loc.set_function("Languages", [localization](sol::this_state view)
		{
			sol::table result = sol::state_view(view).create_table();
			if (const auto* table = localization())
			{
				int index = 1;
				for (const std::string& id : table->Languages()) result[index++] = id;
			}
			return result;
		});
		lua["Loc"] = std::move(loc);

		// Tween: each call runs on its own, side by side with the others, and moves on every fixed update. An
		// entity destroyed meanwhile ends its tween. Ease is a name: Linear, InQuad, OutQuad, InOutQuad, InCubic,
		// OutCubic, InOutCubic, OutBack, OutBounce or Smooth.
		sol::table tween = lua.create_table();
		auto start = [this](auto&& build, const sol::optional<std::string>& easeName, double seconds) -> bool
		{
			// Up to a day: more is a mistake, and a larger value would not fit a float.
			if (closing || !std::isfinite(seconds) || seconds < 0 || seconds > 86400.0) return false;
			sequence::Ease ease = sequence::Ease::Linear;
			if (easeName)
			{
				const auto found = EaseByName(*easeName);
				if (!found)
				{
					core::LogError("[LUA ERROR] Tween: unknown ease \"" + *easeName + "\"");
					return false;
				}
				ease = *found;
			}
			auto sequencer = std::make_unique<sequence::Sequencer>();
			build(*sequencer, ease);
			newTweens.push_back(std::move(sequencer));
			return true;
		};
		tween.set_function("Position", [this, start](const EntityRef& entity, float x, float y, double seconds,
		                                             const sol::optional<std::string>& ease)
		{
			if (!entity.HasTransform() || !std::isfinite(x + y)) return false;
			return start(
			    [&](sequence::Sequencer& sequencer, sequence::Ease e)
			    {
				    sequence::TweenPosition(sequencer, world->registry, entity.entity, {x, y},
				                            static_cast<float>(seconds), e);
			    },
			    ease, seconds);
		});
		tween.set_function("Rotation", [this, start](const EntityRef& entity, float degrees, double seconds,
		                                             const sol::optional<std::string>& ease)
		{
			if (!entity.HasTransform() || !std::isfinite(degrees)) return false;
			return start(
			    [&](sequence::Sequencer& sequencer, sequence::Ease e)
			    {
				    sequence::TweenRotation(sequencer, world->registry, entity.entity, degrees,
				                            static_cast<float>(seconds), e);
			    },
			    ease, seconds);
		});
		tween.set_function("Scale", [this, start](const EntityRef& entity, float x, float y, double seconds,
		                                          const sol::optional<std::string>& ease)
		{
			if (!entity.HasTransform() || !std::isfinite(x + y)) return false;
			return start(
			    [&](sequence::Sequencer& sequencer, sequence::Ease e)
			    {
				    sequence::TweenScale(sequencer, world->registry, entity.entity, {x, y},
				                         static_cast<float>(seconds), e);
			    },
			    ease, seconds);
		});
		// Value(from, to, seconds, ease, fn): calls fn(value) every update, the last time with `to`. An error in fn is
		// logged and ends the calls.
		tween.set_function("Value", [start](double from, double to, double seconds,
		                                          const sol::optional<std::string>& ease, sol::protected_function callback)
		{
			if (!callback.valid() || !std::isfinite(from + to)) return false;
			auto failed = std::make_shared<bool>(false);
			return start(
			    [&](sequence::Sequencer& sequencer, sequence::Ease e)
			    {
				    sequencer.Tween(static_cast<float>(from), static_cast<float>(to), static_cast<float>(seconds), e,
				                    [callback, failed](float value)
				                    {
					                    if (*failed) return;
					                    const sol::protected_function_result result = callback(value);
					                    if (!result.valid())
					                    {
						                    const sol::error error = result;
						                    core::LogError(std::string("[LUA ERROR] Tween.Value: ") + error.what());
						                    *failed = true;
					                    }
				                    });
			    },
			    ease, seconds);
		});
		tween.set_function("StopAll", [this]
		{
			newTweens.clear();
			// From a tween's own callback a Sequencer is updating, so the running ones are dropped after the pass.
			if (ticking) stopTweens = true;
			else tweens.clear();
		});
		lua["Tween"] = std::move(tween);

		// Scene.Load(name): asks the game to change scene once this pass of scripts is over (see SetSceneLoader). The
		// last request of a pass wins.
		sol::table scene = lua.create_table();
		scene.set_function("Load", [this](const std::string& name)
		{
			if (closing || name.empty()) return false;
			if (!sceneLoader)
			{
				core::LogError("[LUA ERROR] Scene.Load: the game has not set a scene loader (SetSceneLoader)");
				return false;
			}
			pendingScene = name;
			return true;
		});
		lua["Scene"] = std::move(scene);
	}
} // namespace engine::scripting
