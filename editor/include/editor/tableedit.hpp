#pragma once
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "data/table.hpp"

namespace engine::editor
{
	// An editable copy of one data table's file, for the Data tables panel. It works on the file's JSON, not on the
	// loaded structs, so a field the schema doesn't know and a field left out of a row are kept as they are, and a
	// file saved without changes is unchanged. Cells are text: each column's kind (data::ColumnKind) says how the
	// text becomes a JSON value, and a cell left empty removes the field (the struct's default applies). Plain
	// data with no window, so it is tested without one.
	//
	// Saving checks the table with its own schema (types, ranges, required fields, row checks) and refuses with the
	// problems if anything is wrong, then writes the file one row to a line. References to other tables are checked
	// when DataTables loads the file, which the panel does right after; deleting or renaming a row that another
	// table refers to is refused here.
	class TableEdit
	{
	public:
		// Reads folder/<name>.json. Without the file the rows are the table's loaded rows. A file that exists but
		// cannot be read or parsed gives nothing, with error saying why, so saving can't overwrite hand edits that
		// are waiting to be fixed.
		[[nodiscard]] static std::optional<TableEdit> Open(const data::TableBase& table,
		                                                   const std::filesystem::path& folder, std::string& error);
		// From a document ({ "rows": { ... } }) directly.
		TableEdit(const data::TableBase& table, const core::JsonValue& doc);

		[[nodiscard]] const std::string& Name() const noexcept { return name; }
		// "id", then the table's columns in order.
		[[nodiscard]] const std::vector<std::string>& Columns() const noexcept { return columnNames; }
		[[nodiscard]] std::size_t RowCount() const noexcept { return rows.size(); }
		[[nodiscard]] const std::string& IdOf(std::size_t row) const { return rows.at(row).id; }
		// The cell as the text to show and edit; column 0 is the id.
		[[nodiscard]] std::string Cell(std::size_t row, std::size_t column) const;
		// The kind of column (1 and up); the id column is Text.
		[[nodiscard]] data::ColumnKind KindOf(std::size_t column) const;
		// The table a column's values name rows of, or empty.
		[[nodiscard]] const std::string& RefTable(std::size_t column) const;

		// Each returns false, with error saying why, and changes nothing if the edit can't be made.
		// Column 0 renames the row; refused if the id is empty, taken, or named by a row of another table.
		bool SetCell(std::size_t row, std::size_t column, std::string_view text, const data::DataTables& tables,
		             std::string& error);
		// A new row with no fields, at the end.
		bool AddRow(std::string_view id, std::string& error);
		// A copy of row under id, right after it.
		bool DuplicateRow(std::size_t row, std::string_view id, std::string& error);
		// Refused if a row of any table names it.
		bool DeleteRow(std::size_t row, const data::DataTables& tables, std::string& error);
		// Swaps a row with its neighbour (delta -1 or +1), stopping at the ends. Returns whether it moved.
		bool MoveRow(std::size_t row, int delta);

		// An id for a new row that is not in the table: base, then base_2, base_3...
		[[nodiscard]] std::string FreshId(std::string_view base) const;

		// Whether the document differs from what was read.
		[[nodiscard]] bool Dirty() const;
		[[nodiscard]] core::JsonValue Document() const;

		// Checks the document with the table's schema. False with the problems in issues.
		[[nodiscard]] bool Validate(const data::TableBase& table, ecs::Issues& issues) const;
		// Validates, then writes folder/<name>.json (nothing is written if it is not dirty). On success the
		// edit counts the document as saved.
		bool Save(const data::TableBase& table, const std::filesystem::path& folder, ecs::Issues& issues);

	private:
		struct RowData
		{
			std::string id;
			core::JsonObject fields;
		};
		[[nodiscard]] const core::JsonValue* FieldOf(const RowData& row, std::string_view name) const;
		[[nodiscard]] bool IdTaken(std::string_view id) const;
		void Touch();

		std::string name;
		std::vector<std::string> columnNames;
		std::vector<data::ColumnKind> kinds;
		std::vector<std::string> refTables;
		std::vector<RowData> rows;
		core::JsonObject otherTopLevel; // keys of the file besides "rows", kept as they were
		std::size_t rowsPosition = 0;   // how many of those keys come before "rows" in the file
		core::JsonValue saved;
		bool changed = false; // Document() != saved, worked out after each edit so Dirty() is cheap
	};
} // namespace engine::editor
