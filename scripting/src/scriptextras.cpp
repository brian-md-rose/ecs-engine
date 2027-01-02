// Lua's Input (pads and mouse), Random, and World queries (overlap and raycast). Split from scriptmanager.cpp, which
// holds the lifecycle, the entity handle and the queue of structural changes.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "collision/colliders.hpp"
#include "collision/shapes.hpp"
#include "core/log.hpp"
#include "entityref.hpp"
#include "graphics/transform.hpp"
#include "input/input.hpp"
#include "input/keyboard.hpp"
#include "input/names.hpp"
#include "scripting/scriptmanager.hpp"

namespace engine::scripting
{
	namespace
	{
		using detail::EntityRef;

		std::optional<input::MouseButton> FindMouseButton(std::string_view name)
		{
			if (name == "Left") return input::MouseButton::Left;
			if (name == "Right") return input::MouseButton::Right;
			if (name == "Middle") return input::MouseButton::Middle;
			return std::nullopt;
		}

		const char* DeviceName(input::Device device)
		{
			switch (device)
			{
			case input::Device::Keyboard:
				return "Keyboard";
			case input::Device::Mouse:
				return "Mouse";
			case input::Device::Pad:
				return "Pad";
			}
			return "Keyboard";
		}

		// The sticks of the connected pads added together and kept within the unit circle, as Input does for the right.
		template <typename Get> std::tuple<float, float> SumSticks(const input::Input& input, Get get)
		{
			float x = 0;
			float y = 0;
			for (const input::Gamepad& pad : input.pads)
			{
				if (!pad.connected) continue;
				const input::Stick stick = get(pad);
				x += stick.x;
				y += stick.y;
			}
			const float length = std::sqrt(x * x + y * y);
			if (length > 1.0f)
			{
				x /= length;
				y /= length;
			}
			return {x, y};
		}
	} // namespace

	void ScriptManager::BindInputApi()
	{
		sol::table keys = state.Lua()["Input"];
		keys.set_function("WasReleased", [this](std::string_view name)
		{
			const std::optional<input::Key> key = input::FindKey(name);
			return currentInput != nullptr && key && currentInput->keyboard.WasReleased(*key);
		});
		// Pads: a button name is a PadButton ("South", "Start", "L1", "DUp", ...), a direction "Up", "Down", "Left" or
		// "Right". Every connected pad counts, as with Input::PadDown.
		keys.set_function("PadDown", [this](std::string_view name)
		{
			const auto button = input::FindPadButton(name);
			return currentInput != nullptr && button && currentInput->PadDown(*button);
		});
		keys.set_function("PadPressed", [this](std::string_view name)
		{
			const auto button = input::FindPadButton(name);
			return currentInput != nullptr && button && currentInput->PadPressed(*button);
		});
		keys.set_function("PadReleased", [this](std::string_view name)
		{
			const auto button = input::FindPadButton(name);
			return currentInput != nullptr && button && currentInput->PadReleased(*button);
		});
		keys.set_function("PadDirectionHeld", [this](std::string_view name)
		{
			const auto direction = input::FindPadDirection(name);
			return currentInput != nullptr && direction && currentInput->PadDirectionHeld(*direction);
		});
		keys.set_function("PadPushed", [this](std::string_view name)
		{
			const auto direction = input::FindPadDirection(name);
			return currentInput != nullptr && direction && currentInput->PadPushed(*direction);
		});
		keys.set_function("PadConnected", [this]
		{
			if (currentInput == nullptr) return false;
			return std::ranges::any_of(currentInput->pads, [](const input::Gamepad& pad)
			{
				return pad.connected;
			});
		});
		keys.set_function("LeftStick", [this]() -> std::tuple<float, float>
		{
			if (currentInput == nullptr) return {0.0f, 0.0f};
			return SumSticks(*currentInput, [](const input::Gamepad& pad)
			{
				return pad.Left();
			});
		});
		keys.set_function("RightStick", [this]() -> std::tuple<float, float>
		{
			if (currentInput == nullptr) return {0.0f, 0.0f};
			const input::Stick stick = currentInput->PadRightStick();
			return {stick.x, stick.y};
		});
		keys.set_function("RawRightStick", [this]() -> std::tuple<float, float>
		{
			if (currentInput == nullptr) return {0.0f, 0.0f};
			const input::Stick stick = currentInput->PadRawRightStick();
			return {stick.x, stick.y};
		});
		keys.set_function("LeftTrigger", [this]
		{
			float value = 0;
			if (currentInput != nullptr)
				for (const input::Gamepad& pad : currentInput->pads)
					if (pad.connected) value = std::max(value, pad.LeftTrigger());
			return value;
		});
		keys.set_function("RightTrigger", [this]
		{
			float value = 0;
			if (currentInput != nullptr)
				for (const input::Gamepad& pad : currentInput->pads)
					if (pad.connected) value = std::max(value, pad.RightTrigger());
			return value;
		});
		// Mouse: positions are screen (logical) pixels; world positions need the camera, which the game owns.
		keys.set_function("MousePosition", [this]() -> std::tuple<float, float>
		{
			if (currentInput == nullptr) return {0.0f, 0.0f};
			return {currentInput->mouse.position.x, currentInput->mouse.position.y};
		});
		keys.set_function("MouseInside", [this]
		{
			return currentInput != nullptr && currentInput->mouse.inside;
		});
		keys.set_function("MouseDown", [this](std::string_view name)
		{
			const auto button = FindMouseButton(name);
			return currentInput != nullptr && button && currentInput->mouse.IsDown(*button);
		});
		keys.set_function("MousePressed", [this](std::string_view name)
		{
			const auto button = FindMouseButton(name);
			return currentInput != nullptr && button && currentInput->mouse.WasPressed(*button);
		});
		keys.set_function("MouseReleased", [this](std::string_view name)
		{
			const auto button = FindMouseButton(name);
			return currentInput != nullptr && button && currentInput->mouse.WasReleased(*button);
		});
		keys.set_function("MouseWheel", [this]
		{
			return currentInput != nullptr ? currentInput->mouse.wheel : 0.0f;
		});
		keys.set_function("LastDevice", [this]
		{
			return std::string(currentInput != nullptr ? DeviceName(currentInput->lastUsed) : "Keyboard");
		});
		keys.set_function("Typed", [this]
		{
			return currentInput != nullptr ? currentInput->typed : std::string();
		});
	}

