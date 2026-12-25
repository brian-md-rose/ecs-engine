#include "editor/prefabsync.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>

#include "core/json.hpp"
#include "core/text.hpp"
#include "ecs/hierarchy.hpp"
#include "ecs/name.hpp"
#include "ecs/prefabinstance.hpp"
#include "ecs/prefabpart.hpp"
#include "ecs/stableid.hpp"
#include "editor/entityops.hpp"
#include "editor/prefabs.hpp"

namespace engine::editor
{
	namespace
	{
		using core::JsonObject;
		using core::JsonValue;

		// An entity with no PrefabPart (one the copy added) gets a made-up part number above any real one, so it can
		// sit in the same tables.
		constexpr std::int64_t kLoose = std::int64_t{1} << 40;

		struct Node
		{
			std::int64_t part = 0;
			std::optional<std::string> name;
			std::optional<std::int64_t> parent; // the parent's part
			JsonObject components;              // entity references rewritten as part numbers; no StableId
			bool hadStableId = false;           // a StableId is per scene, so it is never merged
		};

		struct Doc
		{
			std::vector<Node> nodes;
			std::unordered_map<std::int64_t, std::size_t> byPart;

			[[nodiscard]] const Node* Find(std::int64_t part) const
			{
				const auto it = byPart.find(part);
				return it == byPart.end() ? nullptr : &nodes[it->second];
			}
		};

		[[nodiscard]] const JsonValue* FindIn(const JsonObject& object, std::string_view key)
		{
			for (const auto& member : object)
				if (member.first == key) return &member.second;
			return nullptr;
		}

		// Rewrites the entity references of one saved component with map (file id to part number).
		void Renumber(JsonValue& component, const ecs::TypeInfo& info,
		              const std::unordered_map<std::int64_t, std::int64_t>& map)
		{
			if (!component.IsObject()) return;
			const auto mapped = [&](const JsonValue& value) -> JsonValue
			{
				if (const auto id = value.AsInt())
					if (const auto it = map.find(*id); it != map.end()) return JsonValue(it->second);
				return value;
			};
			for (const ecs::FieldInfo& field : info.Fields())
			{
				const JsonValue* value = component.Find(field.name);
				if (value == nullptr) continue;
				if (field.kind == ecs::FieldKind::Entity)
				{
					component.Set(field.name, mapped(*value));
				}
				else if (field.kind == ecs::FieldKind::EntityList && value->IsArray())
				{
					core::JsonArray list;
					for (const JsonValue& item : *value->AsArray())
						list.push_back(mapped(item));
					component.Set(field.name, JsonValue(std::move(list)));
				}
			}
		}

		bool ParseDoc(std::string_view text, const ecs::TypeRegistry& types, Doc& doc, std::string& error)
		{
			const core::JsonResult parsed = core::ParseJson(text);
			if (!parsed.value)
			{
				error = "not a scene text";
				return false;
			}
			const JsonValue* entities = parsed.value->Find("entities");
			if (entities == nullptr || !entities->IsArray())
			{
				error = "the text has no entities";
				return false;
			}
			std::unordered_map<std::int64_t, std::int64_t> fileToPart;
			std::vector<std::int64_t> parts;
			for (const JsonValue& entity : *entities->AsArray())
			{
				const JsonValue* id = entity.Find("id");
				if (id == nullptr || !id->AsInt())
				{
					error = "an entity has no id";
					return false;
				}
				std::int64_t part = kLoose + *id->AsInt();
				if (const JsonValue* components = entity.Find("components"))
					if (const JsonValue* prefabPart = components->Find("PrefabPart"))
						if (const JsonValue* number = prefabPart->Find("id"))
							if (number->AsInt() && *number->AsInt() > 0 && *number->AsInt() < kLoose)
								part = *number->AsInt();
				if (!fileToPart.emplace(*id->AsInt(), part).second)
				{
					error = "an entity id is used twice";
					return false;
				}
				parts.push_back(part);
			}
			for (std::size_t i = 0; i < parts.size(); ++i)
			{
				const JsonValue& entity = (*entities->AsArray())[i];
				Node node;
				node.part = parts[i];
				if (const JsonValue* name = entity.Find("name"))
					if (const auto label = name->AsString()) node.name = std::string(*label);
				if (const JsonValue* parent = entity.Find("parent"))
					if (const auto id = parent->AsInt())
						if (const auto it = fileToPart.find(*id); it != fileToPart.end()) node.parent = it->second;
				if (const JsonValue* components = entity.Find("components");
				    components != nullptr && components->IsObject())
				{
					for (const auto& member : *components->AsObject())
					{
						if (member.first == "StableId")
						{
							node.hadStableId = true;
							continue;
						}
						JsonValue value = member.second;
						if (const ecs::TypeInfo* info = types.Find(member.first)) Renumber(value, *info, fileToPart);
						node.components.emplace_back(member.first, std::move(value));
					}
				}
				if (doc.byPart.contains(node.part))
				{
					error = "a PrefabPart number is used twice";
					return false;
				}
				doc.byPart.emplace(node.part, doc.nodes.size());
				doc.nodes.push_back(std::move(node));
			}
			return !doc.nodes.empty();
		}

