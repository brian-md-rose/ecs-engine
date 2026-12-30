// EditorGame: the tile grid overlays, painting strokes and dropping assets onto the Viewport.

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

	// The washes switched on (Properties flags and the like) and the markers (warps, spawn points, characters). Drawn
	// with every tool, Select included, so a map can be looked at without choosing a brush.
	void EditorGame::DrawGridOverlays(const GridInfo& grid, graphics::Position origin, ImDrawList* draw)
	{
		const auto toWindow = [&](float x, float y)
		{
			const graphics::Position at = view.ToWindow({x, y}, origin);
			return ImVec2(at.x, at.y);
		};
		// The washes switched on: each cell the overlay colours is filled before the brush outline goes on top.
		for (std::size_t i = 0; i < config.gridTool.overlays.size() && i < overlayOn.size(); ++i)
		{
			if (overlayOn[i] == 0 || !config.gridTool.overlays[i].color) continue;
			// Only the cells on screen: the clip rectangle's corners, as cells.
			const ImVec2 clipMin = draw->GetClipRectMin();
			const ImVec2 clipMax = draw->GetClipRectMax();
			const graphics::Position topLeft = view.ToPicture({clipMin.x, clipMin.y}, origin);
			const graphics::Position bottomRight = view.ToPicture({clipMax.x, clipMax.y}, origin);
			const auto cellRange = [](float from, float to, float start, float size, int count)
			{
				// Clamped as floats first: a huge or NaN clip rectangle must not reach the int conversion.
				const auto cells = [&](float edge)
				{
					const float at = std::floor((edge - start) / size);
					return at >= 0.0F ? (at < static_cast<float>(count) ? static_cast<int>(at) : count) : 0;
				};
				return std::pair{cells(from), std::min(cells(to) + 1, count)};
			};
			const auto [firstColumn, endColumn] = cellRange(topLeft.x, bottomRight.x, grid.x, grid.cellWidth, grid.columns);
			const auto [firstRow, endRow] = cellRange(topLeft.y, bottomRight.y, grid.y, grid.cellHeight, grid.rows);
			for (int row = firstRow; row < endRow; ++row)
			{
				for (int column = firstColumn; column < endColumn; ++column)
				{
					const std::uint32_t rgba = config.gridTool.overlays[i].color(edit->world, {column, row});
					if ((rgba & 0xFFU) == 0) continue;
					const float x = grid.x + static_cast<float>(column) * grid.cellWidth;
					const float y = grid.y + static_cast<float>(row) * grid.cellHeight;
					draw->AddRectFilled(toWindow(x, y), toWindow(x + grid.cellWidth, y + grid.cellHeight),
					                    IM_COL32((rgba >> 24) & 0xFFU, (rgba >> 16) & 0xFFU, (rgba >> 8) & 0xFFU, (rgba & 0xFFU) / 2U));
				}
			}
		}

		// Warps, spawn points and the like: a box on the cell, an arrow for the way it faces, and its name.
		if (config.gridTool.markers)
		{
			for (const GridMarker& marker : config.gridTool.markers(edit->world))
			{
				const float x = grid.x + static_cast<float>(marker.cell.column) * grid.cellWidth;
				const float y = grid.y + static_cast<float>(marker.cell.row) * grid.cellHeight;
				const ImVec2 a = toWindow(x, y);
				const ImVec2 b = toWindow(x + grid.cellWidth, y + grid.cellHeight);
				const ImU32 color = IM_COL32((marker.color >> 24) & 0xFFU, (marker.color >> 16) & 0xFFU,
				                             (marker.color >> 8) & 0xFFU, marker.color & 0xFFU);
				draw->AddRectFilled(a, b, IM_COL32((marker.color >> 24) & 0xFFU, (marker.color >> 16) & 0xFFU,
				                                   (marker.color >> 8) & 0xFFU, 70));
				draw->AddRect(a, b, color, 0.0F, 2.0F);
				const ImVec2 middle((a.x + b.x) * 0.5F, (a.y + b.y) * 0.5F);
				const float reach = std::min(b.x - a.x, b.y - a.y) * 0.35F;
				float dx = 0.0F;
				float dy = 0.0F;
				switch (marker.facing)
				{
				case grid::Direction::Up: dy = -1.0F; break;
				case grid::Direction::Down: dy = 1.0F; break;
				case grid::Direction::Left: dx = -1.0F; break;
				case grid::Direction::Right: dx = 1.0F; break;
				case grid::Direction::None: break;
				}
				if (dx != 0.0F || dy != 0.0F)
				{
					const ImVec2 tip(middle.x + dx * reach, middle.y + dy * reach);
					const ImVec2 left(middle.x - dx * reach * 0.4F - dy * reach * 0.6F,
					                  middle.y - dy * reach * 0.4F + dx * reach * 0.6F);
					const ImVec2 right(middle.x - dx * reach * 0.4F + dy * reach * 0.6F,
					                   middle.y - dy * reach * 0.4F - dx * reach * 0.6F);
					draw->AddTriangleFilled(tip, left, right, color);
				}
				if (!marker.label.empty() && b.x - a.x >= 14.0F)
				{
					// On a dark backing so it reads over the map and its neighbour, and pulled left so it ends at the
					// map's right edge instead of being cut off there.
					const ImVec2 textSize = ImGui::CalcTextSize(marker.label.c_str());
					const float mapRight = toWindow(grid.x + static_cast<float>(grid.columns) * grid.cellWidth, grid.y).x;
					const float left = std::max(a.x, std::min(a.x + 2.0F, mapRight - textSize.x - 2.0F));
					const ImVec2 at(left, a.y + 1.0F);
					draw->AddRectFilled(ImVec2(at.x - 1.0F, at.y), ImVec2(at.x + textSize.x + 1.0F, at.y + textSize.y),
					                    IM_COL32(0, 0, 0, 190));
					draw->AddText(at, color, marker.label.c_str());
				}
			}
		}
	}

	// The grid over the picture, the cell under the pointer, and the paint or erase drag: the cells the pointer crossed
	// while the left button is held get the brush, then the tool refreshes what depends on them.
	void EditorGame::PaintStroke(const GridInfo& grid, graphics::Position origin, ImDrawList* draw)
	{
		const ImGuiIO& io = ImGui::GetIO();
		const auto toWindow = [&](float x, float y)
		{
			const graphics::Position at = view.ToWindow({x, y}, origin);
			return ImVec2(at.x, at.y);
		};
		const float width = static_cast<float>(grid.columns) * grid.cellWidth;
		const float height = static_cast<float>(grid.rows) * grid.cellHeight;
		const ImU32 lineColor = IM_COL32(255, 255, 255, 40);
		for (int column = 0; column <= grid.columns; ++column)
		{
			const float x = grid.x + static_cast<float>(column) * grid.cellWidth;
			draw->AddLine(toWindow(x, grid.y), toWindow(x, grid.y + height), lineColor);
		}
		for (int row = 0; row <= grid.rows; ++row)
		{
			const float y = grid.y + static_cast<float>(row) * grid.cellHeight;
			draw->AddLine(toWindow(grid.x, y), toWindow(grid.x + width, y), lineColor);
		}

		DrawGridOverlays(grid, origin, draw);

		const std::optional<GridCell> under = CellAt(grid, view.ToPicture({io.MousePos.x, io.MousePos.y}, origin));
		if (under && ImGui::IsItemHovered())
		{
			const float x = grid.x + static_cast<float>(under->column) * grid.cellWidth;
			const float y = grid.y + static_cast<float>(under->row) * grid.cellHeight;
			draw->AddRect(toWindow(x, y), toWindow(x + grid.cellWidth, y + grid.cellHeight),
			              IM_COL32(255, 200, 40, 255));
		}

		const GridTool& tool = config.gridTool;
		const auto kindOf = [&](GridCell cell)
		{
			if (!tool.kindAt) return -1;
			const std::optional<std::size_t> kind = tool.kindAt(edit->world, cell);
			return kind ? static_cast<int>(*kind) : -1;
		};
		const auto putDown = [&](GridCell cell, int kind)
		{
			if (kind >= 0 && static_cast<std::size_t>(kind) < PaletteSize(tool, edit->world) && tool.paint)
				tool.paint(edit->world, static_cast<std::size_t>(kind), cell);
			else if (kind < 0 && tool.erase)
				tool.erase(edit->world, cell);
		};
		// Puts the brush (a palette entry, or the eraser) into every cell.
		const auto applyBrush = [&](const std::vector<GridCell>& cells)
		{
			for (const GridCell& cell : cells)
				putDown(cell, brush >= 0 ? brush : -1);
			if (tool.refresh) tool.refresh(edit->world);
			problemsStale = true;
		};
		const auto highlight = [&](GridCell cell, ImU32 color)
		{
			const float x = grid.x + static_cast<float>(cell.column) * grid.cellWidth;
			const float y = grid.y + static_cast<float>(cell.row) * grid.cellHeight;
			draw->AddRectFilled(toWindow(x, y), toWindow(x + grid.cellWidth, y + grid.cellHeight), color);
		};
		const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
		const bool released = !ImGui::IsMouseDown(ImGuiMouseButton_Left);
		const bool corners = brush == kBrushCopy ||
		                     (brush != kBrushStamp && gridShape != GridShape::Freehand && gridShape != GridShape::Fill);

		if (brush == kBrushStamp)
		{
			// The copied cells follow the pointer; a click puts them down.
			if (under && !stamp.Empty() && ImGui::IsItemHovered())
			{
				const std::vector<StampedCell> cells = StampCells(stamp, grid, *under);
				for (const StampedCell& placed : cells)
					highlight(placed.cell, placed.kind >= 0 ? IM_COL32(255, 200, 40, 90) : IM_COL32(255, 80, 80, 60));
				if (clicked)
				{
					for (const StampedCell& placed : cells)
						putDown(placed.cell, placed.kind);
					if (tool.refresh) tool.refresh(edit->world);
					problemsStale = true;
				}
			}
		}
		else if (corners)
		{
			// Press at one corner, drag to the other; the cells are put down when the button comes up over the grid.
			if (clicked && under) shapeStart = under;
			if (shapeStart)
			{
				const GridShape shape = brush == kBrushCopy ? GridShape::FilledRectangle : gridShape;
				std::vector<GridCell> cells;
				if (under) cells = ShapeCells(shape, *shapeStart, *under);
				for (const GridCell& cell : cells)
					highlight(cell, brush == kBrushCopy ? IM_COL32(80, 160, 255, 90) : IM_COL32(255, 200, 40, 90));
				if (released)
				{
					if (under && brush == kBrushCopy)
						stamp = CaptureStamp(*shapeStart, *under, kindOf);
					else if (under)
						applyBrush(cells);
					if (under && brush == kBrushCopy && !stamp.Empty()) brush = kBrushStamp;
					shapeStart.reset();
				}
			}
		}
		else if (gridShape == GridShape::Fill)
		{
			if (clicked && under) applyBrush(FloodCells(grid, *under, kindOf));
		}
		else if (ImGui::IsItemActive())
		{
			stroking = true;
			if (under)
			{
				const std::vector<GridCell> cells =
				    lastCell ? CellLine(*lastCell, *under) : std::vector<GridCell>{*under};
				for (const GridCell& cell : cells)
					putDown(cell, brush >= 0 ? brush : -1);
				if (!lastCell || *lastCell != *under)
				{
					if (tool.refresh) tool.refresh(edit->world);
					problemsStale = true;
				}
			}
			lastCell = under;
		}
		else if (stroking)
		{
			stroking = false;
			lastCell.reset();
		}
		if (!corners) shapeStart.reset();
		// A stroke ends when the button is up, whatever else changed meanwhile (the brush or shape picked mid-drag).
		if (released)
		{
			stroking = false;
			lastCell.reset();
		}
	}

	void EditorGame::TakeAssetDrop(graphics::Position origin)
	{
		const auto dropped = AssetDropTarget({DragKind::Sprite, DragKind::Scene, DragKind::Prefab});
		if (!dropped) return;
		if (dropped->kind == DragKind::Scene)
		{
			Request(Action::Open, dropped->name); // asks first if there are unsaved changes
			return;
		}
		if (dropped->kind == DragKind::Prefab)
		{
			const ImGuiIO& io = ImGui::GetIO();
			graphics::Position at = view.ToPicture({io.MousePos.x, io.MousePos.y}, origin);
			if (snapToGrid != io.KeyCtrl)
			{
				const auto step = static_cast<float>(snapSize);
				at = {std::round(at.x / step) * step, std::round(at.y / step) * step};
			}
			PutPrefab(dropped->name, at);
			return;
		}
		const auto rect = config.spriteRect ? config.spriteRect(CurrentWorld(), dropped->name) : std::nullopt;
		if (!rect)
		{
			message = "the game can't draw " + dropped->name;
			return;
		}
		const ImGuiIO& io = ImGui::GetIO();
		graphics::Position at = view.ToPicture({io.MousePos.x, io.MousePos.y}, origin);
		if (snapToGrid != io.KeyCtrl)
		{
			const auto step = static_cast<float>(snapSize);
			at = {std::round(at.x / step) * step, std::round(at.y / step) * step};
		}
		panels->Select(CreateSpriteEntity(CurrentWorld().registry, dropped->name, *rect, at));
		message.clear();
	}
} // namespace engine::editor
