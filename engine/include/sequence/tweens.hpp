#pragma once

#include "ecs/entity.hpp"
#include "graphics/transform.hpp"
#include "sequence/sequencer.hpp"

namespace engine::ecs
{
	class Registry;
}

namespace engine::sequence
{
	// Steps that move an entity's Transform. Each starts from wherever the entity is when the step begins (not
	// when it is queued), and does nothing if the entity has been destroyed or has no Transform by then, so a
	// cutscene survives the entity it moves going away. The registry is kept by reference and must outlive the
	// sequencer (a sequencer in the same World's resources does).
	//
	//     sequence::TweenPosition(sequencer, world.registry, door, {120, 64}, 0.5f, sequence::Ease::OutQuad);
	Sequencer& TweenPosition(Sequencer& sequencer, ecs::Registry& registry, ecs::Entity entity, graphics::Position to,
	                         float seconds, Ease ease = Ease::Linear);

	// Rotation is in degrees, as Transform::rotation.
	Sequencer& TweenRotation(Sequencer& sequencer, ecs::Registry& registry, ecs::Entity entity, float degrees,
	                         float seconds, Ease ease = Ease::Linear);

	Sequencer& TweenScale(Sequencer& sequencer, ecs::Registry& registry, ecs::Entity entity, graphics::Scale to,
	                      float seconds, Ease ease = Ease::Linear);
} // namespace engine::sequence
