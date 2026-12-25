#include "ecs/enginecomponents.hpp"

#include <array>
#include <cstdint>

#include "collision/colliders.hpp"
#include "collision/physics.hpp"
#include "collision/platforms.hpp"
#include "ecs/hierarchy.hpp"
#include "ecs/lifetime.hpp"
#include "ecs/locked.hpp"
#include "ecs/name.hpp"
#include "ecs/particles.hpp"
#include "ecs/prefabinstance.hpp"
#include "ecs/prefabpart.hpp"
#include "ecs/stableid.hpp"
#include "graphics/animator.hpp"
#include "graphics/clip.hpp"
#include "graphics/font.hpp"
#include "graphics/hidden.hpp"
#include "graphics/interpolation.hpp"
#include "graphics/light.hpp"
#include "graphics/roomzone.hpp"
#include "graphics/screenspace.hpp"
#include "graphics/shape.hpp"
#include "graphics/sprite.hpp"
#include "grid/gridactor.hpp"
#include "grid/wander.hpp"
#include "maps/maps.hpp"
#include "maps/portals.hpp"
#include "tilemap/tilemap.hpp"
#include "ui/ninepatch.hpp"
#include "ui/ui.hpp"

namespace engine::ecs
{
	namespace
	{
		// Reads member key of an object into target through its codec, naming the key in an error.
		template <typename T>
		bool LoadMember(const core::JsonValue& object, std::string_view key, T& target, const IEntityIds& ids,
		                std::string& error)
		{
			const core::JsonValue* member = object.Find(key);
			if (member == nullptr)
			{
				return true; // missing keeps the default
			}
			std::string memberError;
			if (!FieldCodec<T>::Load(target, *member, ids, memberError))
			{
				error = "." + std::string(key) + " " + memberError;
				return false;
			}
			return true;
		}

		bool ExpectObject(const core::JsonValue& in, std::string& error)
		{
			if (!in.IsObject())
			{
				error = detail::Expected("an object", in);
				return false;
			}
			return true;
		}
	} // namespace

	bool FieldCodec<graphics::Color>::Save(const graphics::Color& value, const IEntityIds&, core::JsonValue& out,
	                                       std::string&)
	{
		core::JsonValue array = core::JsonValue::Array();
		array.Append(value.r);
		array.Append(value.g);
		array.Append(value.b);
		if (value.a != 255) array.Append(value.a);
		out = std::move(array);
		return true;
	}

	bool FieldCodec<graphics::Color>::Load(graphics::Color& value, const core::JsonValue& in, const IEntityIds& ids,
	                                       std::string& error)
	{
		const core::JsonArray* array = in.AsArray();
		if (array == nullptr || (array->size() != 3 && array->size() != 4))
		{
			error = "expected an array of 3 or 4 numbers [r, g, b] or [r, g, b, a]";
			return false;
		}
		graphics::Color loaded;
		std::array<std::uint8_t*, 4> channels = {&loaded.r, &loaded.g, &loaded.b, &loaded.a};
		for (std::size_t i = 0; i < array->size(); ++i)
		{
			std::string channelError;
			if (!FieldCodec<std::uint8_t>::Load(*channels[i], (*array)[i], ids, channelError))
			{
				error = "[" + std::to_string(i) + "] " + channelError;
				return false;
			}
		}
		value = loaded;
		return true;
	}

	bool FieldCodec<graphics::Position>::Save(const graphics::Position& value, const IEntityIds& ids,
	                                          core::JsonValue& out, std::string& error)
	{
		core::JsonValue object = core::JsonValue::Object();
		core::JsonValue x;
		core::JsonValue y;
		if (!FieldCodec<float>::Save(value.x, ids, x, error) || !FieldCodec<float>::Save(value.y, ids, y, error))
		{
			return false;
		}
		object.Set("x", std::move(x));
		object.Set("y", std::move(y));
		out = std::move(object);
		return true;
	}