		// Maps part numbers to the live entities of the copy being updated, for loading fields that name entities.
		class PartIds final : public ecs::IEntityIds
		{
			std::unordered_map<std::int64_t, ecs::Entity> entities;
			std::unordered_map<ecs::Entity, std::int64_t> ids;

		public:
			void Add(std::int64_t part, ecs::Entity entity)
			{
				entities[part] = entity;
				ids[entity] = part;
			}
			[[nodiscard]] std::optional<std::int64_t> IdOf(ecs::Entity entity) const override
			{
				const auto it = ids.find(entity);
				if (it == ids.end()) return std::nullopt;
				return it->second;
			}
			[[nodiscard]] std::optional<ecs::Entity> EntityOf(std::int64_t id) const override
			{
				const auto it = entities.find(id);
				if (it == entities.end()) return std::nullopt;
				return it->second;
			}
		};

		// What to do with one component of a copy's entity.
		struct Step
		{
			enum class Kind
			{
				Nothing,
				Load,
				Remove
			} kind = Kind::Nothing;
			JsonValue value;
		};

		// The three-way merge of one component: o is the old prefab's, n the new prefab's, y the copy's.
		Step MergeComponent(const JsonValue* o, const JsonValue* n, const JsonValue* y)
		{
			Step step;
			if (y == nullptr)
			{
				// The copy lacks it. If the old prefab had it, the copy removed it and it stays removed.
				if (o == nullptr && n != nullptr) step = {Step::Kind::Load, *n};
				return step;
			}
			if (n == nullptr)
			{
				// The prefab dropped it; go too, unless the copy changed it.
				if (o != nullptr && *y == *o) step.kind = Step::Kind::Remove;
				return step;
			}
			if (o == nullptr || !y->IsObject() || !n->IsObject() || !o->IsObject()) return step; // the copy's own
			JsonValue merged = JsonValue::Object();
			for (const auto& [key, yv] : *y->AsObject())
			{
				const JsonValue* ov = o->Find(key);
				const JsonValue* nv = n->Find(key);
				if (ov != nullptr && yv == *ov)
				{
					if (nv != nullptr) merged.Set(key, *nv); // not changed by the copy: the prefab's value
				}
				else
				{
					merged.Set(key, yv);
				}
			}
			for (const auto& [key, nv] : *n->AsObject())
				if (y->Find(key) == nullptr && o->Find(key) == nullptr)
					merged.Set(key, nv); // the copy dropped one the old prefab had: keep it dropped
			if (merged != *y) step = {Step::Kind::Load, std::move(merged)};
			return step;
		}

		[[nodiscard]] bool IsRootOnlyKept(const std::string& component)
		{
			return component == "Transform" || component == "LocalTransform" || component == "PrefabInstance";
		}

		[[nodiscard]] std::optional<ecs::Entity> ParentOf(const ecs::Registry& registry, ecs::Entity entity)
		{
			if (const auto* link = registry.TryGetComponent<ecs::Parent>(entity))
				if (registry.IsAlive(link->entity)) return link->entity;
			return std::nullopt;
		}

		void SetName(ecs::Registry& registry, ecs::Entity entity, const std::optional<std::string>& name)
		{
			if (!name)
			{
				registry.Remove<ecs::Name>(entity);
				return;
			}
			registry.Add<ecs::Name>(entity, ecs::Name{*name});
		}
	} // namespace

	namespace
	{
		// A copy's entity and the prefab version the copy remembers, ready to compare.
		struct CopyView
		{
			ecs::Entity root = ecs::Entity::Null;
			std::string prefab;
			Doc ours;
			Doc base;
			PartIds ids;
			std::size_t index = 0; // of the entity in ours
		};

