#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/assert.hpp"
#include "core/json.hpp"
#include "ecs/typeregistry.hpp"

// Typed data tables: a game's rows of data (monsters, moves, items) in JSON files, read into plain structs by id,
// with the mistakes a hand-edited file is full of reported with their place instead of crashing the game later.
// The game defines the row types and describes their fields; the engine supplies the loading and the checks.
//
//     struct Monster { std::string name; int hp = 1; std::string type; std::vector<std::string> moves; };
//
//     data::Schema<Monster> monsters;
//     monsters.Field("name", &Monster::name, {.required = true})
//         .Field("hp", &Monster::hp, {.required = true, .min = 1, .max = 999})
//         .Field("type", &Monster::type, {.refTable = "types"})          // must name a row of the "types" table
//         .Field("moves", &Monster::moves, {.refTable = "moves"});       // each must name a row of "moves"
//
//     data::DataTables& tables = world.resources.Emplace<data::DataTables>();
//     tables.Add("monsters", monsters);  ...                              // one file each: monsters.json
//     ecs::Issues issues;
//     if (!tables.Load("assets/data", issues)) ReportAndStop(issues);
//     const Monster* embat = tables.Find<Monster>("monsters")->Find("embat");
//
// A file is { "rows": { "embat": { "name": "Embat", "hp": 40, ... }, ... } }: the key of a row is its id. Field
// types are the ones scenes use (FieldCodec: bool, integers, floats, strings, enums by name through your own codec,
// lists of integers or strings); give a codec of your own for a nested struct.
namespace engine::data
{
	// What a column asks of its values, checked when a table loads.
	struct ColumnOptions
	{
		bool required = false; // a row without the field is an error (else it keeps the struct's default)
		std::optional<double> min = std::nullopt; // numbers outside min..max are errors
		std::optional<double> max = std::nullopt;
		// For a string, or a list of strings, that names rows of another table: the table's name. An empty string is
		// "none"; anything else must be an id in that table (checked across tables when DataTables loads).
		std::string refTable = {};
	};

	// Where a custom row check reports. A message is filed under the row's path and the field's name.
	class RowReport
	{
		ecs::Issues& issues;
		std::string rowPath;

	public:
		RowReport(ecs::Issues& target, std::string path) : issues(target), rowPath(std::move(path)) {}
		// field may be empty for a problem with the row as a whole.
		void Error(std::string_view field, std::string message);
		void Warning(std::string_view field, std::string message);
	};

	// One value of a row that names a row of another table.
	struct Reference
	{
		std::string row;   // the id of the row that holds it
		std::string field; // the field
		std::string table; // the table it must name a row of
		std::string id;    // the id it names
	};

	// What loading a table produced, kept apart from the table until every table has loaded, so a mistake in one
	// file leaves the data already in use alone.
	class Pending
	{
	public:
		virtual ~Pending() = default;
		[[nodiscard]] virtual bool Contains(std::string_view id) const = 0;
		[[nodiscard]] virtual const std::vector<Reference>& References() const = 0;
	};

	struct Column;

	class TableBase
	{
	public:
		virtual ~TableBase() = default;
		[[nodiscard]] virtual const std::string& Name() const = 0;
		[[nodiscard]] virtual std::size_t Size() const = 0;
		[[nodiscard]] virtual bool Contains(std::string_view id) const = 0;
		// The row ids, in file order.
		[[nodiscard]] virtual std::vector<std::string> Ids() const = 0;
		// The references the loaded rows hold, for a check across tables.
		[[nodiscard]] virtual const std::vector<Reference>& References() const = 0;
		// The fields of a row, in the order a file writes them (for tools that show or edit rows).
		[[nodiscard]] virtual const std::vector<Column>& Columns() const = 0;

		// Reads doc into a Pending without touching the table: null, with the errors in issues, if anything is
		// wrong. Commit makes it the table's rows.
		[[nodiscard]] virtual std::unique_ptr<Pending> Parse(const core::JsonValue& doc, ecs::Issues& issues) const = 0;
		virtual void Commit(std::unique_ptr<Pending> pending) = 0;

