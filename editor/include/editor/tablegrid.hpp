#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "core/json.hpp"
#include "data/table.hpp"

namespace engine::editor
{
	// A data table as text cells, for the Data tables panel to show: "id" first, then one column per field in the
	// order the table writes them, a row per table row in file order. Numbers, booleans and strings are shown as
	// they are, a list as its items joined with ", ", and a missing or null field as an empty cell. Plain data, so
	// it is tested without a window.
	struct TableGrid
	{
		std::vector<std::string> columns;
		std::vector<std::vector<std::string>> rows; // each row has columns.size() cells
	};

	// One value as the text of a cell: see TableGrid.
	[[nodiscard]] std::string CellText(const core::JsonValue& value);

	[[nodiscard]] TableGrid BuildTableGrid(const data::TableBase& table);

	// The rows (indices into grid.rows) with a cell that contains text, ignoring case. All rows for empty text.
	[[nodiscard]] std::vector<std::size_t> MatchingRows(const TableGrid& grid, std::string_view text);
} // namespace engine::editor
