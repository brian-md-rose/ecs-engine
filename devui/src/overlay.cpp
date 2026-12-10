#include "devui/overlay.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <imgui_internal.h> // ImGuiSettingsHandler, for the open-panels section of the layout file

#include <cstddef>
#include <utility>

namespace engine::devui
{
	namespace
	{
		constexpr SDL_Scancode kToggleKey = SDL_SCANCODE_F1;

		bool IsMouseEvent(Uint32 type)
		{
			return type == SDL_EVENT_MOUSE_MOTION || type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
			       type == SDL_EVENT_MOUSE_BUTTON_UP || type == SDL_EVENT_MOUSE_WHEEL;
		}

		bool IsKeyboardEvent(Uint32 type)
		{
			return type == SDL_EVENT_KEY_DOWN || type == SDL_EVENT_KEY_UP || type == SDL_EVENT_TEXT_INPUT;
		}
	} // namespace

	Overlay::Overlay() = default;

	Overlay::~Overlay()
	{
		if (attached) Detach();
	}

	void Overlay::AddPanel(std::string name, PanelFunction draw)
	{
		panels.push_back({std::move(name), std::move(draw), false, 0, 0});
	}

	bool Overlay::IsPanelOpen(std::string_view name) const
	{
		for (const Panel& panel : panels)
			if (panel.name == name) return panel.open;
		return false;
	}

	bool Overlay::SetPanelOpen(std::string_view name, bool open)
	{
		for (Panel& panel : panels)
		{
			if (panel.name != name) continue;
			panel.open = open;
			return true;
		}
		return false;
	}

	bool Overlay::SetPanelSize(std::string_view name, float width, float height)
	{
		for (Panel& panel : panels)
		{
			if (panel.name != name) continue;
			panel.width = width;
			panel.height = height;
			return true;
		}
		return false;
	}

	bool Overlay::HasPanel(std::string_view name) const
	{
		for (const Panel& panel : panels)
			if (panel.name == name) return true;
		return false;
	}

	void Overlay::ForEachPanel(const std::function<void(std::string_view name)>& visit) const
	{
		for (const Panel& panel : panels)
			visit(panel.name);
	}

	void Overlay::AddOverlayWindow(std::string name, PanelFunction draw, bool on)
	{
		overlayWindows.push_back({std::move(name), std::move(draw), on});
	}

	bool Overlay::SetOverlayWindowOn(std::string_view name, bool on)
	{
		for (OverlayWindow& window : overlayWindows)
		{
			if (window.name != name) continue;
			window.on = on;
			return true;
		}
		return false;
	}

	bool Overlay::IsOverlayWindowOn(std::string_view name) const
	{
		for (const OverlayWindow& window : overlayWindows)
			if (window.name == name) return window.on;
		return false;
	}

	bool Overlay::AnyOverlayWindowOn() const
	{
		for (const OverlayWindow& window : overlayWindows)
			if (window.on) return true;
		return false;
	}

	void Overlay::DrawPanelMenuItems()
	{
		for (Panel& panel : panels)
			ImGui::MenuItem(panel.name.c_str(), nullptr, &panel.open);
	}

	void Overlay::DrawOverlayWindowMenuItems()
	{
		for (OverlayWindow& window : overlayWindows)
			ImGui::MenuItem(window.name.c_str(), nullptr, &window.on);
	}

