#include "graphics/camerazones.hpp"

namespace engine::graphics
{
	namespace
	{
		[[nodiscard]] CameraBounds BoundsOf(const CameraZone& z) noexcept
		{
			return {z.topLeft, z.size};
		}

		[[nodiscard]] bool Holds(const CameraZone& z, Position p) noexcept
		{
			return p.x >= z.topLeft.x && p.x <= z.topLeft.x + z.size.x && p.y >= z.topLeft.y &&
			       p.y <= z.topLeft.y + z.size.y;
		}

		[[nodiscard]] float Lerp(float a, float b, float t) noexcept
		{
			return a + (b - a) * t;
		}
	} // namespace

	std::optional<std::size_t> CameraZones::Add(const CameraZone& zone)
	{
		if (!(zone.size.x > 0.0f) || !(zone.size.y > 0.0f)) return std::nullopt;
		zones.push_back(zone);
		return zones.size() - 1;
	}

	void CameraZones::Clear() noexcept
	{
		zones.clear();
		currentZone.reset();
		elapsed = duration = 0.0f;
	}

	std::optional<std::size_t> CameraZones::Find(Position point) const noexcept
	{
		std::optional<std::size_t> best;
		float bestArea = 0.0f;
		for (std::size_t i = 0; i < zones.size(); ++i)
		{
			const CameraZone& z = zones[i];
			if (!Holds(z, point)) continue;
			const float area = z.size.x * z.size.y;
			if (!best || area < bestArea)
			{
				best = i;
				bestArea = area;
			}
		}
		return best;
	}

	std::optional<RoomChange> CameraZones::Snap(Position target) noexcept
	{
		elapsed = duration = 0.0f;
		// A point outside every zone keeps the current room (or none, at the start).
		const auto found = Find(target);
		if (!found) return std::nullopt;
		const std::optional<std::size_t> previous = currentZone;
		currentZone = found;
		to = BoundsOf(zones[*found]);
		if (previous == found) return std::nullopt;
		return RoomChange{previous, *found};
	}

	std::optional<RoomChange> CameraZones::Update(Position target, double seconds) noexcept
	{
		if (!currentZone) return Snap(target);
		std::optional<RoomChange> change;
		auto found = Find(target);
		// On an edge shared with the current room (equal area), stay put rather than flip back and forth.
		if (found && *found != *currentZone && Holds(zones[*currentZone], target) &&
		    zones[*found].size.x * zones[*found].size.y >= zones[*currentZone].size.x * zones[*currentZone].size.y)
			found = currentZone;
		if (found && *found != *currentZone)
		{
			const CameraBounds now = *Bounds();
			const CameraZone& zone = zones[*found];
			change = RoomChange{currentZone, *found};
			currentZone = found;
			from = now; // a change mid-glide starts from where the limits are now
			to = BoundsOf(zone);
			elapsed = 0.0f;
			duration = zone.transition >= 0.0f ? zone.transition : defaultTransition;
			if (duration < 0.0f) duration = 0.0f;
		}
		if (duration > 0.0f && seconds > 0.0)
		{
			elapsed += static_cast<float>(seconds);
			if (elapsed >= duration) elapsed = duration = 0.0f;
		}
		return change;
	}

	float CameraZones::Progress() const noexcept
	{
		return duration > 0.0f ? elapsed / duration : 1.0f;
	}

	std::optional<CameraBounds> CameraZones::Bounds() const noexcept
	{
		if (!currentZone) return std::nullopt;
		if (duration <= 0.0f) return to;
		const float t = Progress();
		const float e = t * t * (3.0f - 2.0f * t); // smoothstep
		return CameraBounds{{Lerp(from.topLeft.x, to.topLeft.x, e), Lerp(from.topLeft.y, to.topLeft.y, e)},
		                    {Lerp(from.size.x, to.size.x, e), Lerp(from.size.y, to.size.y, e)}};
	}
} // namespace engine::graphics
