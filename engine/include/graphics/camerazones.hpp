#pragma once
#include <cstddef>
#include <optional>
#include <vector>

#include "graphics/camerafollow.hpp"
#include "graphics/transform.hpp"

// Camera zones and room transitions, in the Cinemachine-confiner style: the world is split into rectangles
// ("rooms"), the camera stays inside the room the target is in, and when the target walks into another room the
// camera's limits glide (or cut) to the new room. Pure (no SDL); it only produces the CameraBounds to hand to
// FollowCamera, so it works with the follow, dead zone and shake already there.
//
//     CameraZones zones;                                  // keep one beside the Camera
//     zones.Add({{0, 0}, {640, 360}});                    // a room
//     zones.Add({{640, 0}, {640, 360}});
//     zones.Update(target, dt);                           // each fixed update
//     FollowCamera(camera, followState, target, zones.Bounds(), options, dt);
//
// During a slide the camera moves because its limits move, so with smoothing 0 the camera slides at the
// transition's pace. Games that freeze input during a room change check InTransition().
namespace engine::graphics
{
	// A room: the world rectangle the view may not leave while the target is inside it, in world pixels.
	struct CameraZone
	{
		Position topLeft{};
		Position size{};
		// Seconds the limits take to glide here from the previous room. 0 cuts at once. Negative: use
		// CameraZones::defaultTransition.
		float transition = -1.0f;
	};

	// What Update and Snap report when the target ends up in a different room: where it came from (nullopt for the
	// first room found) and the room it is in now. Use it to load the next room, switch music, update the map.
	struct RoomChange
	{
		std::optional<std::size_t> from;
		std::size_t to = 0;
	};

	class CameraZones
	{
		std::vector<CameraZone> zones;
		std::optional<std::size_t> currentZone;
		CameraBounds from{}; // limits at the start of the running transition
		CameraBounds to{};   // limits of the current zone
		float elapsed = 0.0f;
		float duration = 0.0f; // 0 when no transition is running

	public:
		// Seconds for a glide between rooms when a zone does not say.
		float defaultTransition = 0.5f;

		// Adds a zone and returns its index, or nullopt (and adds nothing) for a zone with no area.
		std::optional<std::size_t> Add(const CameraZone& zone);
		void Clear() noexcept;

		[[nodiscard]] std::size_t Count() const noexcept { return zones.size(); }
		[[nodiscard]] const CameraZone& At(std::size_t index) const { return zones.at(index); }

		// The zone holding `point` (edges count as inside). Where zones overlap, the smallest one wins, so a
		// small zone can sit inside a big one. nullopt when none holds it.
		[[nodiscard]] std::optional<std::size_t> Find(Position point) const noexcept;

		// Picks the zone for `target` and advances any transition by `seconds`. A target on an edge shared
		// with the current room stays in it (no flicker along a border) unless a smaller zone holds it. The target
		// leaving every zone keeps the current one (the camera never loses its room). The first zone found starts with
		// no glide. Returns a RoomChange on the update that moves to another room (once per change, not while it
		// glides), else nullopt.
		std::optional<RoomChange> Update(Position target, double seconds) noexcept;

		// Jumps to the zone holding `target` with no transition (map load, teleport). Outside every zone, the current
		// room stays. Returns a RoomChange if that changed the room.
		std::optional<RoomChange> Snap(Position target) noexcept;

		[[nodiscard]] std::optional<std::size_t> Current() const noexcept { return currentZone; }
		[[nodiscard]] bool InTransition() const noexcept { return duration > 0.0f && elapsed < duration; }
		// 0 at the start of a transition, 1 when done (1 with none running).
		[[nodiscard]] float Progress() const noexcept;

		// The limits to give FollowCamera: the current zone's, blended from the previous room's while a transition
		// runs (eased). nullopt until a zone has been found, so the camera is unlimited.
		[[nodiscard]] std::optional<CameraBounds> Bounds() const noexcept;
	};
} // namespace engine::graphics
