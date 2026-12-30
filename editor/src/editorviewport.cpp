// EditorGame: the Viewport panel (picking, gizmos, drag, zoom and pan).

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

	void EditorGame::DrawViewport()
	{
		// Playing over this view: the game has its mouse. With the Game panel shown the game is there instead, and this
		// view stays the scene.
		const bool playing = play != nullptr && !split;
		if (targetHandle == nullptr || target == graphics::kNoTexture)
		{
			ImGui::TextDisabled("The game has not drawn a picture yet.");
			return;
		}
		if (ImGui::Button("Reset view")) view = ViewTransform{};
		ImGui::SameLine();
		ImGui::Text(playing ? "%.0f%%   the game has the mouse; hold Ctrl to zoom and pan"
		                 : "%.0f%%   wheel zooms, middle or right drag pans, click selects",
		            static_cast<double>(view.zoom) * 100.0);

		if (Editing())
		{
			ImGui::SameLine();
			const std::array<std::pair<const char*, GizmoTool>, 3> tools{
			    {{"Move", GizmoTool::Translate}, {"Rotate", GizmoTool::Rotate}, {"Scale", GizmoTool::Scale}}};
			for (const auto& [label, which] : tools)
			{
				if (ImGui::RadioButton(label, gizmoTool == which)) gizmoTool = which;
				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("The gizmo on the selection: W moves, E rotates, R scales (Viewport focused).");
				ImGui::SameLine();
			}
			ImGui::Checkbox("Snap", &snapToGrid);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip(
				    "Dragging and nudging land on multiples of the grid size; rotating on 15 degrees and\n"
				    "scaling on 0.25.\nHold Ctrl while dragging to flip it; Shift keeps one axis.");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(56.0F);
			ImGui::InputInt("grid", &snapSize, 0);
			snapSize = std::clamp(snapSize, 1, 256);
			ImGui::SameLine();
			ImGui::Checkbox("Gizmos", &showGizmos);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Show the gizmo on the selection.");
			ImGui::SameLine();
			ImGui::Checkbox("Grid lines", &showSnapGrid);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Draw a line at every grid size over the scene.");
			// The scene's tile size, when it has a grid (a maze or tile map): one click makes it the snap size.
			if (config.gridTool.grid)
			{
				if (const std::optional<GridInfo> cells = config.gridTool.grid(edit->world))
				{
					const int tile = static_cast<int>(std::lround(cells->cellWidth));
					ImGui::SameLine();
					if (ImGui::Button("Tile size")) snapSize = std::clamp(tile, 1, 256);
					if (ImGui::IsItemHovered())
						ImGui::SetTooltip("Set the grid size to this scene's tile size (%d).", tile);
				}
			}
			ImGui::SameLine();
			ImGui::TextDisabled("screen %dx%d", targetWidth, targetHeight);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("The game's logical screen: the picture below is exactly this size at 100%%.");
		}
		// The grid tool's palette, when the scene being edited has a grid (a maze).
		std::optional<GridInfo> grid;
		if (Editing() && config.gridTool.grid) grid = config.gridTool.grid(edit->world);
		if (grid)
		{
			const GridTool& tool = config.gridTool;
			if (ImGui::RadioButton("Select", brush == kBrushSelect)) brush = kBrushSelect;
			const std::vector<std::string> palette = PaletteOf(tool, edit->world);
			for (std::size_t i = 0; i < palette.size(); ++i)
			{
				ImGui::SameLine();
				if (ImGui::RadioButton(palette[i].c_str(), brush == static_cast<int>(i)))
					brush = static_cast<int>(i);
			}
			ImGui::SameLine();
			if (ImGui::RadioButton("Erase", brush == kBrushErase)) brush = kBrushErase;
			if (tool.kindAt)
			{
				ImGui::SameLine();
				if (ImGui::RadioButton("Copy", brush == kBrushCopy)) brush = kBrushCopy;
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Drag over cells to copy them as a stamp.");
				ImGui::SameLine();
				if (ImGui::RadioButton("Stamp", brush == kBrushStamp)) brush = kBrushStamp;
				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("Click to put the copied cells down (top-left at the pointer).");
			}
			if (brush >= 0 || brush == kBrushErase)
			{
				const std::array<std::pair<const char*, GridShape>, 5> shapes{{{"Freehand", GridShape::Freehand},
				                                                               {"Line", GridShape::Line},
				                                                               {"Rectangle", GridShape::Rectangle},
				                                                               {"Filled", GridShape::FilledRectangle},
				                                                               {"Fill", GridShape::Fill}}};
				for (const auto& [label, which] : shapes)
				{
					if (which == GridShape::Fill && !tool.kindAt) continue;
					if (ImGui::RadioButton(label, gridShape == which)) gridShape = which;
					ImGui::SameLine();
				}
				ImGui::NewLine();
			}
			if (tool.layers && tool.selectLayer && tool.selectedLayer)
			{
				const std::vector<std::string> names = tool.layers(edit->world);
				if (names.size() >= 2)
				{
					const std::size_t current = tool.selectedLayer(edit->world);
					ImGui::SetNextItemWidth(160.0F);
					if (ImGui::BeginCombo("Layer", current < names.size() ? names[current].c_str() : ""))
					{
						for (std::size_t i = 0; i < names.size(); ++i)
							if (ImGui::Selectable(names[i].c_str(), i == current)) tool.selectLayer(edit->world, i);
						ImGui::EndCombo();
					}
				}
			}
			overlayOn.resize(tool.overlays.size(), 0);
			for (std::size_t i = 0; i < tool.overlays.size(); ++i)
			{
				ImGui::SameLine();
				bool on = overlayOn[i] != 0;
				if (ImGui::Checkbox(tool.overlays[i].name.c_str(), &on)) overlayOn[i] = on ? 1 : 0;
			}
			if (tool.problems)
			{
				if (problemsStale)
				{
					gridProblems = tool.problems(edit->world);
					problemsStale = false;
				}
				const std::string& problems = gridProblems;
				if (!problems.empty()) ImGui::TextColored(ImVec4(1.0F, 0.6F, 0.3F, 1.0F), "%s", problems.c_str());
			}
		}
		else
		{
			brush = kBrushSelect;
		}
		const bool painting = grid && brush != kBrushSelect;

		ImVec2 size = ImGui::GetContentRegionAvail();
		size.x = std::max(size.x, 16.0F);
		size.y = std::max(size.y, 16.0F);
		ImGui::InvisibleButton("##viewport", size, ImGuiButtonFlags_MouseButtonLeft);
		const bool hovered = ImGui::IsItemHovered();
		viewportActive = hovered || ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		const ImVec2 min = ImGui::GetItemRectMin();
		const ImVec2 max = ImGui::GetItemRectMax();
		const graphics::Position origin{min.x, min.y};
		const ImGuiIO& io = ImGui::GetIO();
		if (Editing()) TakeAssetDrop(origin);

		// While playing, the game gets the wheel and the buttons; hold Ctrl to zoom and pan the view instead.
		const bool viewKeys = !playing || io.KeyCtrl;
		if (hovered && viewKeys && io.MouseWheel != 0.0F)
			view.ZoomAt(std::pow(1.15F, io.MouseWheel), {io.MousePos.x, io.MousePos.y}, origin);
		if (hovered && viewKeys &&
		    (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0F) ||
		     ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0F)))
		{
			view.panX += io.MouseDelta.x;
			view.panY += io.MouseDelta.y;
		}

		if (playing)
		{
			PointerSample sample;
			sample.window = {io.MousePos.x, io.MousePos.y};
			sample.hovered = hovered && !io.KeyCtrl;
			for (std::size_t i = 0; i < sample.down.size(); ++i)
				sample.down[i] = ImGui::IsMouseDown(static_cast<int>(i));
			sample.wheel = io.MouseWheel;
			playMouse.Feed(sample, view, origin, targetWidth, targetHeight);
			mouseFed = true;
		}

		ImDrawList* const draw = ImGui::GetWindowDrawList();
		draw->PushClipRect(min, max, true);
		draw->AddRectFilled(min, max, IM_COL32(20, 20, 24, 255));
		const graphics::Position topLeft = view.ToWindow({0, 0}, origin);
		const graphics::Position bottomRight =
		    view.ToWindow({static_cast<float>(targetWidth), static_cast<float>(targetHeight)}, origin);
		draw->AddImage(ImTextureRef(reinterpret_cast<ImTextureID>(targetHandle)), ImVec2(topLeft.x, topLeft.y),
		               ImVec2(bottomRight.x, bottomRight.y));
		draw->AddRect(ImVec2(topLeft.x, topLeft.y), ImVec2(bottomRight.x, bottomRight.y), IM_COL32(90, 90, 100, 255));

		ecs::World& world = CurrentWorld();
		const graphics::Camera camera = CurrentCamera();
		if (showSnapGrid && snapSize > 0 && !playing)
		{
			// A line at every grid size in world units, as far as the picture shows (not when they would be a haze).
			const auto cell = static_cast<float>(snapSize);
			const auto zoom = static_cast<float>(camera.EffectiveZoom());
			if (cell * zoom * view.zoom >= 4.0F)
			{
				const graphics::Position shown = camera.ViewSize();
				const ImU32 lines = IM_COL32(255, 255, 255, 28);
				for (float x = std::floor(camera.position.x / cell) * cell; x <= camera.position.x + shown.x; x += cell)
				{
					const graphics::Position top = view.ToWindow(camera.WorldToScreen({x, camera.position.y}), origin);
					draw->AddLine(ImVec2(top.x, topLeft.y), ImVec2(top.x, bottomRight.y), lines);
				}
				for (float y = std::floor(camera.position.y / cell) * cell; y <= camera.position.y + shown.y; y += cell)
				{
					const graphics::Position left = view.ToWindow(camera.WorldToScreen({camera.position.x, y}), origin);
					draw->AddLine(ImVec2(topLeft.x, left.y), ImVec2(bottomRight.x, left.y), lines);
				}
			}
		}
		// The translate gizmo sits at the middle of the selection (window pixels). A press on one of its handles moves
		// the selection along that axis, or freely from the square; it goes first, so it wins over picking.
		const auto gizmoPivot = [&]() -> std::optional<graphics::Position>
		{
			if (!showGizmos || !Editing() || painting) return std::nullopt;
			const auto centre = SelectionCentre(world.registry, SelectionRoots(world.registry, *panels), camera);
			if (!centre) return std::nullopt;
			return view.ToWindow(*centre, origin);
		};
		// The rotate and scale gizmos follow the turn of the entity the Inspector shows, so a turned entity's axes lie
		// along its own.
		float gizmoRotation = 0;
		if (const auto* shown = world.registry.TryGetComponent<graphics::Transform>(panels->selected))
			gizmoRotation = shown->rotation;
		// Everything a drag from here puts back: where each selected entity is, and how it is turned and stretched.
		const auto grabSelection = [&]
		{
			dragged.clear();
			for (const ecs::Entity entity : SelectionRoots(world.registry, *panels))
			{
				if (IsLocked(world.registry, entity)) continue; // a locked entity stays where it is
				if (const auto at = MovablePosition(world.registry, entity))
					dragged.push_back({entity, *at, MovableRotation(world.registry, entity).value_or(0.0F),
					                   MovableScale(world.registry, entity).value_or(graphics::Scale{})});
			}
			dragPixels = {};
			dragWindow = {};
			dragDegrees = 0;
		};
		gizmoHover = GizmoHandle::None;
		if (const auto pivot = gizmoPivot(); pivot && hovered)
		{
			const graphics::Position mouse{io.MousePos.x, io.MousePos.y};
			if (gizmoTool == GizmoTool::Rotate)
				gizmoHover = PickRotateGizmo(*pivot, mouse);
			else
				gizmoHover = PickGizmo(*pivot, mouse, {}, gizmoTool == GizmoTool::Scale ? gizmoRotation : 0.0F);
		}
		if (Editing() && !painting && gizmoHover != GizmoHandle::None && ImGui::IsItemClicked(ImGuiMouseButton_Left))
		{
			boxStart.reset();
			gizmoHandle = gizmoHover;
			movingSelected = true;
			collapseTo = ecs::Entity::Null;
			grabSelection();
		}
		// Press selects what is under the pointer; dragging from there moves it (and the rest of the selection it is
		// part of), so no separate handle is needed. Ctrl or Shift adds to the selection or takes the entity out of it.
		// A press on empty space starts a box: what it covers when released is selected (added to the selection with
		// Ctrl or Shift).
		if (Editing() && !painting && gizmoHover == GizmoHandle::None && ImGui::IsItemClicked(ImGuiMouseButton_Left))
		{
			const graphics::Position picture = view.ToPicture({io.MousePos.x, io.MousePos.y}, origin);
			const ecs::Entity picked = PickEntity(world.registry, camera, picture);
			const bool add = io.KeyCtrl || io.KeyShift;
			boxStart.reset();
			movingSelected = false;
			if (add && !picked.IsNull())
				panels->Toggle(picked);
			else if (!picked.IsNull() && !panels->IsSelected(picked))
				panels->Select(picked);
			else if (picked.IsNull())
			{
				boxStart = picture;
				boxBase = add ? panels->All() : std::vector<ecs::Entity>{};
				if (!add) panels->Select(ecs::Entity::Null);
			}
			movingSelected = !picked.IsNull() && panels->IsSelected(picked);
			dragged.clear();
			if (movingSelected) grabSelection();
			dragPixels = {};
			// A plain click on part of a multiple selection keeps it, so the group can be dragged; if the button comes
			// up without a drag, the click narrows the selection to that entity.
			collapseTo = !add && movingSelected && !panels->extra.empty() ? picked : ecs::Entity::Null;
		}
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			if (!collapseTo.IsNull() && dragPixels.x == 0.0F && dragPixels.y == 0.0F && panels->IsSelected(collapseTo))
				panels->Select(collapseTo);
			collapseTo = ecs::Entity::Null;
			movingSelected = false;
			gizmoHandle = GizmoHandle::None;
		}
		// A selection made elsewhere (the Hierarchy) that is off-screen is scrolled into view, so it can be seen. While
		// playing the selection is only noted, so Stop does not scroll to a change made during Play.
		if (panels->selected != shownSelection)
		{
			shownSelection = panels->selected;
			if (Editing() && shownSelection != ecs::Entity::Null && world.registry.IsAlive(shownSelection))
			{
				if (const auto rect = EntityScreenRect(world.registry, shownSelection, camera))
					(void)view.ScrollIntoView(*rect, max.x - min.x, max.y - min.y);
			}
		}
		if (Editing() && !painting && movingSelected && ImGui::IsItemActive() &&
		    ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0F))
		{
			const bool snapping = snapToGrid != io.KeyCtrl;
			const graphics::Position mouse{io.MousePos.x, io.MousePos.y};
			if (gizmoHandle == GizmoHandle::Ring)
			{
				// Turns every selected entity by how far the pointer has gone round the pivot, each about its own
				// centre. Snap rounds the result to 15 degrees.
				if (const auto pivot = gizmoPivot())
					dragDegrees += AngleBetween(*pivot, {mouse.x - io.MouseDelta.x, mouse.y - io.MouseDelta.y}, mouse);
				for (const DraggedEntity& item : dragged)
					(void)SetMovableRotation(world.registry, item.entity,
					                         TurnedRotation(item.rotation, dragDegrees, snapping ? kRotateSnap : 0.0F));
			}
			else if (gizmoTool == GizmoTool::Scale && gizmoHandle != GizmoHandle::None)
			{
				// Multiplies the scale of every selected entity by what the pointer's travel along the arrow comes to.
				// Snap rounds the result to 0.25.
				dragWindow.x += io.MouseDelta.x;
				dragWindow.y += io.MouseDelta.y;
				const float factor = ScaleFactor(gizmoHandle, gizmoRotation, dragWindow);
				const float step = snapping ? kScaleSnap : 0.0F;
				for (const DraggedEntity& item : dragged)
				{
					graphics::Scale scale = item.scale;
					if (gizmoHandle != GizmoHandle::Y) scale.x = ScaledValue(item.scale.x, factor, step);
					if (gizmoHandle != GizmoHandle::X) scale.y = ScaledValue(item.scale.y, factor, step);
					(void)SetMovableScale(world.registry, item.entity, scale);
				}
			}
			else
			{
				// The pointer's movement over the picture, in the picture's pixels. Each entity moves by that in its
				// own units (and in its parent's axes, if the parent is turned or stretched). Shift keeps one axis; the
				// grid applies when snapping is on, and Ctrl flips that for the drag. A gizmo arrow lets only its own
				// axis through, and the other axis stays exactly where it began.
				const graphics::Position step = gizmoHandle == GizmoHandle::None
				                                    ? graphics::Position{io.MouseDelta.x, io.MouseDelta.y}
				                                    : GizmoMove(gizmoHandle, {io.MouseDelta.x, io.MouseDelta.y});
				dragPixels.x += step.x / view.zoom;
				dragPixels.y += step.y / view.zoom;
				for (const DraggedEntity& item : dragged)
				{
					const float units = UnitsPerPixel(world.registry, item.entity, camera);
					const graphics::Position moved =
					    DragTarget({}, {dragPixels.x * units, dragPixels.y * units}, io.KeyShift, 0.0F);
					graphics::Position local = LocalDelta(world.registry, item.entity, moved);
					const bool axisArrow = gizmoHandle == GizmoHandle::X || gizmoHandle == GizmoHandle::Y;
					const bool turnedFrame = local.x != moved.x || local.y != moved.y;
					graphics::Position moveTo{};
					if (axisArrow && turnedFrame)
					{
						// The parent's axes are not the arrow's: snap how far it went along the arrow, in world units,
						// and then turn that into the entity's own, so it stays on the arrow's line.
						graphics::Position along = moved;
						if (snapping)
						{
							const auto cellSize = static_cast<float>(snapSize);
							along.x = std::round(along.x / cellSize) * cellSize;
							along.y = std::round(along.y / cellSize) * cellSize;
						}
						local = LocalDelta(world.registry, item.entity, along);
						moveTo = {item.start.x + local.x, item.start.y + local.y};
					}
					else
					{
						moveTo = DragTarget(item.start, local, false, snapping ? static_cast<float>(snapSize) : 0.0F);
						if (gizmoHandle == GizmoHandle::X && local.y == 0.0F) moveTo.y = item.start.y;
						if (gizmoHandle == GizmoHandle::Y && local.x == 0.0F) moveTo.x = item.start.x;
					}
					(void)SetMovablePosition(world.registry, item.entity, moveTo);
				}
			}
		}
		if (boxStart)
		{
			const graphics::Position here = view.ToPicture({io.MousePos.x, io.MousePos.y}, origin);
			const ScreenRect box{std::min(boxStart->x, here.x), std::min(boxStart->y, here.y),
			                     std::abs(here.x - boxStart->x), std::abs(here.y - boxStart->y)};
			if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
			{
				const graphics::Position a = view.ToWindow({box.x, box.y}, origin);
				const graphics::Position b = view.ToWindow({box.x + box.width, box.y + box.height}, origin);
				draw->AddRectFilled(ImVec2(a.x, a.y), ImVec2(b.x, b.y), IM_COL32(255, 200, 40, 40));
				draw->AddRect(ImVec2(a.x, a.y), ImVec2(b.x, b.y), IM_COL32(255, 200, 40, 200));
			}
			else
			{
				std::vector<ecs::Entity> chosen = boxBase;
				for (const ecs::Entity entity : EntitiesInBox(world.registry, camera, box))
					if (std::find(chosen.begin(), chosen.end(), entity) == chosen.end()) chosen.push_back(entity);
				panels->Select(ecs::Entity::Null);
				for (const ecs::Entity entity : chosen)
				{
					if (panels->selected.IsNull())
						panels->selected = entity;
					else
						panels->extra.push_back(entity);
				}
				boxStart.reset();
			}
		}
		if (painting)
			PaintStroke(*grid, origin, draw);
		else if (grid && Editing())
			DrawGridOverlays(*grid, origin, draw);
		// A right click that did not pan: a menu to Play with the game starting at that cell.
		if (Editing() && grid && config.onPlayFrom && hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
		    ImGui::GetMouseDragDelta(ImGuiMouseButton_Right, 4.0F).x == 0.0F &&
		    ImGui::GetMouseDragDelta(ImGuiMouseButton_Right, 4.0F).y == 0.0F)
		{
			contextCell = CellAt(*grid, view.ToPicture({io.MousePos.x, io.MousePos.y}, origin));
			if (contextCell) ImGui::OpenPopup("play-from-here");
		}
		if (ImGui::BeginPopup("play-from-here"))
		{
			if (contextCell && ImGui::MenuItem("Play from here")) pendingPlayFrom = contextCell;
			ImGui::EndPopup();
		}
		panels->Prune(world.registry);
		for (const ecs::Entity entity : panels->All())
		{
			if (const auto corners = EntityScreenCorners(world.registry, entity, camera))
			{
				std::array<ImVec2, 4> points{};
				for (std::size_t i = 0; i < points.size(); ++i)
				{
					const graphics::Position at = view.ToWindow((*corners)[i], origin);
					points[i] = ImVec2(at.x, at.y);
				}
				// The primary selection, the one the Inspector shows, is brighter than the rest.
				const ImU32 color =
				    entity == panels->selected ? IM_COL32(255, 200, 40, 255) : IM_COL32(255, 160, 40, 150);
				for (std::size_t i = 0; i < points.size(); ++i)
					draw->AddLine(points[i], points[(i + 1) % points.size()], color, 2.0F);
			}
		}
		// A selected light shows how far it reaches: a ring round its centre (the light's colour, at the radius).
		for (const ecs::Entity entity : panels->All())
		{
			const auto* light = world.registry.TryGetComponent<graphics::Light>(entity);
			const auto* where = world.registry.TryGetComponent<graphics::Transform>(entity);
			if (light == nullptr || where == nullptr) continue;
			const graphics::Position centre = camera.WorldToScreen(where->position);
			const graphics::Position edge{centre.x + light->radius * static_cast<float>(camera.EffectiveZoom()), centre.y};
			const graphics::Position windowCentre = view.ToWindow(centre, origin);
			const graphics::Position windowEdge = view.ToWindow(edge, origin);
			const float ringRadius = windowEdge.x - windowCentre.x;
			if (ringRadius < 1.0F) continue;
			const ImU32 tint = IM_COL32(light->color.r, light->color.g, light->color.b, entity == panels->selected ? 230 : 140);
			draw->AddCircle(ImVec2(windowCentre.x, windowCentre.y), ringRadius, tint, 64, 1.5F);
			draw->AddCircleFilled(ImVec2(windowCentre.x, windowCentre.y), 3.0F, tint);
		}
		if (const auto pivot = gizmoPivot())
		{
			const GizmoShape shape;
			const GizmoHandle lit = gizmoHandle != GizmoHandle::None ? gizmoHandle : gizmoHover;
			const auto tint = [&](GizmoHandle handle, ImU32 plain, ImU32 bright)
			{
				return handle == lit ? bright : plain;
			};
			const ImU32 red = tint(GizmoHandle::X, IM_COL32(220, 60, 60, 255), IM_COL32(255, 150, 120, 255));
			const ImU32 green = tint(GizmoHandle::Y, IM_COL32(70, 190, 70, 255), IM_COL32(150, 255, 130, 255));
			const ImU32 white = tint(GizmoHandle::Free, IM_COL32(230, 230, 230, 255), IM_COL32(255, 230, 90, 255));
			const ImVec2 at(pivot->x, pivot->y);
			const auto square = [&](ImVec2 middle, float half, ImU32 color)
			{
				draw->AddRectFilled(ImVec2(middle.x - half, middle.y - half), ImVec2(middle.x + half, middle.y + half),
				                    IM_COL32(20, 20, 24, 200));
				draw->AddRect(ImVec2(middle.x - half, middle.y - half), ImVec2(middle.x + half, middle.y + half), color,
				              0.0F, 2.0F);
			};
			if (gizmoTool == GizmoTool::Translate)
			{
				const float tip = shape.arrowLength;
				draw->AddLine(at, ImVec2(at.x + tip, at.y), red, 2.0F);
				draw->AddTriangleFilled(ImVec2(at.x + tip + 8, at.y), ImVec2(at.x + tip - 4, at.y - 5),
				                        ImVec2(at.x + tip - 4, at.y + 5), red);
				draw->AddLine(at, ImVec2(at.x, at.y + tip), green, 2.0F);
				draw->AddTriangleFilled(ImVec2(at.x, at.y + tip + 8), ImVec2(at.x - 5, at.y + tip - 4),
				                        ImVec2(at.x + 5, at.y + tip - 4), green);
				square(at, shape.centre, white);
			}
			else if (gizmoTool == GizmoTool::Scale)
			{
				// The arrows lie along the shown entity's own axes, each ending in a square.
				const float radians = gizmoRotation * (std::numbers::pi_v<float> / 180.0F);
				const ImVec2 along(std::cos(radians), std::sin(radians));
				const ImVec2 down(-along.y, along.x);
				const float tip = shape.arrowLength;
				const ImVec2 xEnd(at.x + along.x * tip, at.y + along.y * tip);
				const ImVec2 yEnd(at.x + down.x * tip, at.y + down.y * tip);
				draw->AddLine(at, xEnd, red, 2.0F);
				draw->AddLine(at, yEnd, green, 2.0F);
				square(ImVec2(xEnd.x - along.x * 5.0F, xEnd.y - along.y * 5.0F), 5.0F, red);
				square(ImVec2(yEnd.x - down.x * 5.0F, yEnd.y - down.y * 5.0F), 5.0F, green);
				square(at, shape.centre, white);
			}
			else
			{
				const ImU32 ring = lit == GizmoHandle::Ring ? IM_COL32(255, 230, 90, 255) : IM_COL32(90, 150, 255, 255);
				draw->AddCircle(at, shape.ringRadius, ring, 64, 2.0F);
				// A tick on the ring where the shown entity points now, so a turn can be seen against it.
				const float radians = gizmoRotation * (std::numbers::pi_v<float> / 180.0F);
				draw->AddLine(
				    at,
				    ImVec2(at.x + std::cos(radians) * shape.ringRadius, at.y + std::sin(radians) * shape.ringRadius),
				    IM_COL32(90, 150, 255, 120), 1.0F);
				if (gizmoHandle == GizmoHandle::Ring)
				{
					char text[32];
					// What the first dragged entity is being set to (its own rotation, not the world one it is drawn
					// at).
					const float shown = dragged.empty() ? gizmoRotation
					                                    : TurnedRotation(dragged.front().rotation, dragDegrees,
					                                                     snapToGrid != io.KeyCtrl ? kRotateSnap : 0.0F);
					(void)std::snprintf(text, sizeof text, "%.0f deg", static_cast<double>(shown));
					draw->AddText(ImVec2(at.x + shape.ringRadius + 8.0F, at.y - 8.0F), IM_COL32(255, 230, 90, 255),
					              text);
				}
			}
		}
		draw->PopClipRect();
	}
} // namespace engine::editor