		bool OpenCopy(ecs::Registry& registry, const ecs::TypeRegistry& types, ecs::Entity entity,
		              const std::filesystem::path& folder, CopyView& view, std::string& note)
		{
			if (!registry.IsAlive(entity))
			{
				note = "the entity no longer exists";
				return false;
			}
			for (ecs::Entity up = entity; registry.IsAlive(up);)
			{
				if (registry.HasComponent<ecs::PrefabInstance>(up))
				{
					view.root = up;
					break;
				}
				const auto parent = ParentOf(registry, up);
				if (!parent) break;
				up = *parent;
			}
			if (view.root.IsNull())
			{
				note = "not part of a prefab copy";
				return false;
			}
			const auto& instance = registry.GetComponent<ecs::PrefabInstance>(view.root);
			view.prefab = instance.name;
			if (instance.base.empty())
			{
				note = "this copy does not know which prefab version it is (use Revert to prefab)";
				return false;
			}
			const auto kept = core::ReadTextFile(PrefabVersionFile(folder, instance.name, instance.base));
			std::string problem;
			if (!kept || !ParseDoc(*kept, types, view.base, problem))
			{
				note = "the prefab version this copy was made from is not kept";
				return false;
			}
			ecs::Issues issues;
			const std::string text = CopyTrees(registry, types, std::span<const ecs::Entity>(&view.root, 1), issues);
			if (text.empty() || !ParseDoc(text, types, view.ours, problem))
			{
				note = "the copy can't be read";
				return false;
			}
			std::vector<ecs::Entity> all{view.root};
			const std::vector<ecs::Entity> below = ecs::DescendantsOf(registry, view.root);
			all.insert(all.end(), below.begin(), below.end());
			if (all.size() != view.ours.nodes.size())
			{
				note = "the copy can't be read";
				return false;
			}
			for (std::size_t i = 0; i < all.size(); ++i)
			{
				view.ids.Add(view.ours.nodes[i].part, all[i]);
				if (all[i] == entity) view.index = i;
			}
			const Node& node = view.ours.nodes[view.index];
			if (node.part >= kLoose || view.base.Find(node.part) == nullptr)
			{
				note = "this entity was added to the copy; the prefab does not have it";
				return false;
			}
			return true;
		}
	} // namespace

	PrefabOverrides FindOverrides(ecs::Registry& registry, const ecs::TypeRegistry& types, ecs::Entity entity,
	                              const std::filesystem::path& prefabsFolder)
	{
		PrefabOverrides result;
		CopyView view;
		if (!OpenCopy(registry, types, entity, prefabsFolder, view, result.note))
		{
			result.prefab = view.prefab;
			return result;
		}
		result.known = true;
		result.prefab = view.prefab;
		result.isRoot = view.index == 0;
		const Node& y = view.ours.nodes[view.index];
		const Node& o = *view.base.Find(y.part);
		std::vector<std::string> names;
		for (const Node* source : {&o, &y})
			for (const auto& member : source->components)
				if (std::find(names.begin(), names.end(), member.first) == names.end()) names.push_back(member.first);
		for (const std::string& component : names)
		{
			if (component == "PrefabPart" || (result.isRoot && IsRootOnlyKept(component))) continue;
			const JsonValue* ov = FindIn(o.components, component);
			const JsonValue* yv = FindIn(y.components, component);
			if (ov == nullptr)
			{
				result.changed.emplace_back(component, std::vector<std::string>{});
			}
			else if (yv == nullptr)
			{
				result.removed.push_back(component);
			}
			else if (*ov != *yv)
			{
				std::vector<std::string> fields;
				if (ov->IsObject() && yv->IsObject())
				{
					for (const auto& [key, value] : *yv->AsObject())
						if (const JsonValue* before = ov->Find(key); before == nullptr || *before != value)
							fields.push_back(key);
					for (const auto& [key, value] : *ov->AsObject())
						if (yv->Find(key) == nullptr) fields.push_back(key);
				}
				if (fields.empty()) fields.push_back("");
				result.changed.emplace_back(component, std::move(fields));
			}
		}
		return result;
	}

