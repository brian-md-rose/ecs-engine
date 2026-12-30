#include "editor/editorgame.hpp"
#include "editorgame_internal.hpp"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <numbers>
#include <optional>
#include <system_error>
#include <utility>

#include "core/files.hpp"
#include "core/json.hpp"
#include "core/log.hpp"
#include "ecs/enginecomponents.hpp"
#include "ecs/scene.hpp"
#include "ecs/stableid.hpp"
#include "ecs/typeregistry.hpp"
#include "editor/assetbrowser.hpp"
#include "editor/assetdrag.hpp"
#include "editor/consolepanel.hpp"
#include "editor/entityops.hpp"
#include "editor/prefabs.hpp"
#include "editor/profilerpanel.hpp"
#include "graphics/light.hpp"
#include "graphics/renderer2d.hpp"

namespace engine::editor
{
	using namespace detail;

	EditorGame::~EditorGame()
	{
		editor.SetMenuBar({});
	}

	EditorGame::EditorGame(Editor& editorToUse, EditorGameConfig configToUse)
	    : editor(editorToUse), config(std::move(configToUse))
	{
		if (!config.makeGame) return;
		edit = config.makeGame();
		if (edit == nullptr) return;
		EnsureTypes(edit->world);
		ClearWorld(edit->world);
		savedText = SceneText();
		ResetHistory();

		panels = AddEntityPanels(editor, [this]() -> ecs::World&
		{
			return CurrentWorld();
		});
		panels->inspectors = config.inspectors;
		panels->componentCommands = config.componentCommands;
		panels->entityCommands = config.entityCommands;
		if (!config.assetFolder.empty())
		{
			thumbnails = std::make_shared<AssetThumbnails>();
			AssetBrowserHooks hooks;
			hooks.types = [this]() -> const ecs::TypeRegistry*
			{
				return edit != nullptr ? &EnsureTypes(edit->world) : nullptr;
			};
			hooks.renameBlocker = [this]() -> std::string
			{
				if (play != nullptr) return "Stop Play first.";
				if (dirty) return "Save the open scene first (or undo its changes): a rename rewrites scene files.";
				return {};
			};
			// The files changed on disk, so the open scene is read again; a later save would otherwise put the old name
			// back.
			hooks.afterRename = [this]
			{
				if (!sceneName.empty()) (void)OpenScene(sceneName);
			};
			hooks.openScene = [this](const std::string& name) { return !dirty && OpenScene(name); };
			panels->assets = AddAssetBrowser(editor, config.assetFolder, thumbnails, config.sceneFolder, std::move(hooks));
		}
		AddConsolePanel(editor);
		profiler = AddProfilerPanel(editor, [this]() -> ecs::World&
		{
			return CurrentWorld();
		},
		                           [this]() -> const ecs::Scheduler*
		{
			return play ? &play->scheduler : nullptr; // the edit world runs no systems
		});
		if (config.spriteRect)
			panels->spriteRect = [this](const std::string& name)
			{
				return config.spriteRect(CurrentWorld(), name);
			};
		if (!config.assetFolder.empty())
		{
			// How the selected entity differs from its prefab; worked out again every few frames, not every frame.
			panels->prefabOverrides = [this](ecs::Registry& registry, ecs::Entity entity) -> PrefabOverrides
			{
				if (!Editing()) return {};
				if (overrideEntity != entity || ++overrideAge >= kFramesBetweenOverrideChecks)
				{
					overrideCache = FindOverrides(registry, EnsureTypes(edit->world), entity, PrefabsFolder());
					overrideEntity = entity;
					overrideAge = 0;
				}
				return overrideCache;
			};
			panels->revertOverride = [this](ecs::Registry& registry, ecs::Entity entity, const std::string& component,
			                                const std::string& field, std::string& error)
			{
				overrideEntity = ecs::Entity::Null; // look again next frame
				return RevertOverride(registry, EnsureTypes(edit->world), entity, PrefabsFolder(), component, field,
				                      error);
			};
		}
		editor.SetMenuBar(
		    [this]
		{
			DrawMenuBar();
		}, [this]
		{
			DrawDialogs();
		});
		editor.AddPanel("Viewport", [this]
		{
			DrawViewport();
		});
		editor.AddPanel("Game", [this]
		{
			DrawGame();
		});
		editor.AddPanel("Issues", [this]
		{
			DrawIssues();
		});
		editor.AddPanel("Scene", [this]
		{
			DrawSceneSettings();
		});
		if (config.dataTables != nullptr)
			editor.AddPanel("Data tables", [this]
			{
				DrawDataTables();
			});
		editor.SetPanelSize("Viewport", 700, 480);
		editor.SetPanelDock("Viewport", Editor::DockArea::Center);
		editor.SetPanelSize("Game", 480, 360);
		editor.SetPanelDock("Game", Editor::DockArea::Center);
		editor.SetPanelDock("Issues", Editor::DockArea::Bottom);
		editor.SetPanelDock("Scene", Editor::DockArea::Right);
		editor.SetPanelOpen("Viewport", true);
		editor.SetVisible(true);

		const bool asked = !config.openOnStart.empty();
		if (!config.recentFile.empty())
		{
			std::ifstream in(config.recentFile);
			std::string line;
			while (recent.size() < kRecentScenes && std::getline(in, line))
			{
				if (!line.empty() && line.back() == '\r') line.pop_back();
				if (IsPlainName(line) && std::find(recent.begin(), recent.end(), line) == recent.end())
					recent.push_back(line);
			}
		}
		if (asked)
		{
			(void)OpenScene(WithJsonExtension(config.openOnStart)); // a failure leaves a new scene and says why
		}
		else if (!recent.empty())
		{
			// The scene that was open last time, if it is still there; a failure leaves a new scene and no message.
			if (!OpenScene(recent.front()))
			{
				message.clear();
				shownIssues.clear();
				editor.SetPanelOpen("Issues", false); // ShowIssues opened it; a silent start should stay silent
			}
		}
		if (sceneName.empty()) OfferRecovery(); // changes to a new scene that was never saved
	}

	// Replaces what the Issues panel lists. Nothing to list clears it; anything to list opens it.
	void EditorGame::ShowIssues(const std::string& source, const ecs::Issues& issues)
	{
		shownIssues.clear();
		issuesSource = source;
		for (const ecs::Issue& issue : issues.errors)
			shownIssues.push_back({true, issue.path, issue.message});
		for (const ecs::Issue& issue : issues.warnings)
			shownIssues.push_back({false, issue.path, issue.message});
		if (!shownIssues.empty()) editor.SetPanelOpen("Issues", true);
	}

