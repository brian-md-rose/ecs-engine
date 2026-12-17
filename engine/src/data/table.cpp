#include "data/table.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <unordered_map>
#include <unordered_set>

#include "core/assetsource.hpp"
#include "core/files.hpp"
#include "core/text.hpp"

namespace engine::data
{
	namespace
	{
		[[nodiscard]] std::string FieldPath(const std::string& rowPath, std::string_view field)
		{
			return field.empty() ? rowPath : rowPath + "." + std::string(field);
		}

		[[nodiscard]] std::string Number(double value)
		{
			if (std::floor(value) == value && std::fabs(value) < 1e15)
				return std::to_string(static_cast<long long>(value));
			return std::to_string(value);
		}
	} // namespace

	void RowReport::Error(std::string_view field, std::string message)
	{
		issues.errors.push_back({FieldPath(rowPath, field), std::move(message)});
	}

	void RowReport::Warning(std::string_view field, std::string message)
	{
		issues.warnings.push_back({FieldPath(rowPath, field), std::move(message)});
	}

	bool TableBase::Load(const core::JsonValue& doc, ecs::Issues& issues)
	{
		std::unique_ptr<Pending> pending = Parse(doc, issues);
		if (pending == nullptr) return false;
		Commit(std::move(pending));
		return true;
	}

	namespace detail
	{
		const core::JsonObject* RowsOf(const core::JsonValue& doc, std::string_view table, ecs::Issues& issues)
		{
			const core::JsonValue* rows = doc.IsObject() ? doc.Find("rows") : nullptr;
			if (rows == nullptr || !rows->IsObject())
			{
				issues.errors.push_back({std::string(table), "expected an object with a \"rows\" object"});
				return nullptr;
			}
			for (const auto& [key, value] : *doc.AsObject())
			{
				if (key != "rows" && key != "version")
					issues.warnings.push_back({std::string(table), "unknown top-level key \"" + key + "\""});
			}
			return rows->AsObject();
		}

		bool LoadRow(void* row, const std::vector<Column>& columns, const core::JsonValue& json,
		             const std::string& path, ecs::Issues& issues)
		{
			bool ok = true;
			for (const Column& column : columns)
			{
				const std::string field = FieldPath(path, column.name);
				const core::JsonValue* value = json.Find(column.name);
				if (value == nullptr)
				{
					if (column.options.required)
					{
						issues.errors.push_back({field, "missing required field"});
						ok = false;
					}
					continue;
				}
				std::string error;
				if (!column.load(row, *value, error))
				{
					issues.errors.push_back({field, error});
					ok = false;
					continue;
				}
				if (column.number)
				{
					const double number = *column.number(row);
					if (column.options.min && !(number >= *column.options.min)) // not >=, so a NaN is an error too
					{
						issues.errors.push_back(
						    {field, Number(number) + " is below the minimum " + Number(*column.options.min)});
						ok = false;
					}
					else if (column.options.max && !(number <= *column.options.max))
					{
						issues.errors.push_back(
						    {field, Number(number) + " is above the maximum " + Number(*column.options.max)});
						ok = false;
					}
				}
			}
			for (const auto& [key, ignored] : *json.AsObject())
			{
				const bool known = std::ranges::any_of(columns, [&](const Column& column)
				{
					return column.name == key;
				});
				if (!known) issues.warnings.push_back({FieldPath(path, key), "unknown field"});
			}
			return ok;
		}

		void CollectReferences(const void* row, const std::vector<Column>& columns, const std::string& id,
		                       std::vector<Reference>& out)
		{
			for (const Column& column : columns)
			{
				if (!column.references) continue;
				std::vector<std::string> ids;
				column.references(row, ids);
				for (std::string& named : ids)
				{
					if (named.empty()) continue; // "none"
					out.push_back(
					    {.row = id, .field = column.name, .table = column.options.refTable, .id = std::move(named)});
				}
			}
		}
	} // namespace detail

	TableBase* DataTables::FindBase(std::string_view name)
	{
		for (Entry& entry : entries)
		{
			if (entry.table->Name() == name) return entry.table.get();
		}
		return nullptr;
	}

