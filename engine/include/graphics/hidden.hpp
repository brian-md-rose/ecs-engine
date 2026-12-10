#pragma once

namespace engine::graphics
{
	// Component (a tag): this entity is not drawn. Children inherit it: an entity whose ecs::Parent, or any
	// ancestor, has Hidden is not drawn either, so one tag on a group hides everything in it. Update systems still
	// run; only the picture changes, except that UI hitboxes under it stop taking the pointer.
	// The editor's Hierarchy toggles it (the H button), and a game can use it too.
	struct Hidden
	{
	};
} // namespace engine::graphics
