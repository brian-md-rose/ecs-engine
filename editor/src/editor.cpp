#include "editor/editor.hpp"

#include <imgui.h>
#include <imgui_internal.h> // DockBuilder, the layout API that is not in the public header

#include <fstream>
#include <string>
#include <utility>

#include "core/version.hpp"

namespace engine::editor
{
	namespace
	{
		// True when the layout file exists and holds dock data, so a saved layout is kept rather than rebuilt.
		bool LayoutFileHasDocking(const std::filesystem::path& file)
		{
			if (file.empty()) return false;
			std::ifstream in(file);
			std::string line;
			while (std::getline(in, line))
				if (line.rfind("[Docking]", 0) == 0) return true;
			return false;
		}
	} // namespace

	Editor::Editor()
	{
		// The Overlay's own Panels and Debug menus are replaced by the editor's, which add Reset layout, the
		// ImGui demo and Help.
		overlay.SetBuiltInMenus(false);
		overlay.SetMenuBar([this] { DrawBuiltInMenus(); });
		overlay.SetHooks(
		    []
		    {
			    ImGuiIO& io = ImGui::GetIO();
			    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
			    io.ConfigDockingWithShift = false; // panels dock by dragging their title, no Shift needed
		    },
		    [this] { DrawDockSpace(); });
	}

	bool Editor::SetPanelDock(std::string_view name, DockArea area)
	{
		if (!overlay.HasPanel(name)) return false;
		docks[std::string(name)] = area;
		return true;
	}

	void Editor::Attach(const application::EditorSurface& surface)
	{
		if (overlay.IsAttached()) return;
		// A layout saved before docking existed (or none) has no dock data: start from the default arrangement.
		buildLayout = !LayoutFileHasDocking(layoutFile);
		overlay.Attach(surface);
	}

	void Editor::DrawBuiltInMenus()
	{
		if (ImGui::BeginMenu("Panels"))
		{
			overlay.DrawPanelMenuItems();
			if (overlay.HasAnyPanel()) ImGui::Separator();
			if (ImGui::MenuItem("Reset layout")) buildLayout = true;
			ImGui::MenuItem("ImGui demo", nullptr, &showImGuiDemo);
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("Help"))
		{
			ImGui::MenuItem("About", nullptr, &showAbout);
			ImGui::TextDisabled("F1 hides the editor");
			ImGui::EndMenu();
		}
	}

	void Editor::DrawDockSpace()
	{
		// The panels dock into this; its middle stays see-through, so the game (or a viewport-less overlay) shows
		// there.
		const ImGuiID dockSpaceId =
		    ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);
		if (buildLayout)
		{
			buildLayout = false;
			BuildDefaultLayout(dockSpaceId);
		}
		if (showAbout) DrawAbout();
		if (showImGuiDemo) ImGui::ShowDemoWindow(&showImGuiDemo);
	}

	void Editor::BuildDefaultLayout(unsigned int dockSpaceId)
	{
		// Left strip, right strip and a bottom strip under the middle; what is left is the center.
		const ImGuiViewport* const viewport = ImGui::GetMainViewport();
		ImGui::DockBuilderRemoveNode(dockSpaceId);
		ImGui::DockBuilderAddNode(dockSpaceId, static_cast<ImGuiDockNodeFlags>(ImGuiDockNodeFlags_DockSpace) |
		                                           ImGuiDockNodeFlags_PassthruCentralNode);
		ImGui::DockBuilderSetNodeSize(dockSpaceId, viewport->WorkSize);
		ImGuiID rest = dockSpaceId;
		const ImGuiID left = ImGui::DockBuilderSplitNode(rest, ImGuiDir_Left, 0.2F, nullptr, &rest);
		const ImGuiID right = ImGui::DockBuilderSplitNode(rest, ImGuiDir_Right, 0.28F, nullptr, &rest);
		const ImGuiID bottom = ImGui::DockBuilderSplitNode(rest, ImGuiDir_Down, 0.28F, nullptr, &rest);
		for (const auto& [name, area] : docks)
		{
			ImGuiID target = 0;
			if (area == DockArea::Center)
				target = rest;
			else if (area == DockArea::Left)
				target = left;
			else if (area == DockArea::Right)
				target = right;
			else if (area == DockArea::Bottom)
				target = bottom;
			if (target != 0) ImGui::DockBuilderDockWindow(name.c_str(), target);
		}
		ImGui::DockBuilderFinish(dockSpaceId);
	}

	void Editor::DrawAbout()
	{
		if (ImGui::Begin("About", &showAbout, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::Text("ecs-engine editor overlay");
			ImGui::Text("engine %s", kVersionString);
			ImGui::Text("Dear ImGui %s", ImGui::GetVersion());
			ImGui::Text("%.1f frames per second", static_cast<double>(ImGui::GetIO().Framerate));
		}
		ImGui::End();
	}
} // namespace engine::editor