		// Parse and Commit in one, for a table on its own (references to other tables are not checked). False, and
		// the table unchanged, if anything is wrong.
		bool Load(const core::JsonValue& doc, ecs::Issues& issues);

		// The rows as a document Load reads back.
		[[nodiscard]] virtual core::JsonValue ToJson() const = 0;
	};

	namespace detail
	{
		// Tables hold no entities: a field of entity type would be an error, which is what is wanted.
		struct NoEntityIds final : ecs::IEntityIds
		{
			[[nodiscard]] std::optional<std::int64_t> IdOf(ecs::Entity) const override { return std::nullopt; }
			[[nodiscard]] std::optional<ecs::Entity> EntityOf(std::int64_t) const override { return std::nullopt; }
		};

		// Looks a row up by string_view without building a std::string (heterogeneous lookup).
		struct StringHash
		{
			using is_transparent = void;
			[[nodiscard]] std::size_t operator()(std::string_view text) const noexcept
			{
				return std::hash<std::string_view>{}(text);
			}
		};
		using RowIndex = std::unordered_map<std::string, std::size_t, StringHash, std::equal_to<>>;

		inline const NoEntityIds& NoEntities()
		{
			static const NoEntityIds ids;
			return ids;
		}

		template <typename F> inline constexpr bool kIsNumber = std::is_arithmetic_v<F> && !std::is_same_v<F, bool>;

		// The document of a table file: { "rows": { ... } }, with the unknown top-level keys warned about.
		[[nodiscard]] const core::JsonObject* RowsOf(const core::JsonValue& doc, std::string_view table,
		                                             ecs::Issues& issues);
	} // namespace detail

	// What a column holds, for tools that show or edit it as text.
	enum class ColumnKind : std::uint8_t
	{
		Bool,
		Integer,
		Number, // a floating-point number
		Text,
		TextList,    // a list of strings
		IntegerList, // a list of integers
		Other        // a type with a codec of your own: edited as JSON text
	};

	[[nodiscard]] std::string_view ColumnKindName(ColumnKind kind) noexcept;

	namespace detail
	{
		template <typename F> inline constexpr bool kIsIntegerList = false;
		template <typename I>
		    requires(std::is_integral_v<I> && !std::is_same_v<I, bool>)
		inline constexpr bool kIsIntegerList<std::vector<I>> = true;

		template <typename F> constexpr ColumnKind KindOf() noexcept
		{
			if constexpr (std::is_same_v<F, bool>) return ColumnKind::Bool;
			else if constexpr (std::is_integral_v<F>) return ColumnKind::Integer;
			else if constexpr (std::is_floating_point_v<F>) return ColumnKind::Number;
			else if constexpr (std::is_same_v<F, std::string>) return ColumnKind::Text;
			else if constexpr (std::is_same_v<F, std::vector<std::string>>) return ColumnKind::TextList;
			else if constexpr (kIsIntegerList<F>) return ColumnKind::IntegerList;
			else return ColumnKind::Other;
		}
	} // namespace detail

	// One field of a row type: its name, how it reads and writes, and what it must satisfy.
	struct Column
	{
		std::string name;
		ColumnKind kind = ColumnKind::Other;
		ColumnOptions options;
		std::function<bool(void* row, const core::JsonValue& in, std::string& error)> load;
		std::function<bool(const void* row, core::JsonValue& out, std::string& error)> save;
		std::function<std::optional<double>(const void* row)> number;                   // numeric columns only
		std::function<void(const void* row, std::vector<std::string>& ids)> references; // columns with refTable only
	};

