#include "scenes.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "core/assetsource.hpp"
#include "core/json.hpp"
#include "core/log.hpp"
#include "core/text.hpp"
#include "ecs/scene.hpp"
#include "hud.hpp"
#include "mazescene.hpp"
#include "menuui.hpp"
#include "screens.hpp"
#include "uidemo.hpp"

namespace game
{
	const engine::core::JsonValue* GameScenes::Find(std::string_view name) const noexcept
	{
		const auto found = files.find(name);
		return found == files.end() ? nullptr : &found->second;
	}

	std::optional<SceneFiles> LoadSceneFolder(const std::filesystem::path& folder)
	{
		std::string listError;
		const std::optional<std::vector<std::filesystem::path>> files = engine::core::Assets().ListFiles(folder, listError);
		if (!files)
		{
			engine::core::LogError(engine::core::PathText(folder) + ": can't read the scenes folder: " + listError);
			return std::nullopt;
		}

		SceneFiles scenes;
		for (const std::filesystem::path& path : *files)
		{
			if (path.extension() != ".json") continue;
			engine::core::JsonResult scene = engine::core::LoadAssetJson(path);
			if (!scene.value)
			{
				engine::core::LogError(engine::core::FormatError(engine::core::PathText(path), scene.error));
				return std::nullopt;
			}
			scenes.emplace(path.stem().string(), std::move(*scene.value));
		}
		return scenes;
	}

	void RegisterGameComponents(engine::ecs::TypeRegistry& types)
	{
		RegisterUiDemoComponents(types);
		RegisterMazeComponents(types);
		types.Register<MenuButton>("MenuButton")
		    .EnumField("menu", &MenuButton::menu,
		               {{"Title", MenuId::Title},
		                {"Options", MenuId::Options},
		                {"Pause", MenuId::Pause},
		                {"Help", MenuId::Help}})
		    .Field("item", &MenuButton::item);
		types.RegisterTag<HelpList>("HelpList");
		types.RegisterTag<HudLabel>("HudLabel");
		types.Register<HudText>("HudText")
		    .EnumField("field", &HudText::field,
		               {{"Score", HudField::Score},
		                {"HighScore", HudField::HighScore},
		                {"Level", HudField::Level},
		                {"Lives", HudField::Lives},
		                {"Message", HudField::Message}})
		    .Field("anchorX", &HudText::anchorX)
		    .EnumField("align", &HudText::align,
		               {{"Left", engine::graphics::Align::Left},
		                {"Centre", engine::graphics::Align::Centre},
		                {"Right", engine::graphics::Align::Right}});
		types.Register<ScreenText>("ScreenText")
		    .EnumField("kind", &ScreenText::kind,
		               {{"TitleItem", TextKind::TitleItem},
		                {"PauseItem", TextKind::PauseItem},
		                {"HelpBack", TextKind::HelpBack},
		                {"OptionItem", TextKind::OptionItem},
		                {"NameSlot", TextKind::NameSlot},
		                {"HighScoreLabel", TextKind::HighScoreLabel},
		                {"HighScoreValue", TextKind::HighScoreValue},
		                {"ScoreLine", TextKind::ScoreLine},
		                {"LevelLine", TextKind::LevelLine}})
		    .Field("label", &ScreenText::label)
		    .Field("item", &ScreenText::item);
	}

	std::vector<engine::ecs::Entity> SpawnScene(engine::ecs::World& world, std::string_view name)
	{
		const std::string source = "scene " + std::string(name);
		const engine::core::JsonValue* json = world.resources.Get<GameScenes>().Find(name);
		if (json == nullptr)
		{
			engine::core::LogError(source + ": no such scene file (assets/scenes/" + std::string(name) + ".json)");
			return {};
		}

		const engine::ecs::SceneLoadResult loaded =
		    engine::ecs::LoadScene(world.registry, world.resources.Get<engine::ecs::TypeRegistry>(), *json);
		for (const engine::ecs::Issue& issue : loaded.issues.errors)
		{
			engine::core::LogError(source + ": " + issue.path + ": " + issue.message);
		}
		for (const engine::ecs::Issue& issue : loaded.issues.warnings)
		{
			engine::core::LogWarning(source + ": " + issue.path + ": " + issue.message);
		}
		if (!loaded.Ok()) return {};

		// A scene that says how it is drawn sets the camera and background; one that does not leaves them as they are.
		engine::ecs::Issues settingsIssues;
		const engine::ecs::SceneSettings settings = engine::ecs::ReadSceneSettings(*json, settingsIssues);
		for (const engine::ecs::Issue& issue : settingsIssues.warnings)
			engine::core::LogWarning(source + ": " + issue.path + ": " + issue.message);
		if (!settings.Empty())
		{
			if (auto* current = world.resources.TryGet<engine::ecs::SceneSettings>())
				*current = settings;
			else
				world.resources.Emplace<engine::ecs::SceneSettings>(settings);
		}

		ResolveClipNames(world.registry, world.resources.Get<SpriteClips>());
		return loaded.entities;
	}
} // namespace game

namespace game
{
	void ScopeOpenSceneToTitle(engine::ecs::World& world)
	{
		for (const engine::ecs::Entity entity : world.registry.AllEntities())
		{
			if (world.registry.HasComponent<engine::ecs::DespawnOnExit<Screen>>(entity) ||
			    world.registry.HasComponent<engine::ecs::DespawnOnEnter<Screen>>(entity))
				continue;
			world.registry.Add<engine::ecs::DespawnOnExit<Screen>>(entity,
			                                                       engine::ecs::DespawnOnExit<Screen>{Screen::Title});
		}
	}
} // namespace game