	void ScriptManager::BindRandomApi()
	{
		sol::state& lua = state.Lua();
		sol::table random = lua.create_table();
		random.set_function("Seed", [this](double seed)
		{
			if (!std::isfinite(seed) || seed < 0 || seed >= 1.8e19) return false;
			SeedRandom(static_cast<std::uint64_t>(seed));
			return true;
		});
		random.set_function("Unit", [this]
		{
			return rng.Unit();
		});
		// A whole number from a to b, both included (a and b may be given in either order).
		random.set_function("Range", [this](double a, double b) -> sol::optional<int>
		{
			constexpr double kLimit = 2.0e9;
			if (!std::isfinite(a) || !std::isfinite(b) || std::abs(a) > kLimit || std::abs(b) > kLimit)
				return sol::nullopt;
			const int low = static_cast<int>(std::floor(std::min(a, b)));
			const int high = static_cast<int>(std::floor(std::max(a, b)));
			return rng.Range(low, high);
		});
		random.set_function("Chance", [this](double probability)
		{
			return rng.Chance(static_cast<float>(probability));
		});
		// A random element of a list (nil for an empty one).
		random.set_function("Choice", [this](const sol::table& list) -> sol::object
		{
			const std::size_t count = list.size();
			if (count == 0) return sol::object(sol::lua_nil);
			return list.get<sol::object>(static_cast<std::size_t>(rng.Range(1, static_cast<int>(count))));
		});
		// Puts a list in a random order, in place.
		random.set_function("Shuffle", [this](sol::table list)
		{
			const auto count = static_cast<int>(list.size());
			for (int i = count; i > 1; --i)
			{
				const int j = rng.Range(1, i);
				const sol::object first = list.get<sol::object>(i);
				const sol::object second = list.get<sol::object>(j);
				list[i] = second;
				list[j] = first;
			}
		});
		// An index (from 1) into a list of weights, in proportion to them; nil for an empty list.
		random.set_function("Weighted", [this](const sol::table& weights) -> sol::optional<std::size_t>
		{
			std::vector<float> values;
			for (std::size_t i = 1; i <= weights.size(); ++i)
			{
				const sol::object value = weights.get<sol::object>(i);
				const double number = value.get_type() == sol::type::number ? value.as<double>() : 0.0;
				values.push_back(std::isfinite(number) ? static_cast<float>(std::clamp(number, -3.0e38, 3.0e38)) : 0.0f);
			}
			if (values.empty()) return sol::nullopt;
			return rng.PickWeighted(values) + 1;
		});
		lua["Random"] = std::move(random);
	}

