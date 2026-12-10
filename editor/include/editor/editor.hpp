#pragma once

#include <filesystem>
#include <map>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

#include "application/editorhost.hpp"
#include "devui/overlay.hpp"

namespace engine::editor
{
	// A Dear ImGui overlay drawn on top of a running game. Give it to Application::SetEditorHost. F1 shows
	// and hides it; while it is shown, the mouse and keyboard go to its windows when the pointer or focus is
	// over one, and to the game otherwise.
	//
	// It is a devui::Overlay (it owns one) plus what only an editor needs: a dock space with a default layout,
	// the Panels and Help menus, About and the ImGui demo. An application has one ImGui context, so it uses
	// either an Editor or a devui::Overlay as its EditorHost, never both. Give each its own layout file: the
	// Editor's holds dock data, which means nothing to a plain Overlay.
	//
	// Panels are functions that call ImGui; each gets its own window, listed in the Panels menu. Calls
	// happen once per frame, between the game's Render and the frame being presented.
	class Editor final : public application::EditorHost
	{
	public:
		using PanelFunction = std::function<void()>;

		Editor();
		~Editor() override = default;

		Editor(const Editor&) = delete;
		Editor& operator=(const Editor&) = delete;
		Editor(Editor&&) = delete;
		Editor& operator=(Editor&&) = delete;

		// Adds a window called name that calls draw each frame while it is open. Panels start closed.
		// A panel may add more panels while it draws.
		void AddPanel(std::string name, PanelFunction draw) { overlay.AddPanel(std::move(name), std::move(draw)); }

		// Content for the main menu bar, drawn before the built-in Panels and Help menus: bar adds menus and items
		// (inside the bar), and dialogs draws popups, called right after, outside the bar. Either may be empty.
		void SetMenuBar(std::function<void()> bar, std::function<void()> dialogs = {})
		{
			overlay.SetMenuBar(
			    [this, userBar = std::move(bar)]
			    {
				    if (userBar) userBar();
				    DrawBuiltInMenus();
			    },
			    std::move(dialogs));
		}

		// Where a panel sits in the default layout (used when there is no saved layout, and by Panels > Reset layout).
		// None, the default, leaves it floating.
		enum class DockArea
		{
			None,
			Center,
			Left,
			Right,
			Bottom
		};

		// Sets the default dock area of the panel called name; false when there is none.
		bool SetPanelDock(std::string_view name, DockArea area);

		// Opens or closes the panel called name; false when there is none.
		bool SetPanelOpen(std::string_view name, bool open) { return overlay.SetPanelOpen(name, open); }
		[[nodiscard]] bool IsPanelOpen(std::string_view name) const { return overlay.IsPanelOpen(name); }

		// The size the panel called name opens at the first time (a saved layout wins later); false when there is none.
		bool SetPanelSize(std::string_view name, float width, float height)
		{
			return overlay.SetPanelSize(name, width, height);
		}

		// Where Dear ImGui keeps the panels' positions and sizes between runs (an .ini file, written as they change
		// and read at the next start). Call before the editor is attached; empty, the default, keeps none.
		void SetLayoutFile(std::filesystem::path file)
		{
			layoutFile = file;
			overlay.SetLayoutFile(std::move(file));
		}

		[[nodiscard]] bool IsVisible() const noexcept { return overlay.IsVisible(); }
		void SetVisible(bool shown) noexcept { overlay.SetVisible(shown); }

		// While true, key presses go to the game as well as to the editor (a text box being typed in still keeps
		// its keys), and the editor's keyboard navigation is off. The standalone editor sets it while a game is
		// played and the Viewport has the pointer or focus; otherwise ImGui's navigation takes the arrow keys.
		void SetGameKeys(bool gameGetsKeys) noexcept { overlay.SetGameKeys(gameGetsKeys); }
		[[nodiscard]] bool GameKeys() const noexcept { return overlay.GameKeys(); }

		// EditorHost:
		void Attach(const application::EditorSurface& surface) override;
		void Detach() override { overlay.Detach(); }
		bool OnEvent(const void* sdlEvent) override { return overlay.OnEvent(sdlEvent); }
		void Draw() override { overlay.Draw(); }
		[[nodiscard]] bool WantsSystemCursor() const override { return overlay.WantsSystemCursor(); }

	private:
		void DrawBuiltInMenus();
		void DrawDockSpace();
		void DrawAbout();
		void BuildDefaultLayout(unsigned int dockSpaceId);

		devui::Overlay overlay;
		std::filesystem::path layoutFile;
		std::map<std::string, DockArea, std::less<>> docks; // by panel name, for the default layout
		bool showAbout = false;
		bool showImGuiDemo = false;
		bool buildLayout = false; // build the default layout on the next frame
	};
} // namespace engine::editor
