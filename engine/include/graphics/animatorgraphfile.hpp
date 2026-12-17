#pragma once

// Provisional (see docs/api-stability.md): new after v0.21.
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/json.hpp"
#include "graphics/animator.hpp"

// Animator graphs as JSON data, so a game defines them in a file instead of code. Pure apart from
// LoadAnimatorGraph (which reads through the AssetSource): no SDL.
//
//     {
//       "entry": "idle",
//       "states": [
//         { "name": "idle",
//           "clip": { "sprite": "hero_idle", "secondsPerFrame": 0.15 },
//           "transitions": [ { "to": "run", "when": [ { "parameter": "speed", "op": "greater", "value": 0.5 } ] } ] },
//         { "name": "run",  "clip": { "firstFrame": { "x": 0, "y": 32, "width": 16, "height": 16 }, "frames": 6 },
//           "transitions": [ { "to": "idle", "when": [ { "parameter": "speed", "op": "less", "value": 0.5 } ] } ] },
//         { "name": "hurt", "clip": { "sprite": "hero_hurt", "loop": false },
//           "transitions": [ { "to": "idle", "exitTime": 0.4 } ] }
//       ],
//       "anyState": [ { "to": "hurt", "when": [ { "parameter": "hit", "op": "trigger" } ], "toSelf": true } ]
//     }
//
//  - A clip is a sprite by name ("sprite", looked up through the ClipResolver, which gives the sprite's frames) or
//    spelled out ("firstFrame" and "frames"). "secondsPerFrame" (default 0.125) and "loop" (default true) go with
//    either.
//  - A transition's "to" is a state name. "when" lists conditions that must all hold (none: always). "exitTime"
//    (seconds) waits until the state has been shown that long. "toSelf" is for "anyState" transitions only.
//  - A condition's "op" is greater, less, equal, notEqual (these take "value"), true, false or trigger.
//  - "entry" is a state name (default: the first state).
//  - A key the format doesn't know is an error, so a typo doesn't silently do nothing.
namespace engine::graphics
{
	// Gives the clip of a named sprite (SpriteLibrary::ClipOf fits), or nothing if there is no such sprite.
	using ClipResolver = std::function<std::optional<Clip>(std::string_view sprite, float secondsPerFrame, bool loop)>;

	struct AnimatorGraphResult
	{
		std::shared_ptr<const AnimatorGraph> graph{}; // null if there were errors
		std::vector<std::string> errors{};            // one per problem, each saying where, e.g. "states[1].clip: ..."
	};

	// Builds a graph from parsed JSON. Reports every problem it finds, not just the first. A "sprite" clip needs
	// a resolver; without one it is an error.
	[[nodiscard]] AnimatorGraphResult ParseAnimatorGraph(const core::JsonValue& json,
	                                                     const ClipResolver& resolver = {});

	// Reads file through the AssetSource and parses it. Errors carry the file name.
	[[nodiscard]] AnimatorGraphResult LoadAnimatorGraph(const std::filesystem::path& file,
	                                                    const ClipResolver& resolver = {});
} // namespace engine::graphics