	void EditorGame::DrawSceneSettings()
	{
		ecs::SceneSettings& settings = SettingsOf(edit->world);
		if (!Editing()) ImGui::BeginDisabled();
		ImGui::TextDisabled("How the scene is drawn. Left off, the game decides.");
		bool hasCamera = settings.camera.has_value();
		if (ImGui::Checkbox("Camera", &hasCamera))
			settings.camera = hasCamera ? std::optional(ecs::SceneCamera{}) : std::nullopt;
		if (settings.camera)
		{
			ecs::SceneCamera& camera = *settings.camera;
			ImGui::DragFloat("x", &camera.x, 0.5F);
			ImGui::DragFloat("y", &camera.y, 0.5F);
			ImGui::SliderInt("zoom", &camera.zoom, 1, 8);
		}
		bool hasBackground = settings.background.has_value();
		if (ImGui::Checkbox("Background colour", &hasBackground))
			settings.background = hasBackground ? std::optional(std::array<std::uint8_t, 3>{}) : std::nullopt;
		if (settings.background)
		{
			std::array<std::uint8_t, 3>& color = *settings.background;
			float channels[3] = {static_cast<float>(color[0]) / 255.0F, static_cast<float>(color[1]) / 255.0F,
			                     static_cast<float>(color[2]) / 255.0F};
			if (ImGui::ColorEdit3("##background", channels))
			{
				for (std::size_t i = 0; i < 3; ++i)
					color[i] = static_cast<std::uint8_t>(std::clamp(channels[i], 0.0F, 1.0F) * 255.0F + 0.5F);
			}
		}
		if (!Editing()) ImGui::EndDisabled();
	}

	void EditorGame::DrawIssues()
	{
		if (config.contentCheck != nullptr)
		{
			if (ImGui::Button("Check content"))
			{
				const ecs::Issues found = config.contentCheck();
				ShowIssues("content check", found);
				if (found.errors.empty() && found.warnings.empty()) Note("the content check found no problems");
			}
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Check the maps, tables and text of the game and list what is wrong here.");
		}
		if (shownIssues.empty())
		{
			ImGui::TextDisabled("No problems reported by the last open, save or Play.");
			return;
		}
		ImGui::TextUnformatted(issuesSource.c_str());
		ImGui::SameLine();
		if (ImGui::SmallButton("Clear")) shownIssues.clear();
		ImGui::Separator();
		for (const ShownIssue& issue : shownIssues)
		{
			const ImVec4 color = issue.error ? ImVec4(1.0F, 0.4F, 0.4F, 1.0F) : ImVec4(1.0F, 0.8F, 0.3F, 1.0F);
			ImGui::TextColored(color, issue.error ? "error" : "warning");
			ImGui::SameLine();
			ImGui::TextWrapped("%s%s%s", issue.path.c_str(), issue.path.empty() ? "" : ": ", issue.message.c_str());
		}
	}

	std::filesystem::path EditorGame::AutosavePath() const
	{
		if (config.autosaveFolder.empty()) return {};
		return config.autosaveFolder / (sceneName.empty() ? std::string("_untitled_.json") : sceneName);
	}

	void EditorGame::DropAutosave()
	{
		const std::filesystem::path file = AutosavePath();
		if (file.empty()) return;
		std::error_code ignored;
		std::filesystem::remove(file, ignored);
	}

	bool EditorGame::WriteAutosave()
	{
		lastAutosave = std::chrono::steady_clock::now();
		const std::filesystem::path file = AutosavePath();
		if (file.empty() || !Editing()) return false;
		// Compared directly, not through CheckDirty, which would also add an undo step in the middle of an edit.
		const std::string text = SceneText();
		if (text == savedText)
		{
			DropAutosave(); // changes undone or saved: nothing left to bring back
			autosaveWritten = false;
			return false;
		}
		std::error_code ignored;
		std::filesystem::create_directories(file.parent_path(), ignored);
		// Atomically, so a crash in the middle leaves the last whole autosave and not half of one.
		autosaveWritten = core::WriteFileAtomic(file, text + '\n');
		return autosaveWritten;
	}

	// After a scene is opened (or the editor starts on a new one): an autosave newer than the file is a crash or a
	// close with unsaved changes, so ask.
	void EditorGame::OfferRecovery()
	{
		const std::filesystem::path file = AutosavePath();
		if (file.empty()) return;
		std::error_code error;
		const auto saved = std::filesystem::last_write_time(file, error);
		if (error) return;
		if (!sceneName.empty())
		{
			const auto scene = std::filesystem::last_write_time(config.sceneFolder / sceneName, error);
			if (!error && saved <= scene)
			{
				DropAutosave(); // older than the file: the changes were saved after it
				return;
			}
		}
		dialog = Dialog::Recover;
		openDialog = true;
	}

	bool EditorGame::AcceptRecovery()
	{
		dialog = Dialog::None;
		const std::filesystem::path file = AutosavePath();
		if (file.empty()) return false;
		ecs::World& world = edit->world;
		const std::vector<ecs::Entity> before = world.registry.AllEntities();
		ecs::SceneSettings loadedSettings;
		const ecs::SceneLoadResult loaded =
		    ecs::LoadSceneFile(world.registry, EnsureTypes(world), file, &loadedSettings);
		if (!loaded.Ok())
		{
			message = "can't restore the autosave: " + FirstProblem(loaded.issues);
			ShowIssues("restoring the autosave", loaded.issues);
			return false;
		}
		for (const ecs::Entity entity : before)
			world.registry.Destroy(entity);
		SettingsOf(world) = loadedSettings;
		if (config.afterLoad) config.afterLoad(world);
		ResetHistory();
		autosaveWritten = true; // the file is still there; it goes when the scene is clean again
		CheckDirty();           // against the saved text, so the restored scene shows as unsaved
		message.clear();
		panels->Select(ecs::Entity::Null);
		return true;
	}

	void EditorGame::DeclineRecovery()
	{
		dialog = Dialog::None;
		DropAutosave();
	}

	void EditorGame::Remember(std::string name) // by value: it may be an element of recent
	{
		recent.erase(std::remove(recent.begin(), recent.end(), name), recent.end());
		recent.insert(recent.begin(), name);
		if (recent.size() > kRecentScenes) recent.resize(kRecentScenes);
		if (config.recentFile.empty()) return;
		std::error_code ignored;
		std::filesystem::create_directories(config.recentFile.parent_path(), ignored);
		std::ofstream out(config.recentFile, std::ios::trunc);
		for (const std::string& item : recent)
			out << item << '\n';
	}

