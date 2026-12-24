#pragma once
namespace engine::ecs
{
	struct World;
	struct FrameContext;

	// Adds the step to Lighting::time of the world's graphics::Lighting resource (if there is one), so light flicker
	// moves; register it in the fixed-update phase:
	//   scheduler.Add(ecs::Phase::Update, ecs::LightingSystem);
	// A game that keeps its settings in the Renderer2D's own Lighting() adds the step itself instead. To share a
	// resource with the Renderer2D and with scripts, call renderer2d.UseLighting(resources.Emplace<graphics::Lighting>()).
	void LightingSystem(World& world, const FrameContext& context);
} // namespace engine::ecs