	void ScriptManager::BindQueryApi(sol::table& worldApi)
	{
		// A snapshot per query: queries are for the occasional "what is here", not for every entity every update.
		auto collect = [this]
		{
			queryColliders.Collect(world->registry);
			queryColliders.SortByEntity();
		};
		auto maskOf = [](const sol::optional<double>& mask)
		{
			if (!mask || !(*mask >= 0) || *mask >= 4294967296.0) return collision::kAllLayers;
			return static_cast<collision::LayerMask>(*mask);
		};
		auto listOf = [this](sol::this_state view, const std::vector<ecs::Entity>& entities)
		{
			sol::table result = sol::state_view(view).create_table();
			for (const ecs::Entity entity : entities)
				result.add(EntityRef{world, entity, &closing});
			return result;
		};
		auto overlapping = [this, collect](const collision::Shape& shape, collision::LayerMask mask)
		{
			collect();
			collision::QueryStats stats;
			std::vector<ecs::Entity> found;
			queryColliders.ForEachOverlapWith(shape, mask, stats, [&](ecs::Entity entity)
			{
				found.push_back(entity);
			});
			return found;
		};
		// The layer bit for layer n (0 to 31), to build the optional mask: World.Layer(0) | World.Layer(3).
		worldApi.set_function("Layer", [](double index)
		{
			if (!(index >= 0) || index > 31) return 0.0;
			return static_cast<double>(collision::Layer(static_cast<unsigned>(index)));
		});
		// Colliders overlapping a box (top-left x, y and size), a circle (centre and radius) or a point. The optional
		// last argument is a layer mask (default: every layer). Returns a list of entities in entity order.
		worldApi.set_function("OverlapBox", [overlapping, maskOf, listOf](sol::this_state view, float x, float y, float w,
		                                                                   float h, sol::optional<double> mask)
		{
			if (!std::isfinite(x + y + w + h) || w < 0 || h < 0) return listOf(view, {});
			return listOf(view, overlapping(collision::Shape::OfBox({x, y, w, h}), maskOf(mask)));
		});
		worldApi.set_function("OverlapCircle", [overlapping, maskOf, listOf](sol::this_state view, float x, float y,
		                                                                      float radius, sol::optional<double> mask)
		{
			if (!std::isfinite(x + y + radius) || radius < 0) return listOf(view, {});
			return listOf(view, overlapping(collision::Shape::OfCircle({x, y, radius}), maskOf(mask)));
		});
		worldApi.set_function("OverlapPoint", [overlapping, maskOf, listOf](sol::this_state view, float x, float y,
		                                                                     sol::optional<double> mask)
		{
			if (!std::isfinite(x + y)) return listOf(view, {});
			constexpr float kSize = 0.001f; // touching edges never count, so a point is a very small box
			return listOf(view, overlapping(collision::Shape::OfBox({x, y, kSize, kSize}), maskOf(mask)));
		});
		// The first collider along a ray: entity, distance, hit x, hit y; nil if none within maxDistance. Colliders are
		// tested as boxes (a circle by its bounding box). A ray that starts inside a collider hits it at distance 0.
		worldApi.set_function(
		    "Raycast",
		    [this, collect, maskOf](float x, float y, float dx, float dy, float maxDistance,
		                            sol::optional<double> mask, sol::optional<EntityRef> ignore) -> std::tuple<sol::object, sol::object, sol::object, sol::object>
		    {
			    const sol::object none = sol::make_object(state.Lua(), sol::lua_nil);
			    std::tuple<sol::object, sol::object, sol::object, sol::object> nothing{none, none, none, none};
			    const float length = std::sqrt(dx * dx + dy * dy);
			    if (!std::isfinite(x + y + dx + dy + maxDistance) || !(length > 0) || !(maxDistance > 0)) return nothing;
			    const float ux = dx / length;
			    const float uy = dy / length;
			    const collision::LayerMask layers = maskOf(mask);
			    collect();
			    constexpr float kSize = 0.001f;
			    const collision::Box ray{x - kSize / 2, y - kSize / 2, kSize, kSize};
			    float best = std::numeric_limits<float>::max();
			    ecs::Entity bestEntity = ecs::Entity::Null;
			    for (const collision::Item& item : queryColliders.Items())
			    {
				    if ((item.layer & layers) == 0) continue;
				    if (ignore && queryColliders.EntityOf(item) == ignore->entity) continue;
				    const collision::Box target = collision::BoundsOf(item.shape);
				    const collision::SweepHit hit = collision::Sweep(ray, ux * maxDistance, uy * maxDistance, target);
				    if (hit.hit && hit.time * maxDistance < best)
				    {
					    best = hit.time * maxDistance;
					    bestEntity = queryColliders.EntityOf(item);
				    }
			    }
			    if (!world->registry.IsAlive(bestEntity)) return nothing;
			    const sol::state_view view(state.Lua().lua_state());
			    return {sol::make_object(view, EntityRef{world, bestEntity, &closing}), sol::make_object(view, best),
			            sol::make_object(view, x + ux * best), sol::make_object(view, y + uy * best)};
		    });
	}
} // namespace engine::scripting