	void Overlay::Attach(const application::EditorSurface& surface)
	{
		if (attached) return;
		SDL_Window* const window = static_cast<SDL_Window*>(surface.window);
		SDL_Renderer* const sdlRenderer = static_cast<SDL_Renderer*>(surface.renderer);
		if (window == nullptr || sdlRenderer == nullptr) return;

		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		lastPanelState.clear();
		RegisterPanelSettings();
		ImGuiIO& io = ImGui::GetIO();
		// No imgui.ini next to wherever the game was started from; a layout file only where the game says.
		layoutFileText = layoutFile.string();
		io.IniFilename = layoutFileText.empty() ? nullptr : layoutFileText.c_str();
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
		if (contextSetup) contextSetup();
		ImGui::StyleColorsDark();
		if (!ImGui_ImplSDL3_InitForSDLRenderer(window, sdlRenderer))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "the overlay's SDL backend failed to start");
			ImGui::DestroyContext();
			return;
		}
		if (!ImGui_ImplSDLRenderer3_Init(sdlRenderer))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "the overlay's renderer backend failed to start");
			ImGui_ImplSDL3_Shutdown();
			ImGui::DestroyContext();
			return;
		}
		renderer = sdlRenderer;
		attached = true;
	}

	void Overlay::Detach()
	{
		if (!attached) return;
		ImGui_ImplSDLRenderer3_Shutdown();
		ImGui_ImplSDL3_Shutdown();
		ImGui::DestroyContext();
		renderer = nullptr;
		attached = false;
	}

	bool Overlay::OnEvent(const void* sdlEvent)
	{
		if (!attached || sdlEvent == nullptr) return false;
		const SDL_Event& event = *static_cast<const SDL_Event*>(sdlEvent);

		if ((event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) && event.key.scancode == kToggleKey)
		{
			if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) visible = !visible;
			return true; // both halves of the press, so the game never sees a lone release
		}
		if (!visible) return false;

		ImGui_ImplSDL3_ProcessEvent(&event);
		const ImGuiIO& io = ImGui::GetIO();
		// Releases always reach the game too, so a key or button it saw go down is never left held when the
		// overlay takes the release. A release for a press it never saw is harmless to it.
		if (event.type == SDL_EVENT_KEY_UP || event.type == SDL_EVENT_MOUSE_BUTTON_UP) return false;
		if (IsMouseEvent(event.type)) return io.WantCaptureMouse;
		if (IsKeyboardEvent(event.type))
		{
			// The game is being played with the pointer over its picture: it gets the keys, unless a text box wants
			// them.
			if (gameKeys && !io.WantTextInput) return false;
			return io.WantCaptureKeyboard;
		}
		return false; // quit, window and controller events always reach the game
	}

	void Overlay::Draw()
	{
		if (!attached) return;
		if (!visible && !AnyOverlayWindowOn()) return;
		SDL_Renderer* const sdlRenderer = static_cast<SDL_Renderer*>(renderer);

		// The game draws in a logical size, scaled and letterboxed to the window. The overlay draws in real window
		// pixels (and gets the events in them), so its text stays sharp whatever the game's size is.
		int logicalWidth = 0;
		int logicalHeight = 0;
		SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
		SDL_GetRenderLogicalPresentation(sdlRenderer, &logicalWidth, &logicalHeight, &mode);
		SDL_SetRenderLogicalPresentation(sdlRenderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);

		ImGui_ImplSDLRenderer3_NewFrame();
		ImGui_ImplSDL3_NewFrame();
		ImGui::NewFrame();
		if (visible) DrawShownUi();
		DrawOverlayWindows();
		ImGui::Render();
		ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), sdlRenderer);

		SDL_SetRenderLogicalPresentation(sdlRenderer, logicalWidth, logicalHeight, mode);
	}

	void Overlay::DrawShownUi()
	{
		if (ImGui::BeginMainMenuBar())
		{
			if (menuBar) menuBar();
			if (builtInMenus)
			{
				if (ImGui::BeginMenu("Panels"))
				{
					DrawPanelMenuItems();
					ImGui::EndMenu();
				}
				if (!overlayWindows.empty() && ImGui::BeginMenu("Debug"))
				{
					DrawOverlayWindowMenuItems();
					ImGui::EndMenu();
				}
			}
			ImGui::EndMainMenuBar();
		}
		if (menuDialogs) menuDialogs();
		if (beforePanelsHook) beforePanelsHook();

		// By index, since a panel may add panels (the deque keeps the ones already there in place).
		for (std::size_t i = 0; i < panels.size(); ++i)
		{
			if (!panels[i].open) continue;
			if (panels[i].width > 0)
				ImGui::SetNextWindowSize(ImVec2(panels[i].width, panels[i].height), ImGuiCond_FirstUseEver);
			if (ImGui::Begin(panels[i].name.c_str(), &panels[i].open)) panels[i].draw();
			ImGui::End();
		}
		MarkLayoutDirtyIfPanelsChanged();
	}

	void Overlay::DrawOverlayWindows()
	{
		for (std::size_t i = 0; i < overlayWindows.size(); ++i)
		{
			if (!overlayWindows[i].on) continue;
			// With the overlay hidden the window takes no input (the events are not fed to ImGui then), so it
			// is a plain readout; shown, it can be moved and closed. ImGui remembers its position in the layout file.
			const ImGuiWindowFlags flags = visible ? ImGuiWindowFlags_AlwaysAutoResize
			                                       : (ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs);
			if (ImGui::Begin(overlayWindows[i].name.c_str(), visible ? &overlayWindows[i].on : nullptr, flags))
				overlayWindows[i].draw();
			ImGui::End();
		}
	}
} // namespace engine::devui

namespace engine::devui
{
	// Which panels are open is saved in the same ini file as the window positions and sizes, in a
	// [devui][Panels] section with one "Name=0/1" line per panel.
	void Overlay::RegisterPanelSettings()
	{
		ImGuiSettingsHandler handler;
		handler.TypeName = "devui";
		handler.TypeHash = ImHashStr("devui");
		handler.UserData = this;
		handler.ReadOpenFn = [](ImGuiContext*, ImGuiSettingsHandler*, const char*) -> void*
		{
			return reinterpret_cast<void*>(1);
		};
		handler.ReadLineFn = [](ImGuiContext*, ImGuiSettingsHandler* h, void*, const char* line)
		{
			Overlay& self = *static_cast<Overlay*>(h->UserData);
			const std::string_view text(line);
			const std::size_t eq = text.rfind('=');
			if (eq == std::string_view::npos || eq + 1 >= text.size()) return;
			const std::string_view name = text.substr(0, eq);
			const bool open = text[eq + 1] == '1';
			for (Panel& panel : self.panels)
				if (panel.name == name) panel.open = open;
		};
		handler.WriteAllFn = [](ImGuiContext*, ImGuiSettingsHandler* h, ImGuiTextBuffer* out)
		{
			const Overlay& self = *static_cast<const Overlay*>(h->UserData);
			out->appendf("[devui][Panels]\n");
			for (const Panel& panel : self.panels)
				out->appendf("%s=%d\n", panel.name.c_str(), panel.open ? 1 : 0);
			out->append("\n");
		};
		ImGui::AddSettingsHandler(&handler);
	}

	void Overlay::MarkLayoutDirtyIfPanelsChanged()
	{
		std::string state;
		for (const Panel& panel : panels)
			state += panel.open ? '1' : '0';
		if (state == lastPanelState) return;
		if (!lastPanelState.empty()) ImGui::MarkIniSettingsDirty();
		lastPanelState = std::move(state);
	}
} // namespace engine::devui