	const TableBase* DataTables::FindBase(std::string_view name) const
	{
		for (const Entry& entry : entries)
		{
			if (entry.table->Name() == name) return entry.table.get();
		}
		return nullptr;
	}

	bool DataTables::Load(const std::filesystem::path& folder, ecs::Issues& issues)
	{
		// Stamp the files before reading them, so a write that lands during the load is seen as a change next time. A
		// failed load is not retried until a file changes again.
		Look(folder);
		const std::size_t errorsBefore = issues.errors.size();
		std::vector<std::unique_ptr<Pending>> pending(entries.size());
		std::vector<bool> failed(entries.size(), false);

		for (std::size_t i = 0; i < entries.size(); ++i)
		{
			const std::string& name = entries[i].table->Name();
			const std::filesystem::path file = folder / (name + ".json");
			core::JsonResult parsed = core::LoadAssetJson(file);
			if (!parsed.value)
			{
				issues.errors.push_back({name, core::FormatError(file.string(), parsed.error)});
				failed[i] = true;
				continue;
			}
			pending[i] = entries[i].table->Parse(*parsed.value, issues);
			failed[i] = pending[i] == nullptr;
		}

		// References between tables, against the rows that are about to replace the old ones.
		for (std::size_t i = 0; i < entries.size(); ++i)
		{
			if (pending[i] == nullptr) continue;
			const std::string& name = entries[i].table->Name();
			for (const Reference& reference : pending[i]->References())
			{
				const std::string path = name + "." + reference.row + "." + reference.field;
				std::size_t target = entries.size();
				for (std::size_t j = 0; j < entries.size(); ++j)
				{
					if (entries[j].table->Name() == reference.table) target = j;
				}
				if (target == entries.size())
				{
					issues.errors.push_back(
					    {path, "refers to the table \"" + reference.table + "\", which does not exist"});
					continue;
				}
				if (failed[target]) continue; // its own errors are already listed; do not pile on
				if (!pending[target]->Contains(reference.id))
				{
					issues.errors.push_back(
					    {path, "no row \"" + reference.id + "\" in the table \"" + reference.table + "\""});
				}
			}
		}

		if (issues.errors.size() != errorsBefore) return false;
		for (std::size_t i = 0; i < entries.size(); ++i)
			entries[i].table->Commit(std::move(pending[i]));
		++generation;
		return true;
	}

	void DataTables::Look(const std::filesystem::path& folder)
	{
		for (Entry& entry : entries)
		{
			entry.stamp = core::Assets().Stamp(folder / (entry.table->Name() + ".json"));
			entry.looked = true;
		}
	}

	bool DataTables::Changed(const std::filesystem::path& folder) const
	{
		for (const Entry& entry : entries)
		{
			if (!entry.looked) return true;
			if (core::Assets().Stamp(folder / (entry.table->Name() + ".json")) != entry.stamp) return true;
		}
		return false;
	}

	DataTables::Reload DataTables::ReloadIfChanged(const std::filesystem::path& folder, ecs::Issues& issues)
	{
		if (!Changed(folder)) return Reload::Unchanged;
		return Load(folder, issues) ? Reload::Reloaded : Reload::Failed;
	}

	std::string_view ColumnKindName(ColumnKind kind) noexcept
	{
		switch (kind)
		{
		case ColumnKind::Bool: return "bool";
		case ColumnKind::Integer: return "integer";
		case ColumnKind::Number: return "number";
		case ColumnKind::Text: return "text";
		case ColumnKind::TextList: return "text list";
		case ColumnKind::IntegerList: return "integer list";
		case ColumnKind::Other: return "other";
		}
		return "other";
	}

