#include "graphics/animatorgraphfile.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <map>

#include "core/text.hpp"

namespace engine::graphics
{
	namespace
	{
		struct Parser
		{
			const ClipResolver& resolver;
			std::vector<std::string> errors{};

			explicit Parser(const ClipResolver& clipResolver) : resolver(clipResolver) {}

			void Error(const std::string& where, const std::string& message)
			{
				errors.push_back(where + ": " + message);
			}

			// An object whose keys are all in allowed; null (with an error) if it isn't one.
			const core::JsonObject* Object(const core::JsonValue& value, const std::string& where,
			                               std::initializer_list<std::string_view> allowed)
			{
				const core::JsonObject* object = value.AsObject();
				if (object == nullptr)
				{
					Error(where, "expected an object");
					return nullptr;
				}
				for (const auto& member : *object)
				{
					bool known = false;
					for (const std::string_view key : allowed)
						known = known || key == member.first;
					if (!known) Error(where, "unknown key \"" + member.first + "\"");
				}
				return object;
			}

			bool Number(const core::JsonValue* value, const std::string& where, double& out)
			{
				if (value == nullptr) return true; // missing keeps the default
				const std::optional<double> number = value->AsDouble();
				if (!number || !std::isfinite(*number))
				{
					Error(where, "expected a number");
					return false;
				}
				out = *number;
				return true;
			}

			bool Whole(const core::JsonValue* value, const std::string& where, int& out)
			{
				if (value == nullptr) return true;
				const std::optional<std::int64_t> number = value->AsInt();
				if (!number || *number < -1000000 || *number > 1000000)
				{
					Error(where, "expected a whole number");
					return false;
				}
				out = static_cast<int>(*number);
				return true;
			}

			Clip ParseClip(const core::JsonValue& json, const std::string& where)
			{
				Clip clip;
				if (Object(json, where, {"sprite", "firstFrame", "frames", "secondsPerFrame", "loop"}) == nullptr)
					return clip;

				double seconds = static_cast<double>(clip.secondsPerFrame);
				if (Number(json.Find("secondsPerFrame"), where + ".secondsPerFrame", seconds) && seconds <= 0.0)
					Error(where + ".secondsPerFrame", "must be more than 0");
				clip.secondsPerFrame = static_cast<float>(seconds);
				if (const core::JsonValue* loop = json.Find("loop"))
				{
					if (const std::optional<bool> value = loop->AsBool())
						clip.loop = *value;
					else
						Error(where + ".loop", "expected true or false");
				}

				const core::JsonValue* sprite = json.Find("sprite");
				const core::JsonValue* firstFrame = json.Find("firstFrame");
				if ((sprite != nullptr) == (firstFrame != nullptr))
				{
					Error(where, "give either \"sprite\" or \"firstFrame\"");
					return clip;
				}
				if (sprite != nullptr)
				{
					const std::optional<std::string_view> name = sprite->AsString();
					if (!name)
						Error(where + ".sprite", "expected a sprite name");
					else if (!resolver)
						Error(where + ".sprite", "no sprite library to look \"" + std::string(*name) + "\" up in");
					else if (const std::optional<Clip> found = resolver(*name, clip.secondsPerFrame, clip.loop))
						clip = *found;
					else
						Error(where + ".sprite", "no sprite called \"" + std::string(*name) + "\"");
					if (json.Find("frames") != nullptr)
						Error(where + ".frames", "belongs with \"firstFrame\", not \"sprite\"");
					return clip;
				}

				const std::string frameWhere = where + ".firstFrame";
				if (Object(*firstFrame, frameWhere, {"x", "y", "width", "height"}) != nullptr)
				{
					Whole(firstFrame->Find("x"), frameWhere + ".x", clip.firstFrame.x);
					Whole(firstFrame->Find("y"), frameWhere + ".y", clip.firstFrame.y);
					Whole(firstFrame->Find("width"), frameWhere + ".width", clip.firstFrame.width);
					Whole(firstFrame->Find("height"), frameWhere + ".height", clip.firstFrame.height);
					if (clip.firstFrame.width <= 0 || clip.firstFrame.height <= 0)
						Error(frameWhere, "width and height must be more than 0");
				}
				if (Whole(json.Find("frames"), where + ".frames", clip.frames) && clip.frames < 1)
					Error(where + ".frames", "must be at least 1");
				return clip;
			}

