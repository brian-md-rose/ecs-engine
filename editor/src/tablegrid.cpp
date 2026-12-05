#include "editor/tablegrid.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <utility>

#include "core/json.hpp"

namespace engine::editor
{
	namespace
	{
		std::string Text(const core::JsonValue& value)
		{
			if (const auto text = value.AsString()) return std::string(*text);
			if (const auto flag = value.AsBool()) return *flag ? "true" : "false";
			if (const auto whole = value.AsInt()) return std::to_string(*whole);
			if (const auto number = value.AsDouble())
			{
				// The shortest text that reads back as the same number: 1.5, 2, 0.0000004.
				std::array<char, 40> buffer{};
				const auto done = std::to_chars(buffer.data(), buffer.data() + buffer.size(), *number);
				return std::string(buffer.data(), done.ptr);
			}
			if (const core::JsonArray* items = value.AsArray())
			{
				std::string joined;
				for (const core::JsonValue& item : *items)
				{
					if (!joined.empty()) joined += ", ";
					joined += Text(item);
				}
				return joined;
			}
			return {};
		}

		std::string Lower(std::string_view text)
		{
			std::string lowered(text);
			std::ranges::transform(lowered, lowered.begin(), [](unsigned char c)
			{
				return static_cast<char>(std::tolower(c));
			});
			return lowered;
		}
	} // namespace

	std::string CellText(const core::JsonValue& value)
	{
		return Text(value);
	}

	TableGrid BuildTableGrid(const data::TableBase& table)
	{
		TableGrid grid;
		grid.columns.emplace_back("id");
		const core::JsonValue doc = table.ToJson();
		const core::JsonValue* rows = doc.Find("rows");
		const core::JsonObject* objects = rows != nullptr ? rows->AsObject() : nullptr;
		if (objects == nullptr) return grid;

		// Columns are the fields in the order the first row that has them writes them.
		for (const auto& [id, row] : *objects)
		{
			const core::JsonObject* fields = row.AsObject();
			if (fields == nullptr) continue;
			for (const auto& [name, value] : *fields)
				if (std::ranges::find(grid.columns, name) == grid.columns.end()) grid.columns.push_back(name);
		}
		for (const auto& [id, row] : *objects)
		{
			std::vector<std::string> cells(grid.columns.size());
			cells[0] = id;
			if (const core::JsonObject* fields = row.AsObject())
			{
				for (const auto& [name, value] : *fields)
				{
					const auto column = std::ranges::find(grid.columns, name);
					cells[static_cast<std::size_t>(column - grid.columns.begin())] = Text(value);
				}
			}
			grid.rows.push_back(std::move(cells));
		}
		return grid;
	}

	std::vector<std::size_t> MatchingRows(const TableGrid& grid, std::string_view text)
	{
		std::vector<std::size_t> matching;
		const std::string wanted = Lower(text);
		for (std::size_t i = 0; i < grid.rows.size(); ++i)
		{
			const bool found = wanted.empty() || std::ranges::any_of(grid.rows[i], [&](const std::string& cell)
			{
				return Lower(cell).find(wanted) != std::string::npos;
			});
			if (found) matching.push_back(i);
		}
		return matching;
	}
} // namespace engine::editor
