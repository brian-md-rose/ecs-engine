#pragma once

// Private to the editor: helpers shared by the editorgame*.cpp files that make up EditorGame.
#include <cstddef>
#include <string>

#include "ecs/enginecomponents.hpp"
#include "ecs/scene.hpp"
#include "ecs/typeregistry.hpp"
#include "graphics/camera.hpp"
#include "graphics/renderer.hpp"
#include "graphics/renderer2d.hpp"

namespace engine::editor::detail
{
	constexpr double kPlayStep = 1.0 / 60.0; // what one Step advances the game by
	constexpr int kFramesBetweenDirtyChecks = 20;
	constexpr int kFramesBetweenOverrideChecks = 10;
	constexpr float kRotateSnap = 15.0F; // degrees; what Snap rounds a rotate drag to
	constexpr float kScaleSnap = 0.25F;  // what Snap rounds a scale drag to
	constexpr std::size_t kMaxHistory = 100;

	// The world's scene settings, made (empty) if it has none yet.
	inline ecs::SceneSettings& SettingsOf(ecs::World& world)
	{
		if (ecs::SceneSettings* settings = world.resources.TryGet<ecs::SceneSettings>()) return *settings;
		return world.resources.Emplace<ecs::SceneSettings>();
	}

	inline ecs::TypeRegistry& EnsureTypes(ecs::World& world)
	{
		if (ecs::TypeRegistry* types = world.resources.TryGet<ecs::TypeRegistry>()) return *types;
		auto& types = world.resources.Emplace<ecs::TypeRegistry>();
		ecs::RegisterEngineComponents(types);
		return types;
	}

	inline std::string WithJsonExtension(std::string name)
	{
		if (name.size() < 5 || name.substr(name.size() - 5) != ".json") name += ".json";
		return name;
	}

	// A bare file name: no folders, so a scene can only be written inside the scene folder.
	inline bool IsPlainName(const std::string& name)
	{
		return !name.empty() && name.find_first_of("/\\:") == std::string::npos && name != "." && name != ".." &&
		       name.find("..") == std::string::npos;
	}

	inline std::string FirstProblem(const ecs::Issues& issues)
	{
		if (issues.errors.empty()) return "unknown problem";
		const ecs::Issue& issue = issues.errors.front();
		return issue.path.empty() ? issue.message : issue.path + ": " + issue.message;
	}
	inline graphics::Camera CameraOf(ecs::World& world)
	{
		if (const auto* renderer2D = world.resources.TryGet<graphics::Renderer2D>()) return renderer2D->camera;
		return {};
	}

	// Makes the picture a view shows when the game's logical screen changes size.
	inline void FitTarget(graphics::Renderer& renderer, const graphics::Camera& camera, graphics::TextureId& target, int& width,
	               int& height, SDL_Texture*& handle)
	{
		if (camera.logicalWidth <= 0 || camera.logicalHeight <= 0 ||
		    (camera.logicalWidth == width && camera.logicalHeight == height))
		return;
		renderer.DestroyTexture(target);
		target = renderer.CreateRenderTarget(camera.logicalWidth, camera.logicalHeight);
		width = camera.logicalWidth;
		height = camera.logicalHeight;
		handle = renderer.GetTextureHandle(target);
	}
} // namespace engine::editor::detail