			static std::optional<AnimatorOp> OpNamed(std::string_view name)
			{
				static constexpr std::array<std::pair<std::string_view, AnimatorOp>, 7> kOps = {{
				    {"greater", AnimatorOp::Greater},
				    {"less", AnimatorOp::Less},
				    {"equal", AnimatorOp::Equal},
				    {"notEqual", AnimatorOp::NotEqual},
				    {"true", AnimatorOp::IsTrue},
				    {"false", AnimatorOp::IsFalse},
				    {"trigger", AnimatorOp::Trigger},
				}};
				for (const auto& [text, op] : kOps)
					if (text == name) return op;
				return std::nullopt;
			}

			AnimatorCondition ParseCondition(const core::JsonValue& json, const std::string& where)
			{
				AnimatorCondition condition;
				if (Object(json, where, {"parameter", "op", "value"}) == nullptr) return condition;

				const core::JsonValue* parameter = json.Find("parameter");
				const std::optional<std::string_view> name =
				    parameter != nullptr ? parameter->AsString() : std::nullopt;
				if (!name || name->empty())
					Error(where + ".parameter", "expected a parameter name");
				else
					condition.parameter = std::string(*name);

				const core::JsonValue* op = json.Find("op");
				const std::optional<std::string_view> opName = op != nullptr ? op->AsString() : std::nullopt;
				const std::optional<AnimatorOp> parsed = opName ? OpNamed(*opName) : std::nullopt;
				if (!parsed)
					Error(where + ".op", "expected greater, less, equal, notEqual, true, false or trigger");
				else
					condition.op = *parsed;

				double value = 0.0;
				Number(json.Find("value"), where + ".value", value);
				condition.value = static_cast<float>(value);
				return condition;
			}

			AnimatorTransition ParseTransition(const core::JsonValue& json, const std::string& where,
			                                   const std::map<std::string, std::size_t, std::less<>>& states, bool any)
			{
				AnimatorTransition transition;
				const core::JsonObject* object = any ? Object(json, where, {"to", "when", "exitTime", "toSelf"})
				                                     : Object(json, where, {"to", "when", "exitTime"});
				if (object == nullptr) return transition;

				const core::JsonValue* to = json.Find("to");
				const std::optional<std::string_view> target = to != nullptr ? to->AsString() : std::nullopt;
				if (!target)
					Error(where + ".to", "expected a state name");
				else if (const auto found = states.find(*target); found == states.end())
					Error(where + ".to", "no state called \"" + std::string(*target) + "\"");
				else
					transition.to = found->second;

				if (const core::JsonValue* when = json.Find("when"))
				{
					if (const core::JsonArray* list = when->AsArray())
					{
						for (std::size_t i = 0; i < list->size(); ++i)
							transition.conditions.push_back(
							    ParseCondition((*list)[i], where + ".when[" + std::to_string(i) + "]"));
					}
					else
						Error(where + ".when", "expected an array of conditions");
				}
				if (const core::JsonValue* exit = json.Find("exitTime"))
				{
					double seconds = 0.0;
					if (Number(exit, where + ".exitTime", seconds))
					{
						if (seconds < 0.0) Error(where + ".exitTime", "must not be negative");
						transition.hasExitTime = true;
						transition.exitTime = static_cast<float>(seconds);
					}
				}
				if (const core::JsonValue* toSelf = json.Find("toSelf"))
				{
					if (const std::optional<bool> value = toSelf->AsBool())
						transition.toSelf = *value;
					else
						Error(where + ".toSelf", "expected true or false");
				}
				if (transition.toSelf)
				{
					const bool hasTrigger = std::ranges::any_of(transition.conditions, [](const AnimatorCondition& c)
					{
						return c.op == AnimatorOp::Trigger;
					});
					if (!hasTrigger)
						Error(where + ".toSelf", "needs a \"trigger\" condition: any other condition stays true and "
						                         "would restart the state every update");
				}
				return transition;
			}