	bool RevertOverride(ecs::Registry& registry, const ecs::TypeRegistry& types, ecs::Entity entity,
	                    const std::filesystem::path& prefabsFolder, const std::string& component,
	                    const std::string& field, std::string& error)
	{
		CopyView view;
		if (!OpenCopy(registry, types, entity, prefabsFolder, view, error)) return false;
		const ecs::TypeInfo* info = types.Find(component);
		if (info == nullptr)
		{
			error = "unknown component " + component;
			return false;
		}
		const Node& y = view.ours.nodes[view.index];
		const Node& o = *view.base.Find(y.part);
		const JsonValue* ov = FindIn(o.components, component);
		const JsonValue* yv = FindIn(y.components, component);
		if (ov == nullptr)
		{
			if (info->Has(registry, entity)) info->Remove(registry, entity); // the copy added it
			return true;
		}
		JsonValue value = *ov;
		if (!field.empty() && yv != nullptr && yv->IsObject() && ov->IsObject())
		{
			// Only this field goes back; the rest of the copy's component stays.
			value = *yv;
			if (const JsonValue* before = ov->Find(field))
				value.Set(field, *before);
			else
			{
				JsonValue rebuilt = JsonValue::Object();
				for (const auto& [key, member] : *yv->AsObject())
					if (key != field) rebuilt.Set(key, member);
				value = std::move(rebuilt);
			}
		}
		ecs::Issues issues;
		if (!info->Load(registry, entity, value, view.ids, issues, component))
		{
			error = issues.errors.empty() ? "can't load " + component : issues.errors.front().message;
			return false;
		}
		return true;
	}

	std::vector<ecs::Entity> AssignPrefabParts(ecs::Registry& registry, ecs::Entity root)
	{
		std::vector<ecs::Entity> tree{root};
		const std::vector<ecs::Entity> below = ecs::DescendantsOf(registry, root);
		tree.insert(tree.end(), below.begin(), below.end());

		std::int64_t highest = 0;
		std::unordered_set<std::int64_t> used;
		std::vector<ecs::Entity> needing;
		for (const ecs::Entity entity : tree)
		{
			const auto* part = registry.TryGetComponent<ecs::PrefabPart>(entity);
			if (part != nullptr && part->id > 0 && used.insert(part->id).second)
				highest = std::max(highest, part->id);
			else
				needing.push_back(entity);
		}
		std::vector<ecs::Entity> changed;
		for (const ecs::Entity entity : needing)
		{
			// The root gets 1 when the whole tree is new.
			const std::int64_t id = (entity == root && highest == 0) ? 1 : ++highest;
			if (entity == root && highest == 0) highest = 1;
			if (auto* existing = registry.TryGetComponent<ecs::PrefabPart>(entity))
				existing->id = id;
			else
				registry.Add<ecs::PrefabPart>(entity, ecs::PrefabPart{id});
			changed.push_back(entity);
		}
		return changed;
	}