	bool FieldCodec<graphics::Position>::Load(graphics::Position& value, const core::JsonValue& in,
	                                          const IEntityIds& ids, std::string& error)
	{
		if (!ExpectObject(in, error)) return false;
		graphics::Position loaded = value;
		if (!LoadMember(in, "x", loaded.x, ids, error) || !LoadMember(in, "y", loaded.y, ids, error)) return false;
		value = loaded;
		return true;
	}

	bool FieldCodec<graphics::Scale>::Save(const graphics::Scale& value, const IEntityIds& ids, core::JsonValue& out,
	                                       std::string& error)
	{
		core::JsonValue object = core::JsonValue::Object();
		core::JsonValue x;
		core::JsonValue y;
		if (!FieldCodec<float>::Save(value.x, ids, x, error) || !FieldCodec<float>::Save(value.y, ids, y, error))
		{
			return false;
		}
		object.Set("x", std::move(x));
		object.Set("y", std::move(y));
		out = std::move(object);
		return true;
	}

	bool FieldCodec<graphics::Scale>::Load(graphics::Scale& value, const core::JsonValue& in, const IEntityIds& ids,
	                                       std::string& error)
	{
		if (!ExpectObject(in, error)) return false;
		graphics::Scale loaded = value;
		if (!LoadMember(in, "x", loaded.x, ids, error) || !LoadMember(in, "y", loaded.y, ids, error)) return false;
		value = loaded;
		return true;
	}

	bool FieldCodec<graphics::PixelRect>::Save(const graphics::PixelRect& value, const IEntityIds& ids,
	                                           core::JsonValue& out, std::string& error)
	{
		core::JsonValue object = core::JsonValue::Object();
		const std::array<std::pair<const char*, int>, 4> members = {
		    {{"x", value.x}, {"y", value.y}, {"width", value.width}, {"height", value.height}}};
		for (const auto& [key, number] : members)
		{
			core::JsonValue json;
			if (!FieldCodec<int>::Save(number, ids, json, error)) return false;
			object.Set(key, std::move(json));
		}
		out = std::move(object);
		return true;
	}

	bool FieldCodec<graphics::PixelRect>::Load(graphics::PixelRect& value, const core::JsonValue& in,
	                                           const IEntityIds& ids, std::string& error)
	{
		if (!ExpectObject(in, error)) return false;
		graphics::PixelRect loaded = value;
		if (!LoadMember(in, "x", loaded.x, ids, error) || !LoadMember(in, "y", loaded.y, ids, error) ||
		    !LoadMember(in, "width", loaded.width, ids, error) || !LoadMember(in, "height", loaded.height, ids, error))
		{
			return false;
		}
		value = loaded;
		return true;
	}