			void ParseTransitions(const core::JsonValue* list, const std::string& where,
			                      const std::map<std::string, std::size_t, std::less<>>& states, bool any,
			                      std::vector<AnimatorTransition>& out)
			{
				if (list == nullptr) return;
				const core::JsonArray* array = list->AsArray();
				if (array == nullptr)
				{
					Error(where, "expected an array of transitions");
					return;
				}
				for (std::size_t i = 0; i < array->size(); ++i)
					out.push_back(ParseTransition((*array)[i], where + "[" + std::to_string(i) + "]", states, any));
			}
		};
	} // namespace

	AnimatorGraphResult ParseAnimatorGraph(const core::JsonValue& json, const ClipResolver& resolver)
	{
		Parser parser(resolver);
		auto graph = std::make_shared<AnimatorGraph>();

		if (parser.Object(json, "graph", {"entry", "states", "anyState"}) != nullptr)
		{
			const core::JsonValue* states = json.Find("states");
			const core::JsonArray* list = states != nullptr ? states->AsArray() : nullptr;
			if (list == nullptr || list->empty())
				parser.Error("states", "expected a non-empty array of states");
			else
			{
				// Names first, so a transition can point at a state defined later.
				std::map<std::string, std::size_t, std::less<>> byName;
				for (std::size_t i = 0; i < list->size(); ++i)
				{
					const std::string where = "states[" + std::to_string(i) + "]";
					const core::JsonValue* name = (*list)[i].Find("name");
					const std::optional<std::string_view> text = name != nullptr ? name->AsString() : std::nullopt;
					if (!text || text->empty())
						parser.Error(where + ".name", "expected a state name");
					else if (!byName.emplace(std::string(*text), i).second)
						parser.Error(where + ".name", "state \"" + std::string(*text) + "\" is defined twice");
				}
				for (std::size_t i = 0; i < list->size(); ++i)
				{
					const std::string where = "states[" + std::to_string(i) + "]";
					AnimatorState state;
					if (parser.Object((*list)[i], where, {"name", "clip", "transitions"}) != nullptr)
					{
						if (const core::JsonValue* name = (*list)[i].Find("name"); name != nullptr && name->IsString())
							state.name = std::string(*name->AsString());
						if (const core::JsonValue* clip = (*list)[i].Find("clip"))
							state.clip = parser.ParseClip(*clip, where + ".clip");
						else
							parser.Error(where + ".clip", "missing");
						parser.ParseTransitions((*list)[i].Find("transitions"), where + ".transitions", byName, false,
						                        state.transitions);
					}
					graph->states.push_back(std::move(state));
				}
				parser.ParseTransitions(json.Find("anyState"), "anyState", byName, true, graph->anyState);

				if (const core::JsonValue* entry = json.Find("entry"))
				{
					const std::optional<std::string_view> name = entry->AsString();
					const auto found = name ? byName.find(*name) : byName.end();
					if (found == byName.end())
						parser.Error("entry", "expected the name of a state");
					else
						graph->entry = found->second;
				}
			}
		}

		AnimatorGraphResult result;
		result.errors = std::move(parser.errors);
		if (result.errors.empty()) result.graph = std::move(graph);
		return result;
	}

	AnimatorGraphResult LoadAnimatorGraph(const std::filesystem::path& file, const ClipResolver& resolver)
	{
		const core::JsonResult loaded = core::LoadAssetJson(file);
		if (!loaded.value) return {.graph = {}, .errors = {core::FormatError(file.generic_string(), loaded.error)}};
		AnimatorGraphResult result = ParseAnimatorGraph(*loaded.value, resolver);
		for (std::string& error : result.errors)
			error.insert(0, file.generic_string() + ": ");
		return result;
	}
} // namespace engine::graphics
