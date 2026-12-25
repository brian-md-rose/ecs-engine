#include "editor/buildsettings.hpp"

#include <algorithm>
#include <cctype>
#include <memory>
#include <optional>
#include <system_error>
#include <utility>

#include <SDL3/SDL_process.h>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include "core/assetpack.hpp"
#include "core/assetsource.hpp"
#include "core/log.hpp"
#include "core/version.hpp"

namespace engine::editor
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr const char* kManifestName = "build.json";
		constexpr const char* kPackName = "assets.pak"; // the game looks for this name next to its executable

		bool Contains(const std::vector<std::string>& list, const std::string& name)
		{
			return std::find(list.begin(), list.end(), name) != list.end();
		}

		fs::path Canonical(const fs::path& path)
		{
			std::error_code error;
			fs::path result = fs::weakly_canonical(path, error);
			return error ? path.lexically_normal() : result;
		}

		// Windows paths ignore case, so they are compared in lower case there.
		fs::path Fold(fs::path path)
		{
#ifdef _WIN32
			std::string text = path.generic_string();
			std::transform(text.begin(), text.end(), text.begin(), [](char c)
			{
				return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			});
			return fs::path(text);
#else
			return path;
#endif
		}

		// True if relative (below the assets folder) is a .json file directly in sceneRelative, the scene folder
		// as a path below the assets folder.
		bool IsPackagedScene(const fs::path& relative, const fs::path& sceneRelative)
		{
			return relative.extension() == ".json" && Fold(relative.parent_path()) == Fold(sceneRelative);
		}

		// True if inner is the same as outer or inside it.
		bool IsInside(const fs::path& inner, const fs::path& outer)
		{
			const fs::path relative = Fold(Canonical(inner)).lexically_relative(Fold(Canonical(outer)));
			if (relative.empty()) return false;
			return *relative.begin() != "..";
		}

		std::vector<std::string> SelectedSceneFiles(const BuildSettings& settings)
		{
			std::vector<std::string> names;
			names.reserve(settings.scenes.size());
			for (const std::string& scene : settings.scenes)
				names.push_back(scene + ".json");
			return names;
		}

		struct PanelState
		{
			BuildSettingsConfig config;
			BuildSettings settings;
			std::vector<std::string> available;
			std::string status;
			bool statusIsError = false;
			bool loaded = false;
			std::vector<std::string> problems; // cached: BuildProblems touches the disk
			double problemsChecked = -1.0;     // ImGui time of the last check; also redone after any edit
		};

		void Rescan(PanelState& state)
		{
			state.available = ListSceneNames(state.config.sceneFolder);
			// A scene that was deleted since is dropped, so the package never names a file that isn't there.
			std::erase_if(state.settings.scenes, [&](const std::string& name)
			{
				return !Contains(state.available, name);
			});
			if (!Contains(state.settings.scenes, state.settings.startupScene)) state.settings.startupScene.clear();
		}

		void Load(PanelState& state)
		{
			state.settings =
			    state.config.settingsFile.empty() ? BuildSettings{} : LoadBuildSettings(state.config.settingsFile);
			std::error_code exists;
			const bool fresh = state.config.settingsFile.empty() || !fs::exists(state.config.settingsFile, exists);
			if (state.settings.gameExe.empty()) state.settings.gameExe = state.config.defaultGameExe.string();
			if (state.settings.outputFolder.empty()) state.settings.outputFolder = state.config.defaultOutput.string();
			state.available = ListSceneNames(state.config.sceneFolder);
			if (fresh) state.settings.scenes = state.available; // first time: everything ships
			Rescan(state);
			state.loaded = true;
		}

		void Save(PanelState& state)
		{
			if (!state.config.settingsFile.empty()) SaveBuildSettings(state.config.settingsFile, state.settings);
		}

		void Report(PanelState& state, const PackageResult& result)
		{
			state.status = result.message;
			state.statusIsError = !result.ok;
			if (result.ok)
				core::LogInfo(result.message);
			else
				core::LogError("Build: " + result.message);
		}

		void Launch(PanelState& state, const PackageResult& result)
		{
			if (!result.ok) return;
			const std::string exe = result.exe.string();
			const char* const args[] = {exe.c_str(), nullptr};
			SDL_Process* process = SDL_CreateProcess(args, false);
			if (process == nullptr)
			{
				state.status = "Packaged, but the game did not start.";
				state.statusIsError = true;
				core::LogError("Build: could not start " + exe);
				return;
			}
			SDL_DestroyProcess(process); // the game runs on its own; the editor does not wait
		}

		void DrawBuildSettings(PanelState& state)
		{
			if (!state.loaded) Load(state);

			ImGui::TextUnformatted("Scenes");
			ImGui::SameLine();
			bool changed = false;
			if (ImGui::SmallButton("Rescan"))
			{
				Rescan(state);
				changed = true;
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("All"))
			{
				state.settings.scenes = state.available;
				changed = true;
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("None"))
			{
				state.settings.scenes.clear();
				state.settings.startupScene.clear();
				changed = true;
			}
			if (ImGui::BeginChild("buildscenes", ImVec2(0.0F, ImGui::GetTextLineHeightWithSpacing() * 8.0F),
			                      ImGuiChildFlags_Borders))
			{
				for (const std::string& name : state.available)
				{
					ImGui::PushID(name.c_str());
					bool picked = Contains(state.settings.scenes, name);
					if (ImGui::Checkbox("##pick", &picked))
					{
						changed = true;
						if (picked)
						{
							state.settings.scenes.push_back(name);
							std::sort(state.settings.scenes.begin(), state.settings.scenes.end());
						}
						else
						{
							std::erase(state.settings.scenes, name);
							if (state.settings.startupScene == name) state.settings.startupScene.clear();
						}
					}
					ImGui::SameLine();
					const bool startup = state.settings.startupScene == name;
					if (ImGui::Selectable(startup ? (name + "  (startup)").c_str() : name.c_str(), startup) && picked)
					{
						state.settings.startupScene = name;
						changed = true;
					}
					if (ImGui::IsItemHovered())
						ImGui::SetTooltip("Click to make this the startup scene (it must be ticked)");
					ImGui::PopID();
				}
			}
			ImGui::EndChild();
			ImGui::TextDisabled(
			    "The game also loads scenes by name (title, pause...); leave out only ones it never opens.");

			ImGui::InputText("Game exe", &state.settings.gameExe);
			changed |= ImGui::IsItemDeactivatedAfterEdit(); // saved when the box is left, not per key
			ImGui::InputText("Output folder", &state.settings.outputFolder);
			changed |= ImGui::IsItemDeactivatedAfterEdit();
			changed |= ImGui::Checkbox("Pack assets into assets.pak", &state.settings.packAssets);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("One file instead of an assets folder; the game reads it when it sits next to the exe");
			if (state.settings.packAssets)
			{
				changed |= ImGui::Checkbox("Encrypt assets.pak", &state.settings.encryptPack);
				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("Hides the file names and contents so the pack isn't readable in a text editor, and "
					                  "refuses a changed pack. Needs a key file (Generate key makes one).");
			}
			if (state.settings.packAssets && state.settings.encryptPack)
			{
				ImGui::InputText("Key file", &state.settings.keyFile);
				changed |= ImGui::IsItemDeactivatedAfterEdit();
				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("The game must be built with the same key (-DENGINE_PACK_KEY_FILE=<this file>). "
					                  "Keep it secret and out of git; lose it and the pack can't be remade.");
				ImGui::SameLine();
				ImGui::BeginDisabled(state.config.settingsFile.empty());
				if (ImGui::Button("Generate key"))
				{
					// Next to the editor's settings, outside the project, so it isn't committed by accident.
					const fs::path keyFile = state.config.settingsFile.parent_path() / "assets.packkey";
					std::string keyError;
					if (core::ReadPackKeyFile(keyFile, 1, keyError) || core::WritePackKeyFile(keyFile, keyError))
					{
						state.settings.keyFile = keyFile.string();
						changed = true;
					}
					else
						core::LogError("Could not make a key: " + keyError);
				}
				ImGui::EndDisabled();
				if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
					ImGui::SetTooltip("Makes a new random key next to the editor's settings and uses it (an existing "
					                  "assets.packkey there is used as it is).");
				int keyId = static_cast<int>(state.settings.keyId); // ids are kept within int's range (see LoadBuildSettings)
				if (ImGui::InputInt("Key id", &keyId)) state.settings.keyId = keyId < 1 ? 1U : static_cast<std::uint32_t>(keyId);
				changed |= ImGui::IsItemDeactivatedAfterEdit();
			}
			if (changed) Save(state);

			const double now = ImGui::GetTime();
			if (changed || state.problemsChecked < 0.0 || now - state.problemsChecked > 1.0)
			{
				state.problems = BuildProblems(state.settings, state.available);
				state.problemsChecked = now;
			}
			const std::vector<std::string>& problems = state.problems;
			for (const std::string& problem : problems)
				ImGui::TextColored(ImVec4(1.0F, 0.8F, 0.3F, 1.0F), "%s", problem.c_str());

			ImGui::BeginDisabled(!problems.empty());
			const bool package = ImGui::Button("Package");
			ImGui::SameLine();
			const bool packageAndRun = ImGui::Button("Package and run");
			ImGui::EndDisabled();
			if (package || packageAndRun)
			{
				Save(state);
				const PackageResult result = PackageGame(state.config, state.settings);
				Report(state, result);
				state.problemsChecked = -1.0;
				if (packageAndRun) Launch(state, result);
			}
			if (!state.status.empty())
			{
				const ImVec4 colour =
				    state.statusIsError ? ImVec4(1.0F, 0.4F, 0.4F, 1.0F) : ImVec4(0.5F, 0.9F, 0.5F, 1.0F);
				ImGui::TextColored(colour, "%s", state.status.c_str());
			}
		}
	} // namespace

	std::vector<std::string> ListSceneNames(const fs::path& folder)
	{
		std::vector<std::string> names;
		std::error_code error;
		for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
		{
			std::error_code entryError;
			if (it->is_regular_file(entryError) && it->path().extension() == ".json")
				names.push_back(it->path().stem().string());
		}
		std::sort(names.begin(), names.end());
		return names;
	}

	BuildSettings LoadBuildSettings(const fs::path& file)
	{
		BuildSettings settings;
		std::error_code error;
		if (!fs::exists(file, error)) return settings;
		const core::JsonResult parsed = core::LoadJson(file);
		if (!parsed.value || !parsed.value->IsObject())
		{
			core::LogWarning("Build settings " + file.string() + " could not be read; using the defaults.");
			return settings;
		}
		const core::JsonValue& root = *parsed.value;
		if (const core::JsonValue* scenes = root.Find("scenes"); scenes != nullptr && scenes->AsArray() != nullptr)
		{
			for (const core::JsonValue& item : *scenes->AsArray())
				if (const auto name = item.AsString()) settings.scenes.emplace_back(*name);
			std::sort(settings.scenes.begin(), settings.scenes.end());
		}
		const auto text = [&](const char* key) -> std::string
		{
			const core::JsonValue* value = root.Find(key);
			const auto string = value != nullptr ? value->AsString() : std::nullopt;
			return string ? std::string(*string) : std::string();
		};
		settings.startupScene = text("startupScene");
		settings.gameExe = text("gameExe");
		settings.outputFolder = text("outputFolder");
		if (const core::JsonValue* pack = root.Find("packAssets"); pack != nullptr && pack->AsBool())
			settings.packAssets = *pack->AsBool();
		if (const core::JsonValue* encrypt = root.Find("encryptPack"); encrypt != nullptr && encrypt->AsBool())
			settings.encryptPack = *encrypt->AsBool();
		settings.keyFile = text("keyFile");
		if (const core::JsonValue* id = root.Find("keyId"); id != nullptr && id->AsDouble())
		{
			const double number = *id->AsDouble();
			if (number >= 1.0 && number <= 2147483647.0) settings.keyId = static_cast<std::uint32_t>(number);
		}
		return settings;
	}

	bool SaveBuildSettings(const fs::path& file, const BuildSettings& settings)
	{
		core::JsonValue root = core::JsonValue::Object();
		core::JsonValue scenes = core::JsonValue::Array();
		for (const std::string& name : settings.scenes)
			scenes.Append(name);
		root.Set("scenes", std::move(scenes));
		root.Set("startupScene", settings.startupScene);
		// Paths with forward slashes only, so the file reads the same whichever way the dialog or the user wrote them
		// (Windows takes both).
		const auto slashes = [](std::string path)
		{
			std::replace(path.begin(), path.end(), '\\', '/');
			return path;
		};
		root.Set("gameExe", slashes(settings.gameExe));
		root.Set("outputFolder", slashes(settings.outputFolder));
		root.Set("packAssets", settings.packAssets);
		root.Set("encryptPack", settings.encryptPack);
		root.Set("keyFile", slashes(settings.keyFile));
		root.Set("keyId", static_cast<std::int64_t>(settings.keyId)); // a whole number, not 1.0
		return core::WriteJson(file, root);
	}

	std::vector<std::string> BuildProblems(const BuildSettings& settings,
	                                       const std::vector<std::string>& availableScenes)
	{
		std::vector<std::string> problems;
		if (settings.scenes.empty()) problems.emplace_back("Tick at least one scene.");
		for (const std::string& name : settings.scenes)
			if (!Contains(availableScenes, name)) problems.push_back("Scene " + name + " is not in the scenes folder.");
		if (!settings.startupScene.empty() && !Contains(settings.scenes, settings.startupScene))
			problems.push_back("The startup scene " + settings.startupScene + " is not ticked.");
		if (settings.gameExe.empty())
			problems.emplace_back("Give the game executable.");
		else
		{
			std::error_code error;
			if (!fs::is_regular_file(settings.gameExe, error)) problems.push_back("No such file: " + settings.gameExe);
		}
		if (settings.outputFolder.empty()) problems.emplace_back("Give an output folder.");
		if (settings.packAssets && settings.encryptPack)
		{
			std::error_code error;
			if (settings.keyFile.empty())
				problems.emplace_back("Encrypt assets.pak needs a key file: click Generate key, or untick Encrypt.");
			else if (!fs::is_regular_file(settings.keyFile, error))
				problems.push_back("No such key file: " + settings.keyFile);
			else
			{
				std::string keyError;
				if (!core::ReadPackKeyFile(fs::path(settings.keyFile), settings.keyId, keyError))
					problems.push_back(keyError);
			}
		}
		return problems;
	}

	core::JsonValue BuildManifest(const BuildSettingsConfig& config, const BuildSettings& settings,
	                              const std::vector<std::string>& files)
	{
		core::JsonValue root = core::JsonValue::Object();
		root.Set("game", config.gameName);
		root.Set("engineVersion", config.engineVersion.empty() ? std::string(kVersionString) : config.engineVersion);
		root.Set("startupScene", settings.startupScene);
		core::JsonValue scenes = core::JsonValue::Array();
		for (const std::string& name : settings.scenes)
			scenes.Append(name);
		root.Set("scenes", std::move(scenes));
		core::JsonValue list = core::JsonValue::Array();
		for (const std::string& file : files)
			list.Append(file);
		root.Set("files", std::move(list));
		return root;
	}

	PackageResult PackageGame(const BuildSettingsConfig& config, const BuildSettings& settings)
	{
		PackageResult result;
		const auto fail = [&](std::string message)
		{
			result.ok = false;
			result.message = std::move(message);
			return result;
		};

		const std::vector<std::string> problems = BuildProblems(settings, ListSceneNames(config.sceneFolder));
		if (!problems.empty()) return fail(problems.front());

		const fs::path output = settings.outputFolder;
		const fs::path exeSource = settings.gameExe;
		const fs::path packageAssets = output / "assets";
		const fs::path exeTarget = output / exeSource.filename();
		if (IsInside(packageAssets, config.assetFolder) || IsInside(config.assetFolder, packageAssets))
			return fail("The output folder would overwrite the game's own assets. Pick another folder.");
		{
			std::error_code same;
			if (fs::equivalent(exeTarget, exeSource, same) || Fold(Canonical(exeTarget)) == Fold(Canonical(exeSource)))
				return fail("The output folder is the executable's own folder. Pick another folder.");
		}

		// The scene folder as a path below the assets folder (usually "scenes"); the unpicked scenes in it are left
		// out.
		if (!IsInside(config.sceneFolder, config.assetFolder))
			return fail("The scenes folder is not inside the assets folder.");
		const fs::path assetRoot = Canonical(config.assetFolder);
		fs::path sceneRelative = Canonical(config.sceneFolder).lexically_relative(assetRoot);
		if (sceneRelative == ".") sceneRelative.clear(); // scenes directly in the assets folder
		// Checked before anything is deleted, so a bad source leaves the last package as it was.
		std::error_code error;
		if (!fs::is_directory(config.assetFolder, error))
			return fail("No such assets folder: " + config.assetFolder.string());
		// Only what an earlier package made (it has build.json) is replaced; someone else's assets are not deleted.
		const fs::path packFile = output / kPackName;
		if ((fs::exists(packageAssets, error) || fs::exists(packFile, error)) && !fs::exists(output / kManifestName, error))
			return fail(output.string() + " has " + (fs::exists(packFile, error) ? kPackName : "an assets folder") +
			            " that is not from a package. Pick another folder.");
		fs::create_directories(output, error);
		if (error) return fail("Could not make " + output.string() + ": " + error.message());
		// A marker first, so a package that fails part way is still seen as ours (and replaced) next time, and the
		// manifest of the last package never lists files that are gone.
		if (!core::WriteJson(output / kManifestName, core::JsonValue::Object().Set("incomplete", true)))
			return fail(std::string("Could not write ") + kManifestName);
		// Copying clears the old assets/ first, as it always has. Packing leaves the old assets.pak and assets/ alone
		// until the new pack is written (the write itself replaces the old file in one step), so a failed package
		// doesn't take the last good one with it.
		if (!settings.packAssets)
		{
			fs::remove_all(packageAssets, error);
			if (error) return fail("Could not clear " + packageAssets.string() + ": " + error.message());
		}

		std::vector<std::string> files;
		core::PackWriter pack;
		if (settings.packAssets && settings.encryptPack)
		{
			if (settings.keyFile.empty()) return fail("Encrypt assets.pak needs a key file. Generate one, or untick Encrypt.");
			std::string keyError;
			const std::optional<core::PackKey> key =
			    core::ReadPackKeyFile(fs::path(settings.keyFile), settings.keyId, keyError);
			if (!key) return fail(keyError);
			if (!pack.SetKey(*key)) return fail("The key id must be 1 or more.");
		}
		const core::LooseFolderSource disk; // the source assets are plain files, whatever the editor itself reads from
		const std::vector<std::string> sceneFiles = SelectedSceneFiles(settings);
		for (fs::recursive_directory_iterator it(assetRoot, error), end; !error && it != end; it.increment(error))
		{
			std::error_code entryError;
			if (!it->is_regular_file(entryError)) continue;
			const fs::path relative = it->path().lexically_relative(assetRoot);
			// Old versions of prefabs, kept by the editor so copies can be updated; the game never reads them.
			if (relative.generic_string().find("/.history/") != std::string::npos) continue;
			if (IsPackagedScene(relative, sceneRelative) && !Contains(sceneFiles, relative.filename().generic_string()))
				continue;
			if (settings.packAssets)
			{
				core::BytesResult read = disk.ReadBytes(it->path(), core::kNoByteLimit);
				if (!read.bytes) return fail("Could not read " + relative.generic_string() + ": " + read.error);
				const std::u8string packPath = relative.generic_u8string(); // UTF-8 whatever the system code page
				std::string addError;
				if (!pack.Add(std::string(reinterpret_cast<const char*>(packPath.data()), packPath.size()), *read.bytes,
				              addError))
					return fail(addError);
				continue;
			}
			const fs::path target = packageAssets / relative;
			fs::create_directories(target.parent_path(), entryError);
			if (entryError)
				return fail("Could not make " + target.parent_path().string() + ": " + entryError.message());
			fs::copy_file(it->path(), target, fs::copy_options::overwrite_existing, entryError);
			if (entryError) return fail("Could not copy " + relative.generic_string() + ": " + entryError.message());
			files.push_back("assets/" + relative.generic_string());
		}
		if (error) return fail("Could not read " + config.assetFolder.string() + ": " + error.message());

		// Whichever form the last package had, the other is gone: the game prefers assets.pak when it finds one.
		if (settings.packAssets)
		{
			std::string packError;
			if (!pack.WriteFile(packFile, packError)) return fail("Could not write " + packFile.string() + ": " + packError);
			files.emplace_back(kPackName);
			fs::remove_all(packageAssets, error);
			if (error) return fail("Could not clear " + packageAssets.string() + ": " + error.message());
		}
		else
		{
			fs::remove(packFile, error);
			if (error) return fail("Could not clear " + packFile.string() + ": " + error.message());
		}

		fs::copy_file(exeSource, exeTarget, fs::copy_options::overwrite_existing, error);
		if (error) return fail("Could not copy " + exeSource.string() + ": " + error.message());
		files.push_back(exeSource.filename().generic_string());
		std::sort(files.begin(), files.end());

		std::vector<std::string> manifestFiles = files;
		manifestFiles.emplace_back(kManifestName);
		std::sort(manifestFiles.begin(), manifestFiles.end());
		if (!core::WriteJson(output / kManifestName, BuildManifest(config, settings, manifestFiles)))
			return fail(std::string("Could not write ") + kManifestName);

		result.ok = true;
		result.files = manifestFiles.size();
		result.exe = exeTarget;
		result.message = "Packaged " + std::to_string(result.files) + " files to " + output.string();
		return result;
	}

	void AddBuildSettingsPanel(Editor& editor, BuildSettingsConfig config)
	{
		auto state = std::make_shared<PanelState>();
		state->config = std::move(config);
		editor.AddPanel("Build settings", [state]
		{
			DrawBuildSettings(*state);
		});
		editor.SetPanelSize("Build settings", 460.0F, 420.0F);
	}
} // namespace engine::editor
