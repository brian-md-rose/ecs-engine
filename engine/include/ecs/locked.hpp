#pragma once

namespace engine::ecs
{
	// Component (a tag): the editor will not pick or move this entity (or anything under it) in the Viewport, so a
	// layer such as the ground cannot be dragged by accident. It stays selectable in the Hierarchy. A game ignores it.
	struct Locked
	{
	};
} // namespace engine::ecs
