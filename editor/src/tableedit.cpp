#include "editor/tableedit.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <system_error>

#include "core/json.hpp"
#include "editor/tablegrid.hpp"

namespace engine::editor
{
	namespace
	{
		std::string_view Trim(std::string_view text)
		{
			while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
				text.remove_prefix(1);
			while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
				text.remove_suffix(1);
			return text;
		}

		std::optional<std::int64_t> ToInteger(std::string_view text)
		{
			std::int64_t value = 0;
			const auto done = std::from_chars(text.data(), text.data() + text.size(), value);
			if (done.ec != std::errc() || done.ptr != text.data() + text.size()) return std::nullopt;
			return value;
		}

		// strtod on a copy: std::from_chars for floating point is not in every standard library we build with.
		std::optional<double> ToNumber(std::string_view text)
		{
			const std::string copy(text);
			char* end = nullptr;
			errno = 0;
			const double value = std::strtod(copy.c_str(), &end);
			if (copy.empty() || end != copy.c_str() + copy.size() || errno == ERANGE || !std::isfinite(value))
				return std::nullopt;
			return value;
		}

		std::vector<std::string_view> Items(std::string_view text)
		{
			std::vector<std::string_view> items;
			while (true)
			{
				const std::size_t comma = text.find(',');
				const std::string_view item = Trim(text.substr(0, comma));
				if (!item.empty()) items.push_back(item);
				if (comma == std::string_view::npos) break;
				text.remove_prefix(comma + 1);
			}
			return items;
		}

		// The JSON value for a cell's text, or nothing with error filled.
		std::optional<core::JsonValue> FromText(data::ColumnKind kind, std::string_view text, std::string& error)
		{
			using data::ColumnKind;
			switch (kind)
			{
			case ColumnKind::Bool:
				if (text == "true") return core::JsonValue(true);
				if (text == "false") return core::JsonValue(false);
				error = "enter true or false";
				return std::nullopt;
			case ColumnKind::Integer:
				if (const auto value = ToInteger(text)) return core::JsonValue(*value);
				error = "enter a whole number";
				return std::nullopt;
			case ColumnKind::Number:
				// A whole number is kept whole, as in a hand-written file.
				if (const auto whole = ToInteger(text)) return core::JsonValue(*whole);
				if (const auto value = ToNumber(text)) return core::JsonValue(*value);
				error = "enter a number";
				return std::nullopt;
			case ColumnKind::Text:
				return core::JsonValue(std::string(text));
			case ColumnKind::TextList:
			{
				core::JsonValue list = core::JsonValue::Array();
				for (const std::string_view item : Items(text))
					list.Append(std::string(item));
				return list;
			}
			case ColumnKind::IntegerList:
			{
				core::JsonValue list = core::JsonValue::Array();
				for (const std::string_view item : Items(text))
				{
					const auto value = ToInteger(item);
					if (!value)
					{
						error = "enter whole numbers separated by commas";
						return std::nullopt;
					}
					list.Append(*value);
				}
				return list;
			}
			case ColumnKind::Other:
			{
				const core::JsonResult parsed = core::ParseJson(text);
				if (!parsed.value)
				{
					error = "enter JSON";
					return std::nullopt;
				}
				return *parsed.value;
			}
			}
			return std::nullopt;
		}

		void RemoveField(core::JsonObject& fields, std::string_view name)
		{
			std::erase_if(fields, [&](const auto& field)
			{
				return field.first == name;
			});
		}

		void SetField(core::JsonObject& fields, std::string_view name, core::JsonValue value)
		{
			for (auto& field : fields)
			{
				if (field.first == name)
				{
					field.second = std::move(value);
					return;
				}
			}
			fields.emplace_back(std::string(name), std::move(value));
		}
	} // namespace

