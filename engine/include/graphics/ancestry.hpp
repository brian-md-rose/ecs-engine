#pragma once

#include "ecs/entity.hpp"
#include "graphics/image.hpp"

namespace engine::ecs
{
	class Registry;
}

namespace engine::graphics
{
	// Render-order plumbing (Internal, docs/api-stability.md). The old names in engine::graphics forward for one release.
	namespace detail
	{
		// What an entity inherits from itself and its ancestors (through ecs::Parent): ScreenSpace if any
		// of them has it, Hidden if any of them has it, and every ClipRect among them, intersected.
		struct Ancestry
		{
			bool screenSpace = false;
			bool hidden = false; // Hidden on the entity or any ancestor: it is not drawn
			bool clipped = false;
			PixelRect clip{}; // meaningful when clipped; zero-sized if the clips don't overlap
		};

		// Walks from entity up its parents. It stops after a few hundred steps so a loop in the hierarchy
		// can't hang the frame.
		[[nodiscard]] Ancestry ResolveAncestry(ecs::Registry& registry, ecs::Entity entity);

		// The part of a and b that both cover; empty (zero size) if they don't meet.
		[[nodiscard]] PixelRect Intersect(const PixelRect& a, const PixelRect& b);
	} // namespace detail
	using Ancestry [[deprecated("moved to engine::graphics::detail (Internal); removed in the next minor release")]] = detail::Ancestry;
	[[deprecated("moved to engine::graphics::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline detail::Ancestry ResolveAncestry(ecs::Registry& registry, ecs::Entity entity)
	{
		return detail::ResolveAncestry(registry, entity);
	}
	[[deprecated("moved to engine::graphics::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline PixelRect Intersect(const PixelRect& a, const PixelRect& b)
	{
		return detail::Intersect(a, b);
	}
} // namespace engine::graphics
