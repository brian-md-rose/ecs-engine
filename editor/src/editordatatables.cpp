// EditorGame: the Data tables panel and the table editor.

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

	// The data tables, one at a time, as a grid of text: pick a table, filter its rows, Reload by hand.
	void EditorGame::DrawDataTables()
	{
		data::DataTables& tables = *config.dataTables;
		if (tables.TableCount() == 0)
		{
			ImGui::TextDisabled("No data tables were added.");
			return;
		}
		dataTable = std::clamp(dataTable, 0, static_cast<int>(tables.TableCount()) - 1);
		const bool editing = dataEdit.has_value();
		const bool locked = editing && (dataEdit->Dirty() || dataCellRow >= 0); // unsaved edits: stay on this table
		if (locked) ImGui::BeginDisabled();
		ImGui::SetNextItemWidth(180.0F);
		if (ImGui::BeginCombo("Table", tables.TableAt(static_cast<std::size_t>(dataTable)).Name().c_str()))
		{
			for (std::size_t i = 0; i < tables.TableCount(); ++i)
				if (ImGui::Selectable(tables.TableAt(i).Name().c_str(), static_cast<int>(i) == dataTable))
					dataTable = static_cast<int>(i);
			ImGui::EndCombo();
		}
		if (locked) ImGui::EndDisabled();
		if (editing && !locked && dataEdit->Name() != tables.TableAt(static_cast<std::size_t>(dataTable)).Name())
			ResetDataEditView();
		ImGui::SameLine();
		if (ImGui::Button("Reload"))
		{
			ecs::Issues issues;
			if (tables.Load(config.dataFolder, issues))
				Note("reloaded the data tables");
			ShowIssues("reloading the data tables", issues);
		}
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Read the files again now. They are also read when they change on disk.");
		if (!config.dataFolder.empty() && !dataEdit)
		{
			ImGui::SameLine();
			if (ImGui::Button("Edit"))
			{
				OpenDataEdit(tables);
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Change rows here and save them to the table's .json file.");
		}
		ImGui::SameLine();
		ImGui::SetNextItemWidth(160.0F);
		ImGui::InputTextWithHint("##filter", "filter rows", &dataFilter);
		if (dataEdit)
		{
			DrawDataTableEdit(tables);
			return;
		}
		if (gridTable != dataTable || gridGeneration != tables.Generation())
		{
			dataGrid = BuildTableGrid(tables.TableAt(static_cast<std::size_t>(dataTable)));
			gridTable = dataTable;
			gridGeneration = tables.Generation();
			dataShownFilter.clear();
			dataShownStale = true;
		}
		// The matching rows are worked out again only when the filter or the grid changed.
		if (dataShownStale || dataShownFilter != dataFilter)
		{
			dataShown = MatchingRows(dataGrid, dataFilter);
			dataShownFilter = dataFilter;
			dataShownStale = false;
		}
		const std::vector<std::size_t>& shown = dataShown;
		ImGui::TextDisabled("%zu of %zu rows. Edit the .json file; changes are picked up when it is saved.", shown.size(),
		                    dataGrid.rows.size());
		if (ImGui::BeginTable("##rows", static_cast<int>(dataGrid.columns.size()),
		                      ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX |
		                          ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable))
		{
			ImGui::TableSetupScrollFreeze(1, 1);
			for (const std::string& column : dataGrid.columns)
				ImGui::TableSetupColumn(column.c_str());
			ImGui::TableHeadersRow();
			ImGuiListClipper clipper;
			clipper.Begin(static_cast<int>(shown.size()));
			while (clipper.Step())
			{
				for (int line = clipper.DisplayStart; line < clipper.DisplayEnd; ++line)
				{
					ImGui::TableNextRow();
					const auto& cells = dataGrid.rows[shown[static_cast<std::size_t>(line)]];
					for (std::size_t column = 0; column < cells.size(); ++column)
					{
						ImGui::TableSetColumnIndex(static_cast<int>(column));
						ImGui::TextUnformatted(cells[column].c_str());
					}
				}
			}
			ImGui::EndTable();
		}
	}

	// The Data tables panel in edit mode: the rows as text boxes. Add, Duplicate, Delete and the arrows act on the
	// selected row (click any cell); Save checks the table with its schema, writes the file one row to a line and
	// loads the tables again, so references to other tables are checked too.
	// Closes the edit and forgets the selection and typing state that went with it.
	void EditorGame::ResetDataEditView()
	{
		dataEdit.reset();
		dataEditRow = -1;
		dataCellRow = -1;
		dataCellColumn = -1;
		dataEditError.clear();
	}

	// Opens the edit for the table the panel shows, from its file. A file that can't be read is reported in the Issues
	// panel and leaves the edit as it was.
	bool EditorGame::OpenDataEdit(const data::DataTables& tables)
	{
		const data::TableBase& table = tables.TableAt(static_cast<std::size_t>(dataTable));
		std::string error;
		std::optional<TableEdit> opened = TableEdit::Open(table, config.dataFolder, error);
		if (!opened)
		{
			ecs::Issues issues;
			issues.errors.push_back({table.Name(), error});
			ShowIssues("opening " + table.Name() + " for editing", issues);
			return false;
		}
		dataEdit = std::move(opened);
		dataEditGeneration = tables.Generation();
		dataEditRow = -1;
		dataCellRow = -1;
		dataEditError.clear();
		return true;
	}

	void EditorGame::DrawDataTableEdit(data::DataTables& tables)
	{
		const data::TableBase& table = tables.TableAt(static_cast<std::size_t>(dataTable));
		// The tables were loaded again (Reload, the file watcher, another save): a copy with no changes of its own is
		// read again, and one with changes says that Save will write over what is on disk now.
		const bool reloaded = tables.Generation() != dataEditGeneration;
		if (reloaded && !dataEdit->Dirty() && dataCellRow < 0 && !OpenDataEdit(tables))
		{
			ResetDataEditView();
			return;
		}
		TableEdit& rows = *dataEdit;
		// A cell still being typed in counts as a change, and is committed before anything that saves or closes.
		const bool pending = dataCellRow >= 0 && dataCellColumn >= 0;
		const bool unsaved = rows.Dirty() || pending;
		// False, with the reason shown and the cell left as typed, if the text is not valid for its column.
		const auto commitTyping = [&]
		{
			if (!pending) return true;
			std::string error;
			if (!rows.SetCell(static_cast<std::size_t>(dataCellRow), static_cast<std::size_t>(dataCellColumn),
			                  dataCellText, tables, error))
			{
				dataEditError = error;
				return false;
			}
			dataCellRow = -1;
			dataCellColumn = -1;
			return true;
		};
		const auto selected = static_cast<std::size_t>(std::max(dataEditRow, 0));
		const bool hasSelection = dataEditRow >= 0 && selected < rows.RowCount();

		if (ImGui::Button("Add row"))
		{
			if (rows.AddRow(rows.FreshId("new_row"), dataEditError))
			{
				dataEditRow = static_cast<int>(rows.RowCount()) - 1;
				dataEditError.clear();
			}
		}
		ImGui::SameLine();
		if (!hasSelection) ImGui::BeginDisabled();
		if (ImGui::Button("Duplicate") &&
		    rows.DuplicateRow(selected, rows.FreshId(rows.IdOf(selected) + "_copy"), dataEditError))
		{
			++dataEditRow;
			dataEditError.clear();
		}
		ImGui::SameLine();
		if (ImGui::Button("Delete") && rows.DeleteRow(selected, tables, dataEditError))
		{
			dataEditRow = -1;
			dataEditError.clear();
		}
		ImGui::SameLine();
		if (ImGui::ArrowButton("##up", ImGuiDir_Up) && rows.MoveRow(selected, -1)) --dataEditRow;
		ImGui::SameLine();
		if (ImGui::ArrowButton("##down", ImGuiDir_Down) && rows.MoveRow(selected, 1)) ++dataEditRow;
		if (!hasSelection) ImGui::EndDisabled();

		ImGui::SameLine(0.0F, 24.0F);
		if (!unsaved) ImGui::BeginDisabled();
		if (ImGui::Button("Save"))
		{
			ecs::Issues issues;
			if (!commitTyping())
			{
				// the reason is shown below; nothing is saved
			}
			else if (rows.Save(table, config.dataFolder, issues))
			{
				ecs::Issues loadIssues;
				if (tables.Load(config.dataFolder, loadIssues)) Note("saved " + table.Name());
				dataEditGeneration = tables.Generation();
				ShowIssues("loading the data tables after saving " + table.Name(), loadIssues);
				dataEditError.clear();
			}
			else
			{
				ShowIssues("saving " + table.Name(), issues);
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Revert"))
		{
			dataCellRow = -1; // typed text is dropped with the rest
			OpenDataEdit(tables);
			return;
		}
		if (!unsaved) ImGui::EndDisabled();
		ImGui::SameLine();
		if (unsaved) ImGui::BeginDisabled();
		if (ImGui::Button("Done"))
		{
			ResetDataEditView();
			return;
		}
		if (unsaved) ImGui::EndDisabled();
		if (unsaved && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("Save or revert first.");

		if (reloaded && unsaved)
			ImGui::TextColored(ImVec4(1.0F, 0.8F, 0.3F, 1.0F), "The tables were loaded again from disk while you have unsaved changes; Save writes over the file.");
		if (!dataEditError.empty()) ImGui::TextColored(ImVec4(1.0F, 0.4F, 0.4F, 1.0F), "%s", dataEditError.c_str());
		ImGui::TextDisabled("%zu rows%s. Lists are separated by commas; an empty cell leaves the field out.", rows.RowCount(),
		                    unsaved ? ", unsaved changes" : "");

		if (ImGui::BeginTable("##editrows", static_cast<int>(rows.Columns().size()),
		                      ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX |
		                          ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable))
		{
			ImGui::TableSetupScrollFreeze(1, 1);
			for (const std::string& column : rows.Columns())
				ImGui::TableSetupColumn(column.c_str(), ImGuiTableColumnFlags_WidthFixed, 120.0F);
			ImGui::TableHeadersRow();
			ImGuiListClipper clipper;
			clipper.Begin(static_cast<int>(rows.RowCount()));
			while (clipper.Step())
			{
				for (int line = clipper.DisplayStart; line < clipper.DisplayEnd; ++line)
				{
					const auto row = static_cast<std::size_t>(line);
					ImGui::TableNextRow();
					if (static_cast<int>(row) == dataEditRow)
						ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImGuiCol_Header));
					for (std::size_t column = 0; column < rows.Columns().size(); ++column)
					{
						ImGui::TableSetColumnIndex(static_cast<int>(column));
						ImGui::PushID(static_cast<int>(row * 1000 + column));
						const bool typing =
						    dataCellRow == static_cast<int>(row) && dataCellColumn == static_cast<int>(column);
						std::string text = typing ? dataCellText : rows.Cell(row, column);
						ImGui::SetNextItemWidth(-FLT_MIN);
						ImGui::InputText("##cell", &text);
						if (ImGui::IsItemActivated())
						{
							dataCellRow = static_cast<int>(row);
							dataCellColumn = static_cast<int>(column);
							dataEditRow = static_cast<int>(row);
						}
						if (ImGui::IsItemActive()) dataCellText = text;
						if (ImGui::IsItemDeactivatedAfterEdit())
						{
							// Refused text goes back to what the cell held (the reason is shown above).
							std::string error;
							if (rows.SetCell(row, column, text, tables, error))
								dataEditError.clear();
							else
								dataEditError = error;
						}
						// Only if this is still the tracked cell: a click on a cell drawn earlier already took over.
						if (ImGui::IsItemDeactivated() && dataCellRow == static_cast<int>(row) &&
						    dataCellColumn == static_cast<int>(column))
						{
							dataCellRow = -1;
							dataCellColumn = -1;
						}
						ImGui::PopID();
					}
				}
			}
			ImGui::EndTable();
		}
	}
} // namespace engine::editor