	PrefabSyncResult SyncCopyToPrefab(ecs::Registry& registry, const ecs::TypeRegistry& types, ecs::Entity root,
	                                  std::string_view oldText, std::string_view newText)
	{
		PrefabSyncResult result;
		if (!registry.IsAlive(root))
		{
			result.error = "the copy no longer exists";
			return result;
		}
		Doc oldDoc;
		Doc newDoc;
		Doc ours;
		std::string problem;
		if (!ParseDoc(oldText, types, oldDoc, problem))
		{
			result.error = "the old prefab: " + problem;
			return result;
		}
		if (!ParseDoc(newText, types, newDoc, problem))
		{
			result.error = "the new prefab: " + problem;
			return result;
		}
		std::vector<ecs::Entity> all{root};
		const std::vector<ecs::Entity> below = ecs::DescendantsOf(registry, root);
		all.insert(all.end(), below.begin(), below.end());
		ecs::Issues issues;
		const std::string oursText = CopyTrees(registry, types, std::span<const ecs::Entity>(&root, 1), issues);
		if (oursText.empty())
		{
			result.error = issues.errors.empty() ? "the copy can't be read" : issues.errors.front().message;
			return result;
		}
		if (!ParseDoc(oursText, types, ours, problem))
		{
			result.error = "the copy: " + problem;
			return result;
		}
		if (ours.nodes.size() != all.size())
		{
			result.error = "the copy can't be read";
			return result;
		}
		const std::int64_t rootPart = ours.nodes.front().part;
		if (rootPart >= kLoose || oldDoc.nodes.front().part != rootPart || newDoc.nodes.front().part != rootPart)
		{
			result.error = "the copy was made before the prefab had part numbers; use Revert to prefab once";
			return result;
		}

		// ours.nodes is in the order of all: CopyTrees saves the root and then DescendantsOf, in that order.
		PartIds ids;
		for (std::size_t i = 0; i < all.size(); ++i)
			ids.Add(ours.nodes[i].part, all[i]);
		const auto fail = [&](const ecs::Issues& found)
		{
			if (result.error.empty() && !found.errors.empty())
				result.error = found.errors.front().path + ": " + found.errors.front().message;
		};
		const auto apply = [&](ecs::Entity entity, const std::string& component, const Step& step)
		{
			const ecs::TypeInfo* info = types.Find(component);
			if (info == nullptr) return;
			if (step.kind == Step::Kind::Remove)
			{
				if (info->Has(registry, entity))
				{
					info->Remove(registry, entity);
					result.changed = true;
				}
			}
			else if (step.kind == Step::Kind::Load)
			{
				ecs::Issues found;
				if (info->Load(registry, entity, step.value, ids, found, component)) result.changed = true;
				fail(found);
			}
		};

		// 1. New entities of the prefab (not in the old prefab, not in the copy), made first so references find them.
		std::vector<const Node*> created;
		for (const Node& node : newDoc.nodes)
		{
			if (ours.Find(node.part) != nullptr || oldDoc.Find(node.part) != nullptr) continue;
			const ecs::Entity entity = registry.Create();
			ids.Add(node.part, entity);
			created.push_back(&node);
			result.changed = true;
		}

		// 2. Entities in both: merge component by component.
		for (const Node& node : newDoc.nodes)
		{
			const Node* y = ours.Find(node.part);
			if (y == nullptr) continue;
			const Node* o = oldDoc.Find(node.part);
			const bool isRoot = node.part == rootPart;
			const ecs::Entity entity = *ids.EntityOf(node.part);
			std::vector<std::string> names;
			for (const Node* source : {o, &node, y})
				if (source != nullptr)
					for (const auto& member : source->components)
						if (std::find(names.begin(), names.end(), member.first) == names.end())
							names.push_back(member.first);
			for (const std::string& component : names)
			{
				if (component == "PrefabPart" || (isRoot && IsRootOnlyKept(component))) continue;
				const JsonValue* ov = o == nullptr ? nullptr : FindIn(o->components, component);
				const JsonValue* nv = FindIn(node.components, component);
				const JsonValue* yv = FindIn(y->components, component);
				apply(entity, component, MergeComponent(ov, nv, yv));
			}
			// The name is a tweak like any other, except on the root, whose name the copy owns.
			if (!isRoot && o != nullptr && y->name == o->name && node.name != y->name)
			{
				SetName(registry, entity, node.name);
				result.changed = true;
			}
			// Moved to another parent in the prefab, and not moved by the copy.
			if (!isRoot && o != nullptr && y->parent == o->parent && node.parent != o->parent && node.parent)
			{
				if (const auto parent = ids.EntityOf(*node.parent))
					if (SetParent(registry, entity, *parent)) result.changed = true;
			}
		}

		// 3. The new entities' components, names and places.
		for (const Node* node : created)
		{
			const ecs::Entity entity = *ids.EntityOf(node->part);
			if (node->name) SetName(registry, entity, node->name);
			if (node->hadStableId) registry.Add<ecs::StableId>(entity);
			for (const auto& [component, value] : node->components)
				apply(entity, component, Step{Step::Kind::Load, value});
			ecs::Entity parent = root;
			if (node->parent)
				if (const auto found = ids.EntityOf(*node->parent)) parent = *found;
			(void)SetParent(registry, entity, parent);
		}

		std::vector<ecs::Entity> madeEntities;
		for (const Node* node : created)
			madeEntities.push_back(*ids.EntityOf(node->part));
		(void)ecs::RenumberStableIds(registry, madeEntities);

		// 4. Entities the prefab dropped: removed, unless the copy edited them.
		std::unordered_set<ecs::Entity> removing; // for lookups only; the loops below go in prefab order
		std::vector<ecs::Entity> removingInOrder;
		for (const Node& node : oldDoc.nodes)
		{
			if (newDoc.Find(node.part) != nullptr || node.part == rootPart) continue;
			const Node* y = ours.Find(node.part);
			if (y == nullptr) continue;
			if (y->components == node.components && y->name == node.name)
			{
				removing.insert(*ids.EntityOf(node.part));
				removingInOrder.push_back(*ids.EntityOf(node.part));
			}
			else
				++result.keptEdited;
		}
		for (const ecs::Entity entity : removingInOrder)
		{
			ecs::Entity parent = root;
			if (const auto up = ParentOf(registry, entity)) parent = *up;
			while (removing.contains(parent))
				parent = ParentOf(registry, parent).value_or(root);
			for (const ecs::Entity child : ecs::ChildrenOf(registry, entity))
				if (!removing.contains(child)) (void)SetParent(registry, child, parent);
		}
		for (const ecs::Entity entity : removingInOrder)
			if (registry.IsAlive(entity))
			{
				DestroyTree(registry, entity);
				result.changed = true;
			}

		result.ok = result.error.empty();
		return result;
	}
} // namespace engine::editor