	// The fields of a row type T and the checks on it. Copyable, so one schema can describe several tables.
	template <typename T> class Schema
	{
	public:
		using RowCheck = std::function<void(const T& row, RowReport& report)>;

		// A field whose type has a FieldCodec. Declared in the order they are written by ToJson.
		template <typename F>
		    requires requires { ecs::FieldCodec<F>::kind; }
		Schema& Field(std::string_view name, F T::*member, ColumnOptions options = {})
		{
			for (const Column& existing : columns)
			{
				ENGINE_VERIFY(existing.name != name, "a column name added twice to one schema");
			}
			Column column;
			column.name = std::string(name);
			column.options = std::move(options);
			column.kind = detail::KindOf<F>();
			column.load = [member](void* row, const core::JsonValue& in, std::string& error)
			{
				return ecs::FieldCodec<F>::Load(static_cast<T*>(row)->*member, in, detail::NoEntities(), error);
			};
			column.save = [member](const void* row, core::JsonValue& out, std::string& error)
			{
				return ecs::FieldCodec<F>::Save(static_cast<const T*>(row)->*member, detail::NoEntities(), out, error);
			};
			if constexpr (detail::kIsNumber<F>)
			{
				column.number = [member](const void* row) -> std::optional<double>
				{
					return static_cast<double>(static_cast<const T*>(row)->*member);
				};
			}
			if (!column.options.refTable.empty())
			{
				if constexpr (std::is_same_v<F, std::string>)
				{
					column.references = [member](const void* row, std::vector<std::string>& ids)
					{
						ids.push_back(static_cast<const T*>(row)->*member);
					};
				}
				else if constexpr (std::is_same_v<F, std::vector<std::string>>)
				{
					column.references = [member](const void* row, std::vector<std::string>& ids)
					{
						for (const std::string& id : static_cast<const T*>(row)->*member)
							ids.push_back(id);
					};
				}
				else
				{
					ENGINE_VERIFY(false, "refTable is for a string or a list of strings");
				}
			}
			columns.push_back(std::move(column));
			return *this;
		}

		// A check that needs the whole row (an evolution level above the base level, two fields that exclude each
		// other). It runs on each row that read without errors.
		Schema& Check(RowCheck check)
		{
			checks.push_back(std::move(check));
			return *this;
		}

		[[nodiscard]] const std::vector<Column>& Columns() const noexcept { return columns; }
		[[nodiscard]] const std::vector<RowCheck>& Checks() const noexcept { return checks; }

	private:
		std::vector<Column> columns;
		std::vector<RowCheck> checks;
	};

	namespace detail
	{
		// Reads one row object into row (a T). Reports under path; false if there were errors.
		bool LoadRow(void* row, const std::vector<Column>& columns, const core::JsonValue& json,
		             const std::string& path, ecs::Issues& issues);
		// The references a row holds, for the columns that name another table.
		void CollectReferences(const void* row, const std::vector<Column>& columns, const std::string& id,
		                       std::vector<Reference>& out);
	} // namespace detail

