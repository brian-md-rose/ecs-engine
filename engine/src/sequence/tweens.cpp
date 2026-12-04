#include "sequence/tweens.hpp"

#include <memory>

#include "ecs/registry.hpp"

namespace engine::sequence
{
	Sequencer& TweenPosition(Sequencer& sequencer, ecs::Registry& registry, ecs::Entity entity, graphics::Position to,
	                         float seconds, Ease ease)
	{
		const auto start = std::make_shared<graphics::Position>(to);
		sequencer.Call([&registry, entity, start]
		{
			if (const graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(entity))
				*start = transform->position;
		});
		return sequencer.Tween(0.0f, 1.0f, seconds, Ease::Linear, [&registry, entity, start, to, ease](float progress)
		{
			graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(entity);
			if (transform == nullptr) return;
			transform->position = {EaseBetween(start->x, to.x, progress, ease),
			                       EaseBetween(start->y, to.y, progress, ease)};
		});
	}

	Sequencer& TweenRotation(Sequencer& sequencer, ecs::Registry& registry, ecs::Entity entity, float degrees,
	                         float seconds, Ease ease)
	{
		const auto start = std::make_shared<float>(degrees);
		sequencer.Call([&registry, entity, start]
		{
			if (const graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(entity))
				*start = transform->rotation;
		});
		return sequencer.Tween(0.0f, 1.0f, seconds, Ease::Linear,
		                       [&registry, entity, start, degrees, ease](float progress)
		{
			graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(entity);
			if (transform != nullptr) transform->rotation = EaseBetween(*start, degrees, progress, ease);
		});
	}

	Sequencer& TweenScale(Sequencer& sequencer, ecs::Registry& registry, ecs::Entity entity, graphics::Scale to,
	                      float seconds, Ease ease)
	{
		const auto start = std::make_shared<graphics::Scale>(to);
		sequencer.Call([&registry, entity, start]
		{
			if (const graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(entity))
				*start = transform->scale;
		});
		return sequencer.Tween(0.0f, 1.0f, seconds, Ease::Linear, [&registry, entity, start, to, ease](float progress)
		{
			graphics::Transform* transform = registry.TryGetComponent<graphics::Transform>(entity);
			if (transform == nullptr) return;
			transform->scale = {EaseBetween(start->x, to.x, progress, ease),
			                    EaseBetween(start->y, to.y, progress, ease)};
		});
	}
} // namespace engine::sequence