	std::string EditorGame::SceneText()
	{
		ecs::Issues issues;
		core::JsonValue scene = ecs::SaveScene(edit->world.registry, EnsureTypes(edit->world), issues);
		ecs::WriteSceneSettings(scene, SettingsOf(edit->world));
		return core::FormatJson(scene);
	}

	void EditorGame::ClearWorld(ecs::World& world)
	{
		for (const ecs::Entity entity : world.registry.AllEntities())
			world.registry.Destroy(entity);
	}

	void EditorGame::CheckDirty()
	{
		framesSinceCheck = 0;
		const std::string text = SceneText();
		dirty = text != savedText;
		if (!dirty && autosaveWritten)
		{
			DropAutosave(); // changes undone or saved: nothing left to bring back
			autosaveWritten = false;
		}
		if (Editing() && !history.empty() && text != history[historyPos]) problemsStale = true;
		if (Editing() && !history.empty() && text != history[historyPos]) Commit(text);
	}

	void EditorGame::ResetHistory()
	{
		problemsStale = true;
		history.assign(1, SceneText());
		historyPos = 0;
	}

	void EditorGame::Commit(const std::string& text)
	{
		history.resize(historyPos + 1); // a new change ends the redo line
		history.push_back(text);
		++historyPos;
		if (history.size() > kMaxHistory)
		{
			history.erase(history.begin());
			--historyPos;
		}
	}

	bool EditorGame::GoTo(std::size_t position)
	{
		if (!Editing() || position >= history.size()) return false;
		const core::JsonResult parsed = core::ParseJson(history[position]);
		if (!parsed.value) return false;
		ecs::World& world = edit->world;
		const std::vector<ecs::Entity> before = world.registry.AllEntities();
		// The selection is kept by position in the entity list, since undo gives every entity a new id.
		std::vector<std::size_t> selectedIndexes;
		for (const ecs::Entity chosen : panels->All())
		{
			const auto at = std::find(before.begin(), before.end(), chosen);
			if (at != before.end()) selectedIndexes.push_back(static_cast<std::size_t>(at - before.begin()));
		}

		problemsStale = true;
		const ecs::SceneLoadResult loaded = ecs::LoadScene(world.registry, EnsureTypes(world), *parsed.value);
		if (!loaded.Ok())
		{
			message = "can't go back: " + FirstProblem(loaded.issues);
			ShowIssues("going back in the history", loaded.issues);
			return false;
		}
		for (const ecs::Entity entity : before)
			world.registry.Destroy(entity);
		ecs::Issues ignoredSettingsIssues;
		SettingsOf(world) = ecs::ReadSceneSettings(*parsed.value, ignoredSettingsIssues);
		if (config.afterLoad) config.afterLoad(world);

		panels->Select(ecs::Entity::Null);
		const std::vector<ecs::Entity> after = world.registry.AllEntities();
		for (const std::size_t index : selectedIndexes)
		{
			if (index >= after.size()) continue;
			if (panels->selected.IsNull())
				panels->selected = after[index];
			else
				panels->extra.push_back(after[index]);
		}

		historyPos = position;
		history[position] = SceneText(); // as this world writes it, so the next check sees no change
		dirty = history[position] != savedText;
		framesSinceCheck = 0;
		message.clear();
		return true;
	}

	bool EditorGame::Undo()
	{
		if (!Editing()) return false;
		CheckDirty(); // a change not yet looked at becomes a step first, so undoing it is possible
		return historyPos > 0 && GoTo(historyPos - 1);
	}

	bool EditorGame::Redo()
	{
		if (!Editing()) return false;
		CheckDirty();
		return GoTo(historyPos + 1);
	}

	void EditorGame::NewScene()
	{
		if (play) StopPlay();
		DropAutosave(); // the changes were given up (or saved) by now
		ClearWorld(edit->world);
		SettingsOf(edit->world) = ecs::SceneSettings{};
		if (config.afterLoad) config.afterLoad(edit->world);
		sceneName.clear();
		savedText = SceneText();
		ResetHistory();
		dirty = false;
		message.clear();
		shownIssues.clear();
		panels->Select(ecs::Entity::Null);
	}

	bool EditorGame::OpenScene(const std::string& name)
	{
		if (play) StopPlay();
		if (!IsPlainName(name))
		{
			message = "not a scene file name: " + name;
			return false;
		}
		ecs::World& world = edit->world;
		const std::vector<ecs::Entity> before = world.registry.AllEntities();
		ecs::SceneSettings loadedSettings;
		const ecs::SceneLoadResult loaded =
		    ecs::LoadSceneFile(world.registry, EnsureTypes(world), config.sceneFolder / name, &loadedSettings);
		if (!loaded.Ok())
		{
			message = "can't open " + name + ": " + FirstProblem(loaded.issues);
			ShowIssues("opening " + name, loaded.issues);
			return false;
		}
		for (const ecs::Entity entity : before)
			world.registry.Destroy(entity);
		SettingsOf(world) = loadedSettings;
		if (config.afterLoad) config.afterLoad(world);
		if (dirty || !sceneName.empty()) DropAutosave(); // the old scene's changes were given up
		sceneName = name;
		Remember(name);
		savedText = SceneText();
		ResetHistory();
		dirty = false;
		message = loaded.issues.warnings.empty()
		              ? std::string()
		              : std::to_string(loaded.issues.warnings.size()) + " warning(s) opening " + name;
		ShowIssues("opening " + name, loaded.issues);
		panels->Select(ecs::Entity::Null);
		OfferRecovery();
		UpdateOpenSceneCopies();
		return true;
	}

	// Brings the copies of prefabs in the open scene up to date with their prefab files; the scene then shows as
	// changed, so the person decides whether to save it.
	void EditorGame::UpdateOpenSceneCopies()
	{
		if (config.assetFolder.empty()) return;
		ApplyReport report;
		UpdateStaleCopies(edit->world.registry, EnsureTypes(edit->world), PrefabsFolder(), report);
		if (report.updated + report.partial > 0)
			Note("updated " + std::to_string(report.updated + report.partial) +
			     (report.updated + report.partial == 1 ? " prefab copy" : " prefab copies") +
			     " that were behind their prefab; save the scene to keep it");
		if (report.partial > 0)
			core::LogWarning(std::to_string(report.partial) + " copies were only partly updated (" +
			                 report.firstPartialProblem + ")");
		if (report.skipped > 0)
			core::LogWarning(std::to_string(report.skipped) + " prefab copies were not updated (" +
			                 report.firstProblem + ")");
	}