	// A table of rows of type T, by id.
	template <typename T> class Table final : public TableBase
	{
	public:
		struct Row
		{
			std::string id;
			T value;
		};

		Table(std::string tableName, Schema<T> rowSchema) : name(std::move(tableName)), schema(std::move(rowSchema)) {}

		[[nodiscard]] const std::string& Name() const override { return name; }
		[[nodiscard]] std::size_t Size() const override { return rows.size(); }
		[[nodiscard]] bool Contains(std::string_view id) const override { return IndexOf(id).has_value(); }
		[[nodiscard]] std::vector<std::string> Ids() const override
		{
			std::vector<std::string> ids;
			ids.reserve(rows.size());
			for (const Row& row : rows)
				ids.push_back(row.id);
			return ids;
		}
		[[nodiscard]] const std::vector<Reference>& References() const override { return references; }
		[[nodiscard]] const std::vector<Column>& Columns() const override { return schema.Columns(); }

		// The row called id, or nullptr. The pointer stays valid until the table loads again.
		[[nodiscard]] const T* Find(std::string_view id) const
		{
			const std::optional<std::size_t> position = IndexOf(id);
			return position ? &rows[*position].value : nullptr;
		}

		// As Find, for an id that must be there (one the checks already cross-referenced).
		[[nodiscard]] const T& Get(std::string_view id) const
		{
			const T* row = Find(id);
			ENGINE_VERIFY(row != nullptr, "no such row in the data table");
			return *row;
		}

		// Every row in file order.
		[[nodiscard]] std::span<const Row> Rows() const noexcept { return rows; }

		[[nodiscard]] const Schema<T>& GetSchema() const noexcept { return schema; }

		[[nodiscard]] std::unique_ptr<Pending> Parse(const core::JsonValue& doc, ecs::Issues& issues) const override
		{
			const core::JsonObject* object = detail::RowsOf(doc, name, issues);
			if (object == nullptr) return nullptr;
			auto pending = std::make_unique<Loaded>();
			bool ok = true;
			for (const auto& [id, json] : *object)
			{
				const std::string path = name + "." + id;
				if (id.empty())
				{
					issues.errors.push_back({name, "a row has an empty id"});
					ok = false;
					continue;
				}
				if (!json.IsObject())
				{
					issues.errors.push_back({path, "expected an object for the row"});
					ok = false;
					continue;
				}
				Row row{.id = id, .value = T{}};
				if (!detail::LoadRow(&row.value, schema.Columns(), json, path, issues))
				{
					ok = false;
					continue;
				}
				RowReport report(issues, path);
				const std::size_t before = issues.errors.size();
				for (const auto& check : schema.Checks())
					check(row.value, report);
				if (issues.errors.size() != before)
				{
					ok = false;
					continue;
				}
				detail::CollectReferences(&row.value, schema.Columns(), id, pending->references);
				pending->rows.push_back(std::move(row));
			}
			if (!ok) return nullptr;
			for (std::size_t i = 0; i < pending->rows.size(); ++i)
				pending->index.emplace(pending->rows[i].id, i);
			return pending;
		}

		void Commit(std::unique_ptr<Pending> pending) override
		{
			auto* loaded = dynamic_cast<Loaded*>(pending.get());
			ENGINE_VERIFY(loaded != nullptr, "a pending table of another type");
			rows = std::move(loaded->rows);
			index = std::move(loaded->index);
			references = std::move(loaded->references);
		}

		[[nodiscard]] core::JsonValue ToJson() const override
		{
			core::JsonValue object = core::JsonValue::Object();
			for (const Row& row : rows)
			{
				core::JsonValue json = core::JsonValue::Object();
				for (const Column& column : schema.Columns())
				{
					core::JsonValue value;
					// NOLINTNEXTLINE(misc-const-correctness)
					std::string error;
					if (column.save(&row.value, value, error)) json.Set(column.name, std::move(value));
				}
				object.Set(row.id, std::move(json));
			}
			core::JsonValue doc = core::JsonValue::Object();
			doc.Set("rows", std::move(object));
			return doc;
		}

	private:
		struct Loaded final : Pending
		{
			std::vector<Row> rows;
			detail::RowIndex index;
			std::vector<Reference> references;
			[[nodiscard]] bool Contains(std::string_view id) const override { return index.contains(id); }
			[[nodiscard]] const std::vector<Reference>& References() const override { return references; }
		};

		[[nodiscard]] std::optional<std::size_t> IndexOf(std::string_view id) const
		{
			const auto found = index.find(id);
			if (found == index.end()) return std::nullopt;
			return found->second;
		}

		std::string name;
		Schema<T> schema;
		std::vector<Row> rows;
		detail::RowIndex index;
		std::vector<Reference> references;
	};

	// Every table of a game, loaded together from one folder. Keep one as a resource.
	class DataTables
	{
	public:
		// Adds an empty table called name, read from <folder>/<name>.json. The reference stays valid.
		template <typename T> Table<T>& Add(std::string name, Schema<T> schema)
		{
			ENGINE_VERIFY(FindBase(name) == nullptr, "a data table name added twice");
			auto table = std::make_unique<Table<T>>(std::move(name), std::move(schema));
			Table<T>& result = *table;
			entries.push_back({.table = std::move(table)});
			return result;
		}