	void RegisterEngineComponents(TypeRegistry& types)
	{
		using namespace graphics;
		types.Register<Name>("Name").Field("value", &Name::value);
		types.Register<PrefabInstance>("PrefabInstance").Field("name", &PrefabInstance::name)
		    .Field("base", &PrefabInstance::base);
		types.Register<PrefabPart>("PrefabPart").Field("id", &PrefabPart::id);
		types.Register<Parent>("Parent").Field("entity", &Parent::entity);
		types.Register<Transform>("Transform")
		    .Field("position", &Transform::position)
		    .Field("rotation", &Transform::rotation, {.tooltip = "degrees, clockwise"})
		    .Field("scale", &Transform::scale);
		types.Register<LocalTransform>("LocalTransform")
		    .Field("position", &LocalTransform::position)
		    .Field("rotation", &LocalTransform::rotation, {.tooltip = "degrees, clockwise"})
		    .Field("scale", &LocalTransform::scale);
		types.Register<Shape>("Shape")
		    .EnumField("kind", &Shape::kind, {{"Rectangle", ShapeKind::Rectangle}, {"Circle", ShapeKind::Circle}})
		    .Field("width", &Shape::width)
		    .Field("height", &Shape::height)
		    .Field("radius", &Shape::radius)
		    .Field("color", &Shape::color)
		    .Field("layer", &Shape::layer)
		    .EnumField("blend", &Shape::blend, {{"Alpha", BlendMode::Alpha}, {"Additive", BlendMode::Additive}});
		types.Register<Light>("Light")
		    .Field("radius", &Light::radius, {.tooltip = "world units; how far the light reaches"})
		    .Field("color", &Light::color)
		    .Field("intensity", &Light::intensity, {.tooltip = "0-1"})
		    .EnumField("falloff", &Light::falloff,
		               {{"Smooth", LightFalloff::Smooth}, {"Linear", LightFalloff::Linear}, {"Hard", LightFalloff::Hard}})
		    .Field("flicker", &Light::flicker, {.tooltip = "0-1: how far the brightness wavers"})
		    .Field("flickerSpeed", &Light::flickerSpeed)
		    .Field("flickerPhase", &Light::flickerPhase);
		types.Register<Sprite>("Sprite")
		    .Field("source", &Sprite::source,
		           {.tooltip = "the part of the atlas to draw; an editor can pick it by sprite name",
		            .assetKind = AssetKind::Sprite})
		    .Field("tint", &Sprite::tint)
		    .Field("layer", &Sprite::layer)
		    .Field("flipX", &Sprite::flipX)
		    .Field("width", &Sprite::width)
		    .Field("height", &Sprite::height)
		    .EnumField("blend", &Sprite::blend, {{"Alpha", BlendMode::Alpha}, {"Additive", BlendMode::Additive}});
		types.Register<tilemap::Tileset>("Tileset")
		    .Field("source", &tilemap::Tileset::source, {.tooltip = "the part of the atlas holding the tiles in equal cells"})
		    .Field("sprite", &tilemap::Tileset::sprite,
		           {.tooltip = "optional sprite name; ResolveTilesetSprites sets source from it"})
		    .Field("tileWidth", &tilemap::Tileset::tileWidth, {.tooltip = "pixels; the size of one map cell"})
		    .Field("tileHeight", &tilemap::Tileset::tileHeight)
		    .Field("flags", &tilemap::Tileset::flags,
		           {.tooltip = "per tile: bit 0 solid, 1 water, 2-5 one-way, 8 and up are the game's own", .bulk = true})
		    .Field("shapes", &tilemap::Tileset::shapes,
		           {.tooltip = "per tile: collision shape, kind in bits 0-7 (1 block, 2 top-only, 3 slope), slope left height in 8-15, right in 16-23", .bulk = true});
		types.Register<tilemap::TileLayer>("TileLayer")
		    .Field("tileset", &tilemap::TileLayer::tileset)
		    .Field("width", &tilemap::TileLayer::width, {.tooltip = "cells across"})
		    .Field("height", &tilemap::TileLayer::height, {.tooltip = "cells down"})
		    .Field("tiles", &tilemap::TileLayer::tiles, {.tooltip = "tile numbers, row by row; 0 is empty", .bulk = true})
		    .Field("layer", &tilemap::TileLayer::layer)
		    .Field("tint", &tilemap::TileLayer::tint)
		    .Field("properties", &tilemap::TileLayer::properties,
		           {.tooltip = "whether its tiles' flags (solid, water...) count for movement"})
		    .Field("ySort", &tilemap::TileLayer::ySort,
		           {.tooltip = "draw its tiles in order of their bottom edge with y-sorted sprites on the same layer"});
		types.Register<grid::GridActor>("GridActor")
		    .Field("column", &grid::GridActor::column, {.tooltip = "the cell it stands on"})
		    .Field("row", &grid::GridActor::row)
		    .EnumField("facing", &grid::GridActor::facing,
		               {{"Up", grid::Direction::Up},
		                {"Down", grid::Direction::Down},
		                {"Left", grid::Direction::Left},
		                {"Right", grid::Direction::Right},
		                {"None", grid::Direction::None}})
		    .Field("speed", &grid::GridActor::speed, {.tooltip = "cells per second walking"})
		    .Field("runSpeed", &grid::GridActor::runSpeed)
		    .Field("solid", &grid::GridActor::solid, {.tooltip = "other actors cannot step onto its cell"})
		    .Field("blockedBy", &grid::GridActor::blockedBy,
		           {.tooltip = "tile flags that stop it: bit 0 solid, 1 water, 2-5 one-way; 8 and up are the game's own"});
		types.Register<grid::Wander>("Wander")
		    .Field("homeColumn", &grid::Wander::homeColumn, {.tooltip = "the middle of its area (used once homeSet is on)"})
		    .Field("homeRow", &grid::Wander::homeRow)
		    .Field("homeSet", &grid::Wander::homeSet, {.tooltip = "off: its own cell on the first update is the home"})
		    .Field("radius", &grid::Wander::radius, {.tooltip = "cells it may stray from home; negative for no limit"})
		    .Field("minPause", &grid::Wander::minPause, {.tooltip = "seconds it stands between steps, at least"})
		    .Field("maxPause", &grid::Wander::maxPause)
		    .Field("onlyOn", &grid::Wander::onlyOn, {.tooltip = "if not 0, it steps only onto cells with one of these tile flags"})
		    .Field("avoid", &grid::Wander::avoid, {.tooltip = "tile flags it never steps onto"});
		const auto facingNames = std::initializer_list<std::pair<std::string_view, grid::Direction>>{
		    {"Up", grid::Direction::Up},
		    {"Down", grid::Direction::Down},
		    {"Left", grid::Direction::Left},
		    {"Right", grid::Direction::Right},
		    {"None", grid::Direction::None}};
		types.Register<maps::MapOwner>("MapOwner")
		    .Field("map", &maps::MapOwner::map, {.tooltip = "the map this entity belongs to; a map change removes it"});
		types.RegisterTag<maps::Persistent>("Persistent");
		types.RegisterTag<maps::WarpTrigger>("WarpTrigger");
		types.Register<maps::Warp>("Warp")
		    .Field("column", &maps::Warp::column, {.tooltip = "the cell that triggers it"})
		    .Field("row", &maps::Warp::row)
		    .Field("toMap", &maps::Warp::toMap)
		    .Field("toColumn", &maps::Warp::toColumn)
		    .Field("toRow", &maps::Warp::toRow)
		    .EnumField("toFacing", &maps::Warp::toFacing, facingNames)
		    .Field("toSpawn", &maps::Warp::toSpawn, {.tooltip = "a SpawnPoint name in the target map; overrides toColumn and toRow"});
		types.Register<maps::Portal>("Portal")
		    .Field("width", &maps::Portal::width, {.tooltip = "world pixels; the top-left is the entity's Transform"})
		    .Field("height", &maps::Portal::height)
		    .Field("toMap", &maps::Portal::toMap)
		    .Field("toSpawn", &maps::Portal::toSpawn, {.tooltip = "a FreeSpawn name in the target map"});
		types.Register<maps::FreeSpawn>("FreeSpawn")
		    .Field("name", &maps::FreeSpawn::name, {.tooltip = "where a body arrives; the position is the entity's Transform"})
		    .Field("facing", &maps::FreeSpawn::facing, {.tooltip = "1 right, -1 left; the game uses it"});
		types.RegisterTag<maps::PortalTrigger>("PortalTrigger");
		types.Register<maps::SpawnPoint>("SpawnPoint")
		    .Field("name", &maps::SpawnPoint::name)
		    .Field("column", &maps::SpawnPoint::column)
		    .Field("row", &maps::SpawnPoint::row)
		    .EnumField("facing", &maps::SpawnPoint::facing, facingNames);
		types.Register<YSort>("YSort").Field("offset", &YSort::offset,
		                                     {.tooltip = "added to the sprite's bottom edge to decide what it stands in front of"});
		types.Register<ClipRect>("ClipRect").Field("rect", &ClipRect::rect);
		types.RegisterTag<ScreenSpace>("ScreenSpace");
		types.RegisterTag<Hidden>("Hidden");
		types.RegisterTag<ecs::Locked>("Locked");
		types.Register<Text>("Text")
		    .Field("value", &Text::value)
		    .Field("color", &Text::color)
		    .Field("layer", &Text::layer)
		    .Field("scale", &Text::scale)
		    .Field("wrapWidth", &Text::wrapWidth)
		    .EnumField("align", &Text::align,
		               {{"Left", Align::Left}, {"Centre", Align::Centre}, {"Right", Align::Right}})
		    .Field("markup", &Text::markup)
		    .Field("visibleBytes", &Text::visibleBytes)
		    .Field("shadowColor", &Text::shadowColor)
		    .Field("shadowX", &Text::shadowX)
		    .Field("shadowY", &Text::shadowY)
		    .Field("outlineColor", &Text::outlineColor)
		    .Field("outlineWidth", &Text::outlineWidth);
		types.Register<ui::NinePatch>("NinePatch")
		    .Field("source", &ui::NinePatch::source)
		    .Field("left", &ui::NinePatch::left)
		    .Field("right", &ui::NinePatch::right)
		    .Field("top", &ui::NinePatch::top)
		    .Field("bottom", &ui::NinePatch::bottom)
		    .Field("width", &ui::NinePatch::width)
		    .Field("height", &ui::NinePatch::height)
		    .Field("tint", &ui::NinePatch::tint)
		    .Field("layer", &ui::NinePatch::layer);
		types.Register<StableId>("StableId")
		    .Field("value", &StableId::value, {.tooltip = "names this entity in save files; assigned by the editor, keep it"});
		types.Register<Lifetime>("Lifetime")
		    .Field("updates", &Lifetime::updates, {.tooltip = "fixed updates left; destroyed when it reaches 0"});
		types.Register<ParticleEmitter>("ParticleEmitter")
		    .Field("active", &ParticleEmitter::active, {.tooltip = "false stops the steady stream; bursts still go off"})
		    .Field("rate", &ParticleEmitter::rate, {.tooltip = "particles per second"})
		    .Field("lifeMin", &ParticleEmitter::lifeMin)
		    .Field("lifeMax", &ParticleEmitter::lifeMax)
		    .Field("speedMin", &ParticleEmitter::speedMin)
		    .Field("speedMax", &ParticleEmitter::speedMax)
		    .Field("angle", &ParticleEmitter::angle, {.tooltip = "degrees, 0 is right, clockwise; -90 is up"})
		    .Field("spread", &ParticleEmitter::spread, {.tooltip = "width of the cone in degrees; 360 is every way"})
		    .Field("sizeMin", &ParticleEmitter::sizeMin)
		    .Field("sizeMax", &ParticleEmitter::sizeMax)
		    .Field("endScale", &ParticleEmitter::endScale, {.tooltip = "size at the end of life, times the size at birth"})
		    .Field("startColor", &ParticleEmitter::startColor)
		    .Field("endColor", &ParticleEmitter::endColor)
		    .Field("gravityX", &ParticleEmitter::gravityX)
		    .Field("gravityY", &ParticleEmitter::gravityY)
		    .Field("layer", &ParticleEmitter::layer)
		    .EnumField("blend", &ParticleEmitter::blend, {{"Alpha", BlendMode::Alpha}, {"Additive", BlendMode::Additive}})
		    .Field("burst", &ParticleEmitter::burst, {.tooltip = "particles to spawn on the next update"})
		    .Field("ownParticles", &ParticleEmitter::ownParticles,
		           {.tooltip = "particles are destroyed with this emitter, e.g. when its room unloads"});
		types.Register<Animator>("Animator")
		    .Field("graph", &Animator::graphName,
		           {.tooltip = "name of an animator graph in the AnimatorGraphs resource; the Sprite gets its clips"});
		types.Register<Particle>("Particle").Runtime();
		types.Register<KillOutside>("KillOutside")
		    .Field("margin", &KillOutside::margin, {.tooltip = "world units outside the kill area before it is destroyed"});
		types.Register<RoomZone>("RoomZone")
		    .Field("width", &RoomZone::width, {.tooltip = "world pixels; the top-left is the entity's Transform"})
		    .Field("height", &RoomZone::height)
		    .Field("transition", &RoomZone::transition, {.tooltip = "seconds to glide in; 0 cuts, negative uses the default"});
		types.Register<collision::Collider>("Collider")
		    .EnumField("kind", &collision::Collider::kind,
		               {{"Box", collision::ColliderKind::Box}, {"Circle", collision::ColliderKind::Circle}})
		    .Field("offsetX", &collision::Collider::offsetX)
		    .Field("offsetY", &collision::Collider::offsetY)
		    .Field("width", &collision::Collider::width)
		    .Field("height", &collision::Collider::height)
		    .Field("radius", &collision::Collider::radius)
		    .Field("layer", &collision::Collider::layer);
		types.Register<collision::Velocity>("Velocity")
		    .Field("x", &collision::Velocity::x, {.tooltip = "world units per second"})
		    .Field("y", &collision::Velocity::y);
		types.Register<collision::RigidBody>("RigidBody")
		    .Field("gravityScale", &collision::RigidBody::gravityScale)
		    .Field("drag", &collision::RigidBody::drag, {.tooltip = "fraction of speed lost per second"})
		    .Field("bounce", &collision::RigidBody::bounce, {.tooltip = "0 stops dead, 1 comes back as fast"})
		    .Field("maxSpeed", &collision::RigidBody::maxSpeed, {.tooltip = "0 for no limit"})
		    .Field("collide", &collision::RigidBody::collide);
		types.Register<collision::BodyContacts>("BodyContacts").Runtime();
		types.Register<collision::WaterZone>("WaterZone")
		    .Field("width", &collision::WaterZone::width, {.tooltip = "world pixels; the top-left is the entity's Transform"})
		    .Field("height", &collision::WaterZone::height)
		    .Field("gravityScale", &collision::WaterZone::gravityScale, {.tooltip = "times the body's gravity while inside; 0 floats"})
		    .Field("drag", &collision::WaterZone::drag, {.tooltip = "added to the body's drag while inside"})
		    .Field("maxSpeed", &collision::WaterZone::maxSpeed, {.tooltip = "0 for no extra limit"});
		types.Register<collision::Submerged>("Submerged").Runtime();
		types.RegisterTag<collision::PlatformRider>("PlatformRider");
		types.RegisterTag<collision::Pushable>("Pushable");
		types.Register<ui::Hitbox>("Hitbox")
		    .Field("width", &ui::Hitbox::width)
		    .Field("height", &ui::Hitbox::height)
		    .Field("layer", &ui::Hitbox::layer)
		    .Field("blocksBelow", &ui::Hitbox::blocksBelow);
		types.Register<ui::Interactable>("Interactable").Field("enabled", &ui::Interactable::enabled);
		types.Register<ui::FocusOrder>("FocusOrder").Field("order", &ui::FocusOrder::order);
		types.Register<ui::ScrollView>("ScrollView")
		    .Field("content", &ui::ScrollView::content)
		    .Field("viewHeight", &ui::ScrollView::viewHeight)
		    .Field("contentHeight", &ui::ScrollView::contentHeight)
		    .Field("offset", &ui::ScrollView::offset)
		    .Field("wheelStep", &ui::ScrollView::wheelStep)
		    .Field("dragThreshold", &ui::ScrollView::dragThreshold)
		    .Field("padSpeed", &ui::ScrollView::padSpeed);
		types.Register<Interpolation>("Interpolation").Runtime();
	}
} // namespace engine::ecs
