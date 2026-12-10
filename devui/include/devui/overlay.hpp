#pragma once

#include <deque>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

#include "application/editorhost.hpp"

namespace engine::devui
{
	// A Dear ImGui host for a running game, without the editor (docs/devui.md). Give it to
	// Application::SetEditorHost. F1 shows and hides the overlay; while it is shown, the mouse and keyboard go
	// to its windows when the pointer or focus is over one, and to the game otherwise.
	//
	// Panels are functions that call ImGui; each gets its own floating window, listed in the Panels menu.
	// Overlay windows (AddOverlayWindow) are drawn every frame, even while the overlay is hidden, for a
	// performance readout or a debug line that should stay on screen.
	//
	// An application has one ImGui context, so it uses either a devui::Overlay or an editor::Editor as its
	// EditorHost, never both. (The Editor owns an Overlay inside.)
	class Overlay : public application::EditorHost
	{
	public:
		using PanelFunction = std::function<void()>;

		Overlay();
		~Overlay() override;

		Overlay(const Overlay&) = delete;
		Overlay& operator=(const Overlay&) = delete;
		Overlay(Overlay&&) = delete;
		Overlay& operator=(Overlay&&) = delete;

		// Adds a window called name that calls draw each frame while it is open. Panels start closed.
		// A panel may add more panels while it draws.
		void AddPanel(std::string name, PanelFunction draw);

		// Opens or closes the panel called name; false when there is none.
		bool SetPanelOpen(std::string_view name, bool open);
		[[nodiscard]] bool IsPanelOpen(std::string_view name) const;

		// The size the panel called name opens at the first time (a saved layout wins later); false when there is none.
		bool SetPanelSize(std::string_view name, float width, float height);

		[[nodiscard]] bool HasPanel(std::string_view name) const;
		[[nodiscard]] bool HasAnyPanel() const noexcept { return !panels.empty(); }

		// Calls visit with the name of each panel, in the order they were added.
		void ForEachPanel(const std::function<void(std::string_view name)>& visit) const;

		// Adds a window called name that calls draw every frame while it is on, whether or not the overlay is
		// shown. It starts on. Its on/off switch is in the Debug menu while the overlay is shown. The window
		// is drawn inside an ImGui window the overlay creates, so draw only needs to emit the contents.
		void AddOverlayWindow(std::string name, PanelFunction draw, bool on = true);

		// Switches the overlay window called name on or off; false when there is none.
		bool SetOverlayWindowOn(std::string_view name, bool on);

		[[nodiscard]] bool IsOverlayWindowOn(std::string_view name) const;

		// Content for the main menu bar, drawn before the built-in Panels and Debug menus: bar adds menus and items
		// (inside the bar), and dialogs draws popups, called right after, outside the bar. Either may be empty.
		void SetMenuBar(std::function<void()> bar, std::function<void()> dialogs = {})
		{
			menuBar = std::move(bar);
			menuDialogs = std::move(dialogs);
		}

		// Turns the built-in Panels and Debug menus off, for a host that draws the same items in its own menus
		// with DrawPanelMenuItems and DrawOverlayWindowMenuItems. On by default.
		void SetBuiltInMenus(bool shown) noexcept { builtInMenus = shown; }

		// One menu item per panel, and per overlay window; call these inside a BeginMenu.
		void DrawPanelMenuItems();
		void DrawOverlayWindowMenuItems();

		// Hooks for a host built on the overlay (the editor). setup is called once after the ImGui context is
		// created and before its backends start, to set io flags. beforePanels is called in each shown frame
		// after the menu bar and before the panels, to draw things the panels dock into.
		void SetHooks(std::function<void()> setup, std::function<void()> beforePanels)
		{
			contextSetup = std::move(setup);
			beforePanelsHook = std::move(beforePanels);
		}

		// Where Dear ImGui keeps the windows' positions and sizes between runs (an .ini file, written as they
		// change and read at the next start). Call before the overlay is attached; empty, the default, keeps none.
		// Give a game that switches between the editor and devui a file for each: dock data is meaningless
		// to devui.
		void SetLayoutFile(std::filesystem::path file) { layoutFile = std::move(file); }
		[[nodiscard]] const std::filesystem::path& LayoutFile() const noexcept { return layoutFile; }

		[[nodiscard]] bool IsVisible() const noexcept { return visible; }
		void SetVisible(bool shown) noexcept { visible = shown; }

		// While true, key presses go to the game as well as to the overlay (a text box being typed in still keeps
		// its keys). The standalone editor sets it while a game is played and the Viewport has the pointer or focus.
		void SetGameKeys(bool gameGetsKeys) noexcept { gameKeys = gameGetsKeys; }
		[[nodiscard]] bool GameKeys() const noexcept { return gameKeys; }

		[[nodiscard]] bool IsAttached() const noexcept { return attached; }

		// EditorHost:
		void Attach(const application::EditorSurface& surface) override;
		void Detach() override;
		bool OnEvent(const void* sdlEvent) override;
		void Draw() override;
		[[nodiscard]] bool WantsSystemCursor() const override { return attached && visible; }

	private:
		struct Panel
		{
			std::string name;
			PanelFunction draw;
			bool open = false;
			float width = 0;
			float height = 0;
		};

		struct OverlayWindow
		{
			std::string name;
			PanelFunction draw;
			bool on = true;
		};

		[[nodiscard]] bool AnyOverlayWindowOn() const;
		void RegisterPanelSettings();
		void MarkLayoutDirtyIfPanelsChanged();
		void DrawShownUi();
		void DrawOverlayWindows();

		void* renderer = nullptr;         // the SDL_Renderer*, kept for Draw
		std::filesystem::path layoutFile; // kept alive for ImGuiIO::IniFilename
		std::string layoutFileText;
		std::string lastPanelState;
		bool attached = false;
		bool visible = false;
		bool gameKeys = false;
		bool builtInMenus = true;
		std::function<void()> menuBar;
		std::function<void()> menuDialogs;
		std::function<void()> contextSetup;
		std::function<void()> beforePanelsHook;
		std::deque<Panel> panels; // a deque, so a panel adding a panel does not move the one drawing
		std::deque<OverlayWindow> overlayWindows;
	};
} // namespace engine::devui