	TableEdit::TableEdit(const data::TableBase& table, const core::JsonValue& doc) : name(table.Name())
	{
		columnNames.emplace_back("id");
		kinds.push_back(data::ColumnKind::Text);
		refTables.emplace_back();
		for (const data::Column& column : table.Columns())
		{
			columnNames.push_back(column.name);
			kinds.push_back(column.kind);
			refTables.push_back(column.options.refTable);
		}
		if (const core::JsonObject* top = doc.AsObject())
		{
			for (const auto& [key, value] : *top)
			{
				if (key == "rows")
					rowsPosition = otherTopLevel.size();
				else
					otherTopLevel.emplace_back(key, value);
			}
		}
		const core::JsonValue* rowsValue = doc.Find("rows");
		if (const core::JsonObject* objects = rowsValue != nullptr ? rowsValue->AsObject() : nullptr)
		{
			for (const auto& [id, row] : *objects)
			{
				RowData data{.id = id, .fields = {}};
				if (const core::JsonObject* fields = row.AsObject()) data.fields = *fields;
				rows.push_back(std::move(data));
			}
		}
		saved = Document();
		changed = false;
	}

	std::optional<TableEdit> TableEdit::Open(const data::TableBase& table, const std::filesystem::path& folder,
	                                         std::string& error)
	{
		const std::filesystem::path file = folder / (table.Name() + ".json");
		std::error_code exists;
		if (std::filesystem::exists(file, exists))
		{
			const core::JsonResult parsed = core::LoadJson(file);
			if (parsed.value) return TableEdit(table, *parsed.value);
			error = "could not read " + file.string() + ": " + parsed.error.message;
			return std::nullopt;
		}
		return TableEdit(table, table.ToJson());
	}

	const core::JsonValue* TableEdit::FieldOf(const RowData& row, std::string_view fieldName) const
	{
		for (const auto& [key, value] : row.fields)
			if (key == fieldName) return &value;
		return nullptr;
	}

	std::string TableEdit::Cell(std::size_t row, std::size_t column) const
	{
		const RowData& data = rows.at(row);
		if (column == 0) return data.id;
		const core::JsonValue* value = FieldOf(data, columnNames.at(column));
		if (value == nullptr) return {};
		if (kinds[column] == data::ColumnKind::Other) return core::FormatJson(*value, 0);
		return CellText(*value);
	}

	data::ColumnKind TableEdit::KindOf(std::size_t column) const
	{
		return kinds.at(column);
	}

	const std::string& TableEdit::RefTable(std::size_t column) const
	{
		return refTables.at(column);
	}

	bool TableEdit::IdTaken(std::string_view id) const
	{
		return std::ranges::any_of(rows, [&](const RowData& row)
		{
			return row.id == id;
		});
	}

	namespace
	{
		// The first reference to table's row id held by any table, as "monsters.embat.moves", or empty.
		std::string FirstReferenceTo(const data::DataTables& tables, const std::string& table, std::string_view id)
		{
			for (std::size_t i = 0; i < tables.TableCount(); ++i)
			{
				const data::TableBase& other = tables.TableAt(i);
				for (const data::Reference& reference : other.References())
				{
					if (reference.table == table && reference.id == id)
						return other.Name() + "." + reference.row + "." + reference.field;
				}
			}
			return {};
		}
	} // namespace

	bool TableEdit::SetCell(std::size_t row, std::size_t column, std::string_view text, const data::DataTables& tables,
	                        std::string& error)
	{
		if (row >= rows.size() || column >= columnNames.size())
		{
			error = "no such cell";
			return false;
		}
		RowData& data = rows[row];
		if (column == 0)
		{
			const std::string_view id = Trim(text);
			if (id == data.id) return true;
			if (id.empty())
			{
				error = "an id cannot be empty";
				return false;
			}
			if (IdTaken(id))
			{
				error = "there is already a row called " + std::string(id);
				return false;
			}
			if (const std::string user = FirstReferenceTo(tables, name, data.id); !user.empty())
			{
				error = data.id + " is named by " + user + "; change that first";
				return false;
			}
			data.id = std::string(id);
			Touch();
			return true;
		}
		const std::string_view trimmed = kinds[column] == data::ColumnKind::Text ? text : Trim(text);
		if (trimmed.empty())
		{
			RemoveField(data.fields, columnNames[column]);
			Touch();
			return true;
		}
		std::optional<core::JsonValue> value = FromText(kinds[column], trimmed, error);
		if (!value) return false;
		SetField(data.fields, columnNames[column], std::move(*value));
		Touch();
		return true;
	}