	core::JsonValue SchemaToJson(const TableBase& table)
	{
		core::JsonValue columns = core::JsonValue::Array();
		for (const Column& column : table.Columns())
		{
			core::JsonValue json = core::JsonValue::Object();
			json.Set("name", column.name);
			json.Set("type", ColumnKindName(column.kind));
			json.Set("required", column.options.required);
			if (column.options.min) json.Set("min", *column.options.min);
			if (column.options.max) json.Set("max", *column.options.max);
			if (!column.options.refTable.empty()) json.Set("refTable", column.options.refTable);
			columns.Append(std::move(json));
		}
		core::JsonValue doc = core::JsonValue::Object();
		doc.Set("table", table.Name());
		doc.Set("columns", std::move(columns));
		return doc;
	}

	core::JsonValue SchemasToJson(const DataTables& tables)
	{
		core::JsonValue list = core::JsonValue::Array();
		for (std::size_t i = 0; i < tables.TableCount(); ++i)
			list.Append(SchemaToJson(tables.TableAt(i)));
		core::JsonValue doc = core::JsonValue::Object();
		doc.Set("tables", std::move(list));
		return doc;
	}

	std::string FormatTableFile(const core::JsonValue& doc)
	{
		return FormatTableFile(doc, {});
	}

	std::string FormatTableFile(const core::JsonValue& doc, std::string_view previous)
	{
		// Each top-level key on its own line, in the document's order; "rows" has one row to a line, any other key
		// is written on one line. A document without "rows" gets an empty one first.
		// Rows of the previous text that are unchanged keep their line as it was (a hand-aligned file is not
		// reformatted by saving one cell). A line counts when it reads as one `"id": value` entry.
		std::unordered_map<std::string, std::pair<std::string, core::JsonValue>> oldRows;
		for (std::size_t start = 0; start < previous.size();)
		{
			std::size_t end = previous.find('\n', start);
			if (end == std::string_view::npos) end = previous.size();
			std::string_view line = previous.substr(start, end - start);
			start = end + 1;
			while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
			while (!line.empty() && (line.back() == ' ' || line.back() == '\r' || line.back() == ',')) line.remove_suffix(1);
			if (line.empty() || line.front() != '"') continue;
			const core::JsonResult entry = core::ParseJson("{" + std::string(line) + "}");
			const core::JsonObject* object = entry.value ? entry.value->AsObject() : nullptr;
			if (object == nullptr || object->size() != 1) continue;
			oldRows[(*object)[0].first] = {std::string(line), (*object)[0].second};
		}
		std::vector<std::string> parts;
		const core::JsonObject* top = doc.AsObject();
		bool wroteRows = false;
		const core::JsonObject none;
		for (const auto& [key, value] : top != nullptr ? *top : none)
		{
			if (key != "rows")
			{
				parts.push_back("  " + core::FormatJson(core::JsonValue(key), 0) + ": " + core::FormatJson(value, 0));
				continue;
			}
			wroteRows = true;
			const core::JsonObject* objects = value.AsObject();
			if (objects == nullptr || objects->empty())
			{
				parts.emplace_back("  \"rows\": {}");
				continue;
			}
			std::string text = "  \"rows\": {\n";
			for (std::size_t i = 0; i < objects->size(); ++i)
			{
				const auto& [id, row] = (*objects)[i];
				const auto old = oldRows.find(id);
				if (old != oldRows.end() && old->second.second == row)
					text += "    " + old->second.first;
				else
					text += "    " + core::FormatJson(core::JsonValue(id), 0) + ": " + core::FormatJson(row, 0);
				text += i + 1 < objects->size() ? ",\n" : "\n";
			}
			text += "  }";
			parts.push_back(std::move(text));
		}
		if (!wroteRows) parts.insert(parts.begin(), "  \"rows\": {}");
		std::string text = "{\n";
		for (std::size_t i = 0; i < parts.size(); ++i)
			text += parts[i] + (i + 1 < parts.size() ? ",\n" : "\n");
		return text + "}";
	}

	bool WriteTableFile(const std::filesystem::path& file, const core::JsonValue& doc)
	{
		std::string previous;
		if (std::ifstream in(file, std::ios::binary); in)
			previous.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
		return core::WriteFileAtomic(file, FormatTableFile(doc, previous) + "\n");
	}
} // namespace engine::data