	bool EditorGame::SaveScene()
	{
		if (sceneName.empty()) return false;
		return SaveSceneAs(sceneName);
	}

	bool EditorGame::SaveSceneAs(const std::string& name)
	{
		const std::string file = WithJsonExtension(name);
		if (!IsPlainName(file))
		{
			message = "not a scene file name: " + name;
			return false;
		}
		std::error_code ignored;
		std::filesystem::create_directories(config.sceneFolder, ignored);
		ecs::Issues issues;
		(void)ecs::EnsureStableIds(edit->world.registry, true); // an old scene gets its ids on its first save
		if (!ecs::SaveSceneFile(edit->world.registry, EnsureTypes(edit->world), config.sceneFolder / file, issues,
		                        &SettingsOf(edit->world)))
		{
			message = "can't save " + file + ": " + FirstProblem(issues);
			ShowIssues("saving " + file, issues);
			return false;
		}
		DropAutosave(); // of the name it had
		sceneName = file;
		DropAutosave(); // and of the name it has now
		Remember(file);
		savedText = SceneText();
		dirty = false;
		message.clear();
		ShowIssues("saving " + file, issues); // a save with warnings lists them; a clean one clears the list
		return true;
	}

	bool EditorGame::StartPlay(bool openScene)
	{
		if (play) return true;
		playOpenScene = openScene;
		playFrom.reset();
		return BeginPlay();
	}

	bool EditorGame::StartPlayFrom(GridCell cell)
	{
		if (play || !config.onPlayFrom) return false;
		playOpenScene = true;
		playFrom = cell;
		return BeginPlay();
	}

	bool EditorGame::BeginPlay()
	{
		playPaused = false;
		playSteps = 0;
		CheckDirty(); // so the prompt on New and Open while playing knows about edits made before Play
		ecs::Issues issues;
		core::JsonValue snapshot = ecs::SaveScene(edit->world.registry, EnsureTypes(edit->world), issues);
		if (!issues.Ok())
		{
			message = "can't play: " + FirstProblem(issues);
			ShowIssues("starting Play", issues);
			return false;
		}
		std::unique_ptr<application::ScheduledGame> game = config.makeGame();
		if (game == nullptr)
		{
			message = "can't play: the game could not be made";
			return false;
		}
		ClearWorld(game->world);
		SettingsOf(game->world) = SettingsOf(edit->world);
		const ecs::SceneLoadResult loaded = ecs::LoadScene(game->world.registry, EnsureTypes(game->world), snapshot);
		if (!loaded.Ok())
		{
			message = "can't play: " + FirstProblem(loaded.issues);
			ShowIssues("starting Play", loaded.issues);
			return false;
		}
		if (config.afterLoad) config.afterLoad(game->world);
		if (config.onPlay)
		{
			const std::string problem = config.onPlay(game->world);
			if (!problem.empty())
			{
				message = "can't play: " + problem;
				ecs::Issues reported;
				reported.errors.push_back({"", problem});
				ShowIssues("starting Play", reported);
				return false;
			}
		}
		if (playOpenScene && config.onPlayOpenScene)
		{
			const std::string problem = config.onPlayOpenScene(game->world);
			if (!problem.empty())
			{
				message = "can't play: " + problem;
				ecs::Issues reported;
				reported.errors.push_back({"", problem});
				ShowIssues("starting Play", reported);
				return false;
			}
		}
		if (playFrom && config.onPlayFrom)
		{
			const std::string problem = config.onPlayFrom(game->world, *playFrom);
			if (!problem.empty())
			{
				message = "can't play from there: " + problem;
				playFrom.reset();
				return false;
			}
		}
		play = std::move(game);
		playMouse.Reset();
		message.clear();
		ShowIssues("starting Play", loaded.issues);
		panels->Select(ecs::Entity::Null);
		return true;
	}

	void EditorGame::StopPlay()
	{
		if (!play) return;
		playMouse.Reset();
		play.reset();
		panels->Select(ecs::Entity::Null);
	}