	bool TableEdit::AddRow(std::string_view id, std::string& error)
	{
		const std::string_view trimmed = Trim(id);
		if (trimmed.empty())
		{
			error = "an id cannot be empty";
			return false;
		}
		if (IdTaken(trimmed))
		{
			error = "there is already a row called " + std::string(trimmed);
			return false;
		}
		rows.push_back({.id = std::string(trimmed), .fields = {}});
		Touch();
		return true;
	}

	bool TableEdit::DuplicateRow(std::size_t row, std::string_view id, std::string& error)
	{
		if (row >= rows.size())
		{
			error = "no such row";
			return false;
		}
		const std::string_view trimmed = Trim(id);
		if (trimmed.empty() || IdTaken(trimmed))
		{
			error = trimmed.empty() ? "an id cannot be empty" : "there is already a row called " + std::string(trimmed);
			return false;
		}
		RowData copy = rows[row];
		copy.id = std::string(trimmed);
		rows.insert(rows.begin() + static_cast<std::ptrdiff_t>(row) + 1, std::move(copy));
		Touch();
		return true;
	}

	bool TableEdit::DeleteRow(std::size_t row, const data::DataTables& tables, std::string& error)
	{
		if (row >= rows.size())
		{
			error = "no such row";
			return false;
		}
		if (const std::string user = FirstReferenceTo(tables, name, rows[row].id); !user.empty())
		{
			error = rows[row].id + " is named by " + user + "; change that first";
			return false;
		}
		rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(row));
		Touch();
		return true;
	}

	bool TableEdit::MoveRow(std::size_t row, int delta)
	{
		if (row >= rows.size()) return false;
		const auto target = std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(row) + delta, 0,
		                                               static_cast<std::ptrdiff_t>(rows.size()) - 1);
		if (static_cast<std::size_t>(target) == row) return false;
		std::swap(rows[row], rows[static_cast<std::size_t>(target)]);
		Touch();
		return true;
	}

	std::string TableEdit::FreshId(std::string_view base) const
	{
		if (!IdTaken(base)) return std::string(base);
		for (int n = 2;; ++n)
		{
			std::string candidate = std::string(base) + "_" + std::to_string(n);
			if (!IdTaken(candidate)) return candidate;
		}
	}

	core::JsonValue TableEdit::Document() const
	{
		core::JsonValue objects = core::JsonValue::Object();
		for (const RowData& row : rows)
			objects.Set(row.id, core::JsonValue(row.fields));
		core::JsonValue doc = core::JsonValue::Object();
		// "rows" stays where the file had it among the other keys.
		for (std::size_t i = 0; i <= otherTopLevel.size(); ++i)
		{
			if (i == rowsPosition) doc.Set("rows", std::move(objects));
			if (i < otherTopLevel.size()) doc.Set(otherTopLevel[i].first, otherTopLevel[i].second);
		}
		return doc;
	}

	bool TableEdit::Dirty() const
	{
		return changed;
	}

	void TableEdit::Touch()
	{
		changed = Document() != saved;
	}

	bool TableEdit::Validate(const data::TableBase& table, ecs::Issues& issues) const
	{
		return table.Parse(Document(), issues) != nullptr;
	}

	bool TableEdit::Save(const data::TableBase& table, const std::filesystem::path& folder, ecs::Issues& issues)
	{
		if (!Dirty()) return true;
		if (!Validate(table, issues)) return false;
		const core::JsonValue doc = Document();
		if (!data::WriteTableFile(folder / (name + ".json"), doc))
		{
			issues.errors.push_back({name, "could not write " + (folder / (name + ".json")).string()});
			return false;
		}
		saved = doc;
		changed = false;
		return true;
	}
} // namespace engine::editor