		// The table, or nullptr if there is none by that name or its rows are not a T.
		template <typename T> [[nodiscard]] Table<T>* Find(std::string_view name)
		{
			return dynamic_cast<Table<T>*>(FindBase(name));
		}
		template <typename T> [[nodiscard]] const Table<T>* Find(std::string_view name) const
		{
			return dynamic_cast<const Table<T>*>(FindBase(name));
		}

		[[nodiscard]] TableBase* FindBase(std::string_view name);
		[[nodiscard]] const TableBase* FindBase(std::string_view name) const;
		[[nodiscard]] std::size_t TableCount() const noexcept { return entries.size(); }
		// The index-th table, in the order they were added (index below TableCount()), for listing them.
		[[nodiscard]] const TableBase& TableAt(std::size_t index) const
		{
			ENGINE_VERIFY(index < entries.size(), "a data table index out of range");
			return *entries[index].table;
		}

		// Reads every table's file from folder, then checks the references between tables. Only if all of it is
		// good do the tables change: otherwise every one keeps its rows and issues says what is wrong, each with a
		// path such as "monsters.embat.hp" (a missing or unreadable file is an error under the table's name).
		bool Load(const std::filesystem::path& folder, ecs::Issues& issues);

		enum class Reload : std::uint8_t
		{
			Unchanged, // no file changed since the last Load or ReloadIfChanged
			Reloaded,  // a file changed and everything loaded
			Failed     // a file changed and something is wrong: the old rows are kept
		};

		// For hot reload: call it now and then (once a second is plenty). When any table's file has been written,
		// added or removed since the last look, runs Load. A failed Load is not tried again until a file changes
		// again, so a mistake in a file is reported once.
		Reload ReloadIfChanged(const std::filesystem::path& folder, ecs::Issues& issues);

		// Counts the loads that changed the tables, so something built from the rows can tell it is stale.
		[[nodiscard]] std::uint64_t Generation() const noexcept { return generation; }

	private:
		struct Entry
		{
			std::unique_ptr<TableBase> table;
			std::optional<std::int64_t> stamp = std::nullopt; // AssetSource::Stamp; nullopt: no file when last looked
			bool looked = false;
		};

		void Look(const std::filesystem::path& folder);
		[[nodiscard]] bool Changed(const std::filesystem::path& folder) const;

		std::vector<Entry> entries;
		std::uint64_t generation = 0;
	};

	// The schema of a table as JSON, for tools outside the engine (editors, validators, documentation):
	// { "table": "monsters", "columns": [ { "name": "hp", "type": "integer", "required": true, "min": 1, "max": 999,
	// "refTable": "types" }, ... ] }. A row's id is its key and is not listed. The type is one of bool, integer,
	// number, text, text list, integer list, other.
	[[nodiscard]] core::JsonValue SchemaToJson(const TableBase& table);
	// Every table's schema: { "tables": [ ... ] }, in the order they were added.
	[[nodiscard]] core::JsonValue SchemasToJson(const DataTables& tables);

	// The text of a table file for doc ({ "rows": { id: row, ... } }): one row to a line, in order, so a change to
	// one row is a change to one line of a diff. Reads back as the same document.
	[[nodiscard]] std::string FormatTableFile(const core::JsonValue& doc);
	// The same, with the text of the file as it was: a row that has not changed keeps its line exactly as it was
	// written (alignment, spacing), so saving one cell of a hand-formatted table changes one line of a diff.
	[[nodiscard]] std::string FormatTableFile(const core::JsonValue& doc, std::string_view previous);
	// Writes FormatTableFile(doc, the file's current text) and a final newline to file, atomically. False if anything failed.
	bool WriteTableFile(const std::filesystem::path& file, const core::JsonValue& doc);
} // namespace engine::data