	void EditorGame::Update(double dt, const input::Input& input, audio::AudioDevice* audio)
	{
		if (config.dataTables != nullptr)
		{
			// Hot reload: look at the files about once a second.
			dataLookTimer += dt;
			if (dataLookTimer >= 1.0)
			{
				dataLookTimer = 0.0;
				ecs::Issues issues;
				const auto result = config.dataTables->ReloadIfChanged(config.dataFolder, issues);
				if (result == data::DataTables::Reload::Reloaded) Note("reloaded the data tables");
				if (result == data::DataTables::Reload::Failed) ShowIssues("reloading the data tables", issues);
			}
		}
		if (!play) return; // an edited scene is still
		// The editor window takes the real mouse events, so the game gets the pointer over the viewport instead.
		// If the viewport was not drawn (closed, behind another tab), nothing is held or hovered for the game.
		if (!mouseFed) playMouse.Feed({}, view, {0, 0}, targetWidth, targetHeight);
		mouseFed = false;
		input::Input gameInput = input;
		gameInput.mouse = playMouse.mouse;
		// Paused: nothing runs, except one fixed step per Step.
		double stepDt = dt * static_cast<double>(playSpeed);
		if (playPaused)
		{
			if (playSteps <= 0) return;
			--playSteps;
			stepDt = kPlayStep;
		}
		const auto updateStart = std::chrono::steady_clock::now();
		play->Update(stepDt, gameInput, playMuted ? nullptr : audio);
		if (profiler)
			profiler->AddUpdateMs(
			    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - updateStart).count());
		playMouse.mouse.EndUpdate();
		if (play->WantsToQuit())
		{
			StopPlay(); // the game's Quit ends the run, not the editor
			message = "the game quit, so Play stopped";
		}
	}

	bool EditorGame::RestartPlay()
	{
		if (!play) return false;
		const std::optional<GridCell> from = playFrom;
		StopPlay();
		playFrom = from;
		return BeginPlay();
	}

	graphics::Camera EditorGame::CurrentCamera()
	{
		return CameraOf(CurrentWorld());
	}

	void EditorGame::Render(graphics::Renderer& renderer, double alpha)
	{
		if (thumbnails) thumbnails->SetRenderer(&renderer);
		// The Game panel is shown (it says so each time it is drawn): the game plays there and the scene stays here.
		const bool wasSplit = split;
		split = play != nullptr && gameDrawn;
		gameDrawn = false;
		if (split != wasSplit) panels->Select(ecs::Entity::Null); // the selection belongs to the other world
		application::ScheduledGame& current = play && !split ? *play : *edit;
		if (Editing())
		{
			// Look when nothing is being dragged or typed, so a drag is one step, not one per frame.
			const bool busy =
			    ImGui::GetCurrentContext() != nullptr &&
			    (ImGui::IsAnyItemActive() || ImGui::IsMouseDown(ImGuiMouseButton_Left) ||
			     ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle));
			if (busy)
				wasBusy = true;
			else if (wasBusy || ++framesSinceCheck >= kFramesBetweenDirtyChecks)
			{
				wasBusy = false;
				CheckDirty();
			}
			if (!busy && config.autosaveSeconds > 0 && dirty && dialog != Dialog::Recover &&
			    std::chrono::duration<double>(std::chrono::steady_clock::now() - lastAutosave).count() >=
			        config.autosaveSeconds)
				(void)WriteAutosave();
		}

		// Into a picture the viewport shows (made again only when the game's screen size changes, so a failure is
		// logged once). If none can be made, the game is drawn straight to the window.
		FitTarget(renderer, CurrentCamera(), target, targetWidth, targetHeight, targetHandle);
		if (split)
			FitTarget(renderer, CameraOf(play->world), gameTarget, gameTargetWidth, gameTargetHeight, gameTargetHandle);
		if (target != graphics::kNoTexture && renderer.SetRenderTarget(target))
		{
			current.Render(renderer, alpha);
			(void)renderer.SetRenderTarget(graphics::kNoTexture);
			if (split && gameTarget != graphics::kNoTexture && renderer.SetRenderTarget(gameTarget))
			{
				play->Render(renderer, alpha);
				(void)renderer.SetRenderTarget(graphics::kNoTexture);
			}
			renderer.Clear(30, 30, 34); // behind the panels
			return;
		}
		current.Render(renderer, alpha);
	}

	// The Game panel: the playing game in a picture of its own, with the mouse and keys, while the Viewport stays the
	// scene being edited.
	void EditorGame::DrawGame()
	{
		gameDrawn = true;
		if (!play || !split || gameTargetHandle == nullptr || gameTarget == graphics::kNoTexture)
		{
			ImGui::TextDisabled(play ? "Starting the game view..."
			                         : "Press Play (F5) to see the game here. The Viewport keeps showing the scene, so\nyou can "
			                           "keep editing it while the game runs (changes are not carried into the run).");
			return;
		}
		if (ImGui::Button("Reset view")) gameView = ViewTransform{};
		ImGui::SameLine();
		ImGui::Text("%.0f%%   the game has the mouse and keys; hold Ctrl to zoom and pan",
		            static_cast<double>(gameView.zoom) * 100.0);
		ImVec2 size = ImGui::GetContentRegionAvail();
		size.x = std::max(size.x, 16.0F);
		size.y = std::max(size.y, 16.0F);
		ImGui::InvisibleButton("##game", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
		const bool hovered = ImGui::IsItemHovered();
		gameActive = hovered || ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		const ImVec2 min = ImGui::GetItemRectMin();
		const ImVec2 max = ImGui::GetItemRectMax();
		const graphics::Position origin{min.x, min.y};
		const ImGuiIO& io = ImGui::GetIO();
		if (hovered && io.KeyCtrl && io.MouseWheel != 0.0F)
			gameView.ZoomAt(std::pow(1.15F, io.MouseWheel), {io.MousePos.x, io.MousePos.y}, origin);
		if (hovered && io.KeyCtrl &&
		    (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0F) || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0F)))
		{
			gameView.panX += io.MouseDelta.x;
			gameView.panY += io.MouseDelta.y;
		}
		PointerSample sample;
		sample.window = {io.MousePos.x, io.MousePos.y};
		sample.hovered = hovered && !io.KeyCtrl;
		for (std::size_t i = 0; i < sample.down.size(); ++i)
			sample.down[i] = ImGui::IsMouseDown(static_cast<int>(i));
		sample.wheel = io.MouseWheel;
		playMouse.Feed(sample, gameView, origin, gameTargetWidth, gameTargetHeight);
		mouseFed = true;

		ImDrawList* const draw = ImGui::GetWindowDrawList();
		draw->PushClipRect(min, max, true);
		draw->AddRectFilled(min, max, IM_COL32(20, 20, 24, 255));
		const graphics::Position topLeft = gameView.ToWindow({0, 0}, origin);
		const graphics::Position bottomRight = gameView.ToWindow(
		    {static_cast<float>(gameTargetWidth), static_cast<float>(gameTargetHeight)}, origin);
		draw->AddImage(ImTextureRef(reinterpret_cast<ImTextureID>(gameTargetHandle)), ImVec2(topLeft.x, topLeft.y),
		               ImVec2(bottomRight.x, bottomRight.y));
		draw->AddRect(ImVec2(topLeft.x, topLeft.y), ImVec2(bottomRight.x, bottomRight.y), IM_COL32(90, 90, 100, 255));
		draw->PopClipRect();
	}

	bool EditorGame::ShowSystemCursor() const
	{
		return play ? play->ShowSystemCursor() : true;
	}

	application::DisplayLink EditorGame::Display()
	{
		return play ? play->Display() : application::DisplayLink{};
	}

	void EditorGame::Request(Action action, const std::string& name)
	{
		if (dirty)
		{
			pendingAction = action;
			pendingName = name;
			dialog = Dialog::ConfirmDiscard;
			openDialog = true;
			return;
		}
		Perform(action, name);
	}

	void EditorGame::Perform(Action action, const std::string& name)
	{
		if (action == Action::New) NewScene();
		if (action == Action::Open) (void)OpenScene(name);
	}

	void EditorGame::SaveOrAsk()
	{
		if (SaveScene()) return;
		saveAsName = sceneName;
		dialog = Dialog::SaveAs;
		openDialog = true;
	}

	// Ctrl+C copy, Ctrl+V paste, Ctrl+Z undo, Ctrl+Y or Ctrl+Shift+Z redo, Ctrl+S save, Ctrl+Shift+S save as, Ctrl+N
	// new, Ctrl+D duplicate and Delete remove the selected entity (with everything under it), F5 Play or Stop, F6
	// restart Play. A text box being typed in keeps its keys, and nothing happens in the middle of a drag.
	void EditorGame::HandleShortcuts()
	{
		ImGuiIO& io = ImGui::GetIO();
		const bool inViewport = viewportActive; // set again by the Viewport if it is drawn this frame
		viewportActive = false;
		// The game gets the keys while it is played over the Viewport. ImGui's own keyboard navigation is off then, or
		// the arrow keys would also move its focus around the panels.
		// With the Game panel shown the keys go to the game only while that panel has the pointer or focus.
		const bool inGame = gameActive;
		gameActive = false;
		const bool gameHasKeys = play != nullptr && (split ? inGame : inViewport);
		editor.SetGameKeys(gameHasKeys);
		if (gameHasKeys && (io.ConfigFlags & ImGuiConfigFlags_NavEnableKeyboard) != 0)
		{
			io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
			navigationClearedForPlay = true;
		}
		else if (!gameHasKeys && navigationClearedForPlay)
		{
			io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
			navigationClearedForPlay = false;
		}
		if (pendingPlayFrom)
		{
			const GridCell cell = *pendingPlayFrom;
			pendingPlayFrom.reset();
			(void)StartPlayFrom(cell);
		}
		if (io.WantTextInput || wasBusy || dialog != Dialog::None) return;

		if (ImGui::IsKeyPressed(ImGuiKey_F5, false))
		{
			if (play)
				StopPlay();
			else
				(void)StartPlay();
			return;
		}
		if (play)
		{
			if (ImGui::IsKeyPressed(ImGuiKey_F6, false)) (void)RestartPlay();
			if (ImGui::IsKeyPressed(ImGuiKey_F7, false)) playPaused = !playPaused;
			if (ImGui::IsKeyPressed(ImGuiKey_F8, true)) StepPlay();
			if (!split || gameHasKeys) return; // the rest edit the scene, which the game's keys must not
		}
		if (inViewport && gizmoHandle == GizmoHandle::None && !io.KeyCtrl && !io.KeyAlt && !io.KeyShift)
		{
			if (ImGui::IsKeyPressed(ImGuiKey_W, false)) gizmoTool = GizmoTool::Translate;
			if (ImGui::IsKeyPressed(ImGuiKey_E, false)) gizmoTool = GizmoTool::Rotate;
			if (ImGui::IsKeyPressed(ImGuiKey_R, false)) gizmoTool = GizmoTool::Scale;
		}

		if (io.KeyCtrl)
		{
			if (ImGui::IsKeyPressed(ImGuiKey_Z) && !io.KeyShift)
				(void)Undo();
			else if (ImGui::IsKeyPressed(ImGuiKey_Y) || (ImGui::IsKeyPressed(ImGuiKey_Z) && io.KeyShift))
				(void)Redo();
			else if (ImGui::IsKeyPressed(ImGuiKey_S, false))
			{
				if (io.KeyShift)
				{
					saveAsName = sceneName;
					dialog = Dialog::SaveAs;
					openDialog = true;
				}
				else
					SaveOrAsk();
			}
			else if (ImGui::IsKeyPressed(ImGuiKey_N, false))
				Request(Action::New, {});
			else if (ImGui::IsKeyPressed(ImGuiKey_C, false))
				CopySelection();
			else if (ImGui::IsKeyPressed(ImGuiKey_V, false))
				PasteClipboard();
		}

		ecs::Registry& registry = edit->world.registry;
		panels->Prune(registry);
		if (panels->selected.IsNull()) return;
		if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && !io.KeyCtrl && !io.KeyShift && !io.KeyAlt)
		{
			DeleteSelection(registry, *panels);
		}
		else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false))
		{
			DuplicateSelection(registry, EnsureTypes(edit->world), *panels);
		}
		else if (!io.KeyCtrl && !io.KeyAlt && inViewport)
		{
			// Arrow keys nudge the selection one unit (Shift, or Snap on: one grid step, landing on the grid). Only
			// while the Viewport has the pointer or focus, so arrowing through a list or tree elsewhere moves nothing.
			const float step = io.KeyShift || snapToGrid ? static_cast<float>(snapSize) : 1.0F;
			graphics::Position by{};
			if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) by.x -= step;
			if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) by.x += step;
			if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) by.y -= step;
			if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) by.y += step;
			if (by.x != 0.0F || by.y != 0.0F)
			{
				for (const ecs::Entity entity : SelectionRoots(registry, *panels))
				{
					if (IsLocked(registry, entity)) continue;
					if (const auto at = MovablePosition(registry, entity))
						(void)SetMovablePosition(registry, entity,
						                         DragTarget(*at, LocalDelta(registry, entity, by), false,
						                                    snapToGrid ? static_cast<float>(snapSize) : 0.0F));
				}
			}
		}
	}

	// Copy puts the selected entities, each with what is under it, on the clipboard as scene text; Paste creates them
	// in the open scene, which may not be the one they came from.
	void EditorGame::CopySelection()
	{
		ecs::Registry& registry = edit->world.registry;
		panels->Prune(registry);
		const std::vector<ecs::Entity> roots = SelectionRoots(registry, *panels);
		if (roots.empty()) return;
		ecs::Issues issues;
		const std::string text = CopyTrees(registry, EnsureTypes(edit->world), roots, issues);
		if (text.empty())
			panels->status = "can't copy: " + (issues.errors.empty()
			                                       ? std::string("nothing to copy")
			                                       : issues.errors.front().path + ": " + issues.errors.front().message);
		else
			ImGui::SetClipboardText(text.c_str());
	}

	void EditorGame::PasteClipboard()
	{
		const char* text = ImGui::GetClipboardText();
		if (text == nullptr || *text == '\0') return;
		ecs::Issues issues;
		const std::vector<ecs::Entity> pasted =
		    PasteTrees(edit->world.registry, EnsureTypes(edit->world), text, issues);
		if (pasted.empty())
		{
			panels->status = "can't paste: " +
			                 (issues.errors.empty() ? std::string("nothing there") : issues.errors.front().message);
			return;
		}
		panels->Select(pasted.front());
		panels->extra.assign(pasted.begin() + 1, pasted.end());
		if (!issues.warnings.empty())
			panels->status = "pasted, but " + std::to_string(issues.warnings.size()) + " warning(s), e.g. " +
			                 issues.warnings.front().path + ": " + issues.warnings.front().message;
	}

	std::filesystem::path EditorGame::PrefabsFolder() const
	{
		return PrefabFolder(config.assetFolder);
	}

	// A copy of the prefab at at (picture pixels) in the open scene, selected.
	void EditorGame::PutPrefab(const std::string& name, graphics::Position at)
	{
		std::string error;
		ecs::Registry& registry = edit->world.registry;
		const ecs::Entity root = InstantiatePrefab(registry, EnsureTypes(edit->world), PrefabsFolder(), name, error);
		if (root.IsNull())
		{
			message = "can't use prefab " + name + ": " + error;
			return;
		}
		(void)SetMovablePosition(registry, root, at);
		panels->Select(root);
		message.clear();
	}

	bool EditorGame::SavePrefabAs(const std::string& name)
	{
		panels->Prune(edit->world.registry);
		std::string error;
		if (panels->selected.IsNull() ||
		    !SavePrefab(edit->world.registry, EnsureTypes(edit->world), panels->selected, PrefabsFolder(), name, error))
		{
			message = "can't save prefab: " + (error.empty() ? std::string("nothing is selected") : error);
			return false;
		}
		Note("saved prefab " + name);
		return true;
	}

	void EditorGame::Note(const std::string& text)
	{
		message.clear();
		core::LogInfo(text);
	}

	void EditorGame::ApplySelectedPrefab()
	{
		std::string error;
		overrideEntity = ecs::Entity::Null; // the Inspector looks at the prefab again
		ApplyReport report;
		if (ApplyToPrefab(edit->world.registry, EnsureTypes(edit->world), panels->selected, PrefabsFolder(), error,
		                  &report))
		{
			std::string text = "applied to prefab " + PrefabNameOf(edit->world.registry, panels->selected);
			if (report.updated > 0) text += "; updated " + std::to_string(report.updated) + (report.updated == 1 ? " other copy" : " other copies");
			if (report.keptEdited > 0)
				text += "; kept " + std::to_string(report.keptEdited) + " entities you edited that the prefab dropped";
			Note(text);
			if (report.partial > 0)
				core::LogWarning(std::to_string(report.partial) + " copies were only partly updated (" +
				                 report.firstPartialProblem + "); Ctrl+Z undoes it");
			if (report.skipped > 0)
				core::LogWarning(std::to_string(report.skipped) + " other copies were not updated (" +
				              report.firstProblem + ")");
		}
		else
			message = "can't apply: " + error;
	}

	void EditorGame::RevertSelectedPrefab()
	{
		std::string error;
		const ecs::Entity fresh =
		    RevertToPrefab(edit->world.registry, EnsureTypes(edit->world), panels->selected, PrefabsFolder(), error);
		if (fresh.IsNull())
		{
			message = "can't revert: " + error;
			return;
		}
		panels->Select(fresh);
		message.clear();
	}

	void EditorGame::DrawMenuBar()
	{
		HandleShortcuts();
		panels->canSavePrefab = Editing() && !config.assetFolder.empty();
		if (panels->savePrefabRequested)
		{
			panels->savePrefabRequested = false;
			panels->Prune(edit->world.registry);
			if (panels->canSavePrefab && !panels->selected.IsNull())
			{
				prefabName = PrefabNameOf(edit->world.registry, panels->selected);
				message.clear();
				dialog = Dialog::SavePrefab;
				openDialog = true;
			}
		}
		if (ImGui::BeginMenu("Edit"))
		{
			if (ImGui::MenuItem("Undo", "Ctrl+Z", false, CanUndo())) (void)Undo();
			if (ImGui::MenuItem("Redo", "Ctrl+Y", false, CanRedo())) (void)Redo();
			ImGui::Separator();
			if (ImGui::MenuItem("Copy", "Ctrl+C", false, Editing() && !panels->selected.IsNull())) CopySelection();
			if (ImGui::MenuItem("Paste", "Ctrl+V", false, Editing())) PasteClipboard();
			ImGui::Separator();
			if (ImGui::BeginMenu("Prefab", Editing() && !config.assetFolder.empty()))
			{
				panels->Prune(edit->world.registry);
				const bool hasSelection = !panels->selected.IsNull();
				const std::string instanceOf = PrefabNameOf(edit->world.registry, panels->selected);
				if (ImGui::MenuItem("Save selection as prefab...", nullptr, false, hasSelection))
				{
					prefabName = instanceOf;
					message.clear();
					dialog = Dialog::SavePrefab;
					openDialog = true;
				}
				if (ImGui::MenuItem(
				        ("Apply to prefab" + (instanceOf.empty() ? std::string() : " (" + instanceOf + ")")).c_str(),
				        nullptr, false, !instanceOf.empty()))
					ApplySelectedPrefab();
				if (ImGui::MenuItem("Revert to prefab", nullptr, false, !instanceOf.empty())) RevertSelectedPrefab();
				if (ImGui::MenuItem("Update copies in other scenes...", nullptr, false, !dirty))
				{
					sceneUpdates = UpdateCopiesInSceneFiles(EnsureTypes(edit->world), config.sceneFolder, PrefabsFolder(),
					                                        sceneName, false);
					dialog = Dialog::UpdateScenes;
					openDialog = true;
				}
				ImGui::EndMenu();
			}
			ImGui::EndMenu();
		}
		if (config.menu && Editing()) config.menu(edit->world);
		if (ImGui::BeginMenu("Scene"))
		{
			if (ImGui::MenuItem("New", "Ctrl+N")) Request(Action::New, {});
			if (ImGui::BeginMenu("Open"))
			{
				std::vector<std::string> names;
				std::error_code error;
				for (const auto& entry : std::filesystem::directory_iterator(config.sceneFolder, error))
				{
					if (entry.is_regular_file() && entry.path().extension() == ".json")
					{
						names.push_back(entry.path().filename().string());
					}
				}
				std::sort(names.begin(), names.end());
				if (names.empty()) ImGui::TextDisabled("no scenes in the scene folder");
				for (const std::string& name : names)
				{
					if (ImGui::MenuItem(name.c_str(), nullptr, name == sceneName)) Request(Action::Open, name);
				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Open recent", !recent.empty()))
			{
				for (const std::string& name : std::vector<std::string>(recent))
					if (ImGui::MenuItem(name.c_str(), nullptr, name == sceneName)) Request(Action::Open, name);
				ImGui::EndMenu();
			}
			if (ImGui::MenuItem("Save", "Ctrl+S", false, Editing()))
			{
				if (!SaveScene())
				{
					saveAsName = sceneName;
					dialog = Dialog::SaveAs;
					openDialog = true;
				}
			}
			if (ImGui::MenuItem("Save as...", "Ctrl+Shift+S", false, Editing()))
			{
				saveAsName = sceneName;
				dialog = Dialog::SaveAs;
				openDialog = true;
			}
			ImGui::EndMenu();
		}

		if (play && ImGui::MenuItem("Restart", "F6")) (void)RestartPlay();
		if (play)
		{
			if (ImGui::MenuItem(playPaused ? "Resume" : "Pause", "F7")) playPaused = !playPaused;
			if (ImGui::MenuItem("Step", "F8")) StepPlay();
			if (ImGui::BeginMenu("Speed"))
			{
				for (const float option : {0.25F, 0.5F, 1.0F, 2.0F, 4.0F})
				{
					char label[16];
					(void)std::snprintf(label, sizeof label, "%gx", static_cast<double>(option));
					if (ImGui::MenuItem(label, nullptr, playSpeed == option)) SetPlaySpeed(option);
				}
				ImGui::EndMenu();
			}
			ImGui::MenuItem("Mute", nullptr, &playMuted);
		}
		if (play)
		{
			if (ImGui::MenuItem("Stop", "F5")) StopPlay();
		}
		else if (ImGui::BeginMenu("Play"))
		{
			if (ImGui::MenuItem("Play Open Scene", "F5")) (void)StartPlay(true);
			if (ImGui::MenuItem("Play From Start")) (void)StartPlay(false);
			ImGui::EndMenu();
		}

		if (play)
		{
			ImGui::TextColored(ImVec4(1.0F, 0.8F, 0.3F, 1.0F), playPaused ? "PAUSED (F7 resumes, F8 steps)"
			                                                              : "PLAYING (changes are discarded on Stop)");
		}
		else
		{
			ImGui::TextDisabled("%s%s", sceneName.empty() ? "(new scene)" : sceneName.c_str(), dirty ? " *" : "");
		}
		// A problem stays in the menu bar until the next action clears it, and is written to the Console once.
		if (message.empty())
			loggedMessage.clear();
		else if (message != loggedMessage)
		{
			core::LogWarning(message);
			loggedMessage = message;
		}
		if (!message.empty()) ImGui::TextColored(ImVec4(1.0F, 0.4F, 0.4F, 1.0F), "%s", message.c_str());
	}

	void EditorGame::DrawDialogs()
	{
		if (dialog == Dialog::ConfirmDiscard)
		{
			if (openDialog) ImGui::OpenPopup("Unsaved changes");
			openDialog = false;
			if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			{
				ImGui::Text("The scene has changes that are not saved.");
				if (ImGui::Button("Discard them"))
				{
					dialog = Dialog::None;
					const Action action = pendingAction;
					const std::string name = pendingName;
					pendingAction = Action::None;
					ImGui::CloseCurrentPopup();
					Perform(action, name);
				}
				ImGui::SameLine();
				if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
				{
					dialog = Dialog::None;
					pendingAction = Action::None;
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndPopup();
			}
		}
		else if (dialog == Dialog::Recover)
		{
			if (openDialog) ImGui::OpenPopup("Unsaved changes found");
			openDialog = false;
			if (ImGui::BeginPopupModal("Unsaved changes found", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			{
				ImGui::Text("%s has an autosave newer than its file, from changes that were never saved.",
				            sceneName.empty() ? "The new scene" : sceneName.c_str());
				if (ImGui::Button("Restore them"))
				{
					(void)AcceptRecovery();
					ImGui::CloseCurrentPopup();
				}
				ImGui::SameLine();
				if (ImGui::Button("Throw them away"))
				{
					DeclineRecovery();
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndPopup();
			}
		}
		else if (dialog == Dialog::SavePrefab)
		{
			if (openDialog) ImGui::OpenPopup("Save prefab");
			openDialog = false;
			if (ImGui::BeginPopupModal("Save prefab", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			{
				ImGui::TextUnformatted("Saves the selected entity and everything under it.");
				if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
				const bool enter = ImGui::InputText("name", &prefabName, ImGuiInputTextFlags_EnterReturnsTrue);
				if (!message.empty()) ImGui::TextColored(ImVec4(1.0F, 0.6F, 0.3F, 1.0F), "%s", message.c_str());
				const bool save = ImGui::Button("Save") || enter;
				ImGui::SameLine();
				const bool cancel = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
				if (save && SavePrefabAs(prefabName))
				{
					dialog = Dialog::None;
					ImGui::CloseCurrentPopup();
				}
				if (cancel)
				{
					dialog = Dialog::None;
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndPopup();
			}
		}
		else if (dialog == Dialog::UpdateScenes)
		{
			if (openDialog) ImGui::OpenPopup("Update prefab copies");
			openDialog = false;
			if (ImGui::BeginPopupModal("Update prefab copies", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			{
				if (sceneUpdates.empty())
					ImGui::TextUnformatted("No other scene has prefab copies that are behind their prefab.");
				else
					ImGui::TextUnformatted("These scenes will be changed and saved:");
				for (const SceneFileUpdate& update : sceneUpdates)
					ImGui::BulletText("%s: %d to update, %d can't be (use Revert to prefab there)%s%s", update.file.c_str(),
					                  update.updated + update.partial, update.skipped,
					                  update.problem.empty() ? "" : " - ", update.problem.c_str());
				bool anything = false;
				for (const SceneFileUpdate& update : sceneUpdates)
					anything = anything || update.updated + update.partial > 0;
				const bool update = anything && ImGui::Button("Update");
				if (anything) ImGui::SameLine();
				const bool cancel = ImGui::Button(anything ? "Cancel" : "Close") || ImGui::IsKeyPressed(ImGuiKey_Escape);
				if (update)
				{
					const auto done = UpdateCopiesInSceneFiles(EnsureTypes(edit->world), config.sceneFolder,
					                                           PrefabsFolder(), sceneName, true);
					int saved = 0;
					int failed = 0;
					for (const SceneFileUpdate& item : done)
					{
						if (item.saveFailed)
							++failed;
						else if (item.updated + item.partial > 0)
							++saved;
					}
					Note("updated prefab copies in " + std::to_string(saved) + " scene(s)" +
					     (failed > 0 ? ", " + std::to_string(failed) + " could not be saved" : ""));
				}
				if (update || cancel)
				{
					dialog = Dialog::None;
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndPopup();
			}
		}
		else if (dialog == Dialog::SaveAs)
		{
			if (openDialog) ImGui::OpenPopup("Save scene as");
			openDialog = false;
			if (ImGui::BeginPopupModal("Save scene as", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			{
				if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
				const bool enter = ImGui::InputText("file name", &saveAsName, ImGuiInputTextFlags_EnterReturnsTrue);
				const bool save = ImGui::Button("Save") || enter;
				ImGui::SameLine();
				const bool cancel = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
				if (save && SaveSceneAs(saveAsName))
				{
					dialog = Dialog::None;
					ImGui::CloseCurrentPopup();
				}
				if (cancel)
				{
					dialog = Dialog::None;
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndPopup();
			}
		}
	}
} // namespace engine::editor
