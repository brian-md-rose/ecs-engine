#include "graphics/drawbatch.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

#include "ecs/entity.hpp"
#include "ecs/hierarchy.hpp"
#include "ecs/registry.hpp"
#include "graphics/ancestry.hpp"
#include "graphics/clip.hpp"
#include "graphics/interpolation.hpp"
#include "graphics/screenspace.hpp"
#include "graphics/sprite.hpp"
#include "tilemap/tilemap.hpp"

namespace engine::graphics
{
	namespace
	{
		[[nodiscard]] bool Overlaps(Position topLeft, float width, float height, const Camera& camera)
		{
			return topLeft.x < static_cast<float>(camera.logicalWidth) && topLeft.x + width > 0.0f &&
			       topLeft.y < static_cast<float>(camera.logicalHeight) && topLeft.y + height > 0.0f;
		}

		// Whether a width x height box at topLeft overlaps rect.
		[[nodiscard]] bool OverlapsRect(Position topLeft, float width, float height, const PixelRect& rect)
		{
			return topLeft.x < static_cast<float>(rect.x + rect.width) &&
			       topLeft.x + width > static_cast<float>(rect.x) &&
			       topLeft.y < static_cast<float>(rect.y + rect.height) &&
			       topLeft.y + height > static_cast<float>(rect.y);
		}

		[[nodiscard]] Position Snap(Position position)
		{
			return {std::floor(position.x + 0.5f), std::floor(position.y + 0.5f)};
		}

		[[nodiscard]] float Radians(float degrees)
		{
			return degrees * (std::numbers::pi_v<float> / 180.0f);
		}

		[[nodiscard]] bool IsPlain(float rotation, Scale k)
		{
			return rotation == 0.0f && k.x == 1.0f && k.y == 1.0f;
		}

		// A turn: the cosine and sine of rotation degrees.
		struct Turn
		{
			float c = 1.0f;
			float s = 0.0f;
		};
		[[nodiscard]] Turn TurnOf(float rotation)
		{
			if (rotation == 0.0f) return {};
			return {std::cos(Radians(rotation)), std::sin(Radians(rotation))};
		}

		// The point at (dx, dy) from centre, stretched by k and then turned.
		[[nodiscard]] Position FromCentre(Position centre, Turn turn, Scale k, float dx, float dy)
		{
			const float sx = dx * k.x;
			const float sy = dy * k.y;
			return {centre.x + sx * turn.c - sy * turn.s, centre.y + sx * turn.s + sy * turn.c};
		}

		// The corners (top-left, top-right, bottom-right, bottom-left) of a width x height box at topLeft
		// after it is stretched and turned about its centre. Exactly the box's own corners when plain.
		[[nodiscard]] std::array<Position, 4> BoxCorners(Position topLeft, float width, float height, float rotation,
		                                                 Scale k)
		{
			if (IsPlain(rotation, k))
			{
				return {{{topLeft.x, topLeft.y},
				         {topLeft.x + width, topLeft.y},
				         {topLeft.x + width, topLeft.y + height},
				         {topLeft.x, topLeft.y + height}}};
			}
			const Turn turn = TurnOf(rotation);
			const float halfWidth = width * 0.5f;
			const float halfHeight = height * 0.5f;
			const Position centre{topLeft.x + halfWidth, topLeft.y + halfHeight};
			return {{FromCentre(centre, turn, k, -halfWidth, -halfHeight),
			         FromCentre(centre, turn, k, halfWidth, -halfHeight),
			         FromCentre(centre, turn, k, halfWidth, halfHeight),
			         FromCentre(centre, turn, k, -halfWidth, halfHeight)}};
		}

		// The box (top-left and size) that surrounds a width x height box at topLeft after it is stretched
		// and turned about its centre. The box itself when there is neither.
		struct Extent
		{
			Position topLeft;
			float width = 0.0f;
			float height = 0.0f;
		};
		[[nodiscard]] Extent Surround(Position topLeft, float width, float height, float rotation, Scale k)
		{
			if (IsPlain(rotation, k)) return {topLeft, width, height};
			const auto [a, b, d, e] = BoxCorners(topLeft, width, height, rotation, k);
			const float left = std::min({a.x, b.x, d.x, e.x});
			const float right = std::max({a.x, b.x, d.x, e.x});
			const float top = std::min({a.y, b.y, d.y, e.y});
			const float bottom = std::max({a.y, b.y, d.y, e.y});
			return {{left, top}, right - left, bottom - top};
		}

		[[nodiscard]] std::uint8_t Multiply(std::uint8_t a, std::uint8_t b)
		{
			return static_cast<std::uint8_t>((static_cast<unsigned>(a) * static_cast<unsigned>(b) + 127u) / 255u);
		}

		[[nodiscard]] Color Multiply(Color a, Color b)
		{
			return {Multiply(a.r, b.r), Multiply(a.g, b.g), Multiply(a.b, b.b), Multiply(a.a, b.a)};
		}
	} // namespace

	void DrawBatch::Build(ecs::Registry& registry, const Camera& camera)
	{
		Build(registry, BatchSettings{.camera = camera});
	}

	void DrawBatch::Build(ecs::Registry& registry, const BatchSettings& settings)
	{
		entries.clear();
		polygonPoints.clear();
		runs.clear();
		lights.clear();
		vertices.clear();
		indices.clear();
		const Camera& camera = settings.camera;
		const bool hasAtlas = settings.atlasWidth > 0 && settings.atlasHeight > 0;

		// Where an entity is drawn: blended between updates if it has an Interpolation.
		const auto worldPosition = [&registry, alpha = settings.alpha](ecs::Entity entity, const Transform& transform)
		{
			const Interpolation* interpolation = registry.TryGetComponent<Interpolation>(entity);
			return interpolation == nullptr ? transform.position
			                                : InterpolatedPosition(transform, *interpolation, alpha);
		};

		// Where entity's top-left lands on the screen, the zoom it is drawn at, and the clip it is drawn
		// inside. The camera places and magnifies world-space entities; screen-space ones stay where
		// their Transform says, at 1. The clip is its own and its ancestors' ClipRect rects, intersected.
		struct Placement
		{
			Position screen;
			int zoom = 1;
			bool clipped = false;
			PixelRect clip;
			bool hidden = false; // it or an ancestor has Hidden: nothing is drawn
		};
		const auto place = [&registry, &camera, &worldPosition](ecs::Entity entity, const Transform& transform)
		{
			const Position world = worldPosition(entity, transform);
			const detail::Ancestry ancestry = detail::ResolveAncestry(registry, entity);
			if (ancestry.screenSpace)
			{
				return Placement{.screen = world, .zoom = 1, .clipped = ancestry.clipped, .clip = ancestry.clip,
				                 .hidden = ancestry.hidden};
			}
			return Placement{.screen = camera.WorldToScreen(world),
			                 .zoom = camera.EffectiveZoom(),
			                 .clipped = ancestry.clipped,
			                 .clip = ancestry.clip,
			                 .hidden = ancestry.hidden};
		};
		// Whether a width x height box at topLeft shows: inside the view and inside its clip.
		const auto visible = [&camera](const Placement& placement, Position topLeft, float width, float height)
		{
			return Overlaps(topLeft, width, height, camera) &&
			       (!placement.clipped || OverlapsRect(topLeft, width, height, placement.clip));
		};

		// Puts text's glyphs, laid out from placement, into the entries. Nothing without an atlas and a font.
		const auto emitText = [this, &settings, hasAtlas, &visible](const Placement& placement, const Text& text)
		{
			if (!hasAtlas || settings.font == nullptr || placement.hidden) return;
			const BitmapFont& font = *settings.font;
			// Zoom magnifies the text as a whole: its glyphs, spacing and wrap width.
			const int scale = std::max(text.scale, 1) * placement.zoom;
			glyphs.clear();
			coloredGlyphs.clear();
			if (text.markup)
			{
				const MarkupText markup = ParseMarkup(text.value);
				const std::size_t visibleBytes =
				    text.visibleBytes < 0 ? std::numeric_limits<std::size_t>::max()
				                          : static_cast<std::size_t>(text.visibleBytes);
				LayoutMarkupText(font, markup, Snap(placement.screen), scale, text.wrapWidth * placement.zoom,
				                 text.align, text.color, visibleBytes, coloredGlyphs);
				for (const ColoredGlyphQuad& colored : coloredGlyphs)
					glyphs.push_back(colored.quad);
			}
			else
			{
				LayoutText(font, text.value, Snap(placement.screen), scale, text.wrapWidth * placement.zoom,
				           text.align, glyphs);
			}
			// One pass over the glyphs, shifted by (dx, dy) and, if given, all in one colour. Passes go in the
			// order outline, shadow, text, so each lies under the next (entries of a layer keep their order).
			const auto pass = [&](int dx, int dy, const Color* flat)
			{
				const auto shift = Position{static_cast<float>(dx * placement.zoom),
				                            static_cast<float>(dy * placement.zoom)};
				for (std::size_t glyphIndex = 0; glyphIndex < glyphs.size(); ++glyphIndex)
				{
					const GlyphQuad& glyph = glyphs[glyphIndex];
					const Color glyphColor =
					    flat != nullptr ? *flat : (text.markup ? coloredGlyphs[glyphIndex].color : text.color);
					const auto width = static_cast<float>(glyph.source.width * scale);
					const auto height = static_cast<float>(glyph.source.height * scale);
					const Position at{glyph.screen.x + shift.x, glyph.screen.y + shift.y};
					if (!visible(placement, at, width, height)) continue;
					entries.push_back({.screen = at,
					                   .layer = text.layer,
					                   .sortY = text.depth,
					                   .color = glyphColor,
					                   .clipped = placement.clipped,
					                   .clip = placement.clip,
					                   .textured = true,
					                   .source = glyph.source,
					                   .size = {width, height}});
				}
			};
			if (text.outlineWidth > 0)
			{
				const int w = text.outlineWidth;
				for (const int dy : {-w, 0, w})
					for (const int dx : {-w, 0, w})
						if (dx != 0 || dy != 0) pass(dx, dy, &text.outlineColor);
			}
			if (text.shadowX != 0 || text.shadowY != 0) pass(text.shadowX, text.shadowY, &text.shadowColor);
			pass(0, 0, nullptr);
		};

		const auto collectShape =
		    [this, &place, &visible](ecs::Entity entity, const Transform& transform, const Shape& shape)
		{
			const Placement placement = place(entity, transform);
			if (placement.hidden) return;
			Shape drawn = shape;
			const auto factor = static_cast<float>(placement.zoom);
			drawn.width *= factor;
			drawn.height *= factor;
			drawn.radius *= factor;
			const Extent extent = Surround(placement.screen, drawn.BoundsWidth(), drawn.BoundsHeight(),
			                               transform.rotation, transform.scale);
			if (!visible(placement, extent.topLeft, extent.width, extent.height)) return;
			entries.push_back({.screen = placement.screen,
			                   .layer = shape.layer,
			                   .color = shape.color,
			                   .clipped = placement.clipped,
			                   .clip = placement.clip,
			                   .shape = drawn,
			                   .rotation = transform.rotation,
			                   .scale = transform.scale,
			                   .blend = shape.blend});
		};
		registry.Each<Transform, Shape>(collectShape);

		if (settings.collectLights)
		{
			candidates.clear();
			const float middleX = static_cast<float>(camera.logicalWidth) * 0.5f;
			const float middleY = static_cast<float>(camera.logicalHeight) * 0.5f;
			registry.Each<Transform, Light>(
			    [&](ecs::Entity entity, const Transform& transform, const Light& light)
			{
				const Placement placement = place(entity, transform);
				if (placement.hidden || light.radius <= 0.0f) return;
				const float radius = light.radius * static_cast<float>(placement.zoom);
				if (!visible(placement, {placement.screen.x - radius, placement.screen.y - radius}, radius * 2.0f,
				             radius * 2.0f))
					return;
				const float strength = std::clamp(light.intensity, 0.0f, 1.0f) * FlickerFactor(light, settings.lightTime);
				const auto scaled = [strength](std::uint8_t channel)
				{
					return static_cast<std::uint8_t>(std::lround(static_cast<float>(channel) * strength));
				};
				const float dx = placement.screen.x - middleX;
				const float dy = placement.screen.y - middleY;
				candidates.push_back({{.center = placement.screen,
				                       .radius = radius,
				                       .color = {scaled(light.color.r), scaled(light.color.g), scaled(light.color.b), 255},
				                       .falloff = light.falloff},
				                      dx * dx + dy * dy});
			});
			// Ties on distance go by position, so which lights make the cut never depends on the registry's order.
			std::ranges::sort(candidates,
			                  [](const LightCandidate& a, const LightCandidate& b)
			{
				if (a.distance != b.distance) return a.distance < b.distance;
				if (a.quad.center.y != b.quad.center.y) return a.quad.center.y < b.quad.center.y;
				if (a.quad.center.x != b.quad.center.x) return a.quad.center.x < b.quad.center.x;
				return a.quad.radius < b.quad.radius;
			});
			const auto keep = static_cast<std::size_t>(std::max(settings.maxLights, 0));
			for (std::size_t i = 0; i < candidates.size() && i < keep; ++i)
				lights.push_back(candidates[i].quad);
		}

		if (hasAtlas)
		{
			const auto collectSprite =
			    [this, &registry, &place, &visible](ecs::Entity entity, const Transform& transform, const Sprite& sprite)
			{
				const Placement placement = place(entity, transform);
				if (placement.hidden) return;
				const Position screen = Snap(placement.screen);
				// Its own size if it has one (stretched), else the picture's, magnified by the zoom.
				const auto width =
				    static_cast<float>((sprite.width > 0 ? sprite.width : sprite.source.width) * placement.zoom);
				const auto height =
				    static_cast<float>((sprite.height > 0 ? sprite.height : sprite.source.height) * placement.zoom);
				const Extent extent = Surround(screen, width, height, transform.rotation, transform.scale);
				if (!visible(placement, extent.topLeft, extent.width, extent.height)) return;
				// By its bottom edge, plus the offset, if it is y-sorted.
				float sortY = kUnsorted;
				if (const auto* ySort = registry.TryGetComponent<YSort>(entity))
					sortY = screen.y + height + ySort->offset * static_cast<float>(placement.zoom);
				entries.push_back({.screen = screen,
				                   .layer = sprite.layer,
				                   .sortY = sortY,
				                   .color = sprite.tint,
				                   .clipped = placement.clipped,
				                   .clip = placement.clip,
				                   .textured = true,
				                   .source = sprite.source,
				                   .size = {width, height},
				                   .flipX = sprite.flipX,
				                   .rotation = transform.rotation,
				                   .scale = transform.scale,
				                   .blend = sprite.blend});
			};
			registry.Each<Transform, Sprite>(collectSprite);

			// Tile layers: only the cells in view become quads, however big the layer is.
			const auto collectTiles = [this, &registry, &place, &visible, &camera](ecs::Entity entity,
			                                                                       const Transform& transform,
			                                                                       const tilemap::TileLayer& layer)
			{
				const auto* tileset = registry.TryGetComponent<tilemap::Tileset>(layer.tileset);
				if (tileset == nullptr || tileset->tileWidth <= 0 || tileset->tileHeight <= 0) return;
				const Placement placement = place(entity, transform);
				if (placement.hidden) return;
				const Position origin = Snap(placement.screen);
				const auto cellWidth = static_cast<float>(tileset->tileWidth * placement.zoom);
				const auto cellHeight = static_cast<float>(tileset->tileHeight * placement.zoom);
				if (cellWidth <= 0.0f || cellHeight <= 0.0f) return;
				// The cells that can show: those overlapping the screen and the clip, if any. Clamped in float before
				// the cast, so a huge position or a tiny zoom cannot overflow an int.
				const auto cellRange = [](float start, float cell, float low, float high, int count)
				{
					const auto limit = static_cast<float>(count);
					const float first = std::clamp(std::floor((low - start) / cell), 0.0f, limit);
					const float last = std::clamp(std::ceil((high - start) / cell), 0.0f, limit);
					return std::pair{static_cast<int>(first), static_cast<int>(last)};
				};
				float left = 0.0f;
				float top = 0.0f;
				float right = static_cast<float>(camera.logicalWidth);
				float bottom = static_cast<float>(camera.logicalHeight);
				if (placement.clipped)
				{
					left = std::max(left, static_cast<float>(placement.clip.x));
					top = std::max(top, static_cast<float>(placement.clip.y));
					right = std::min(right, static_cast<float>(placement.clip.x + placement.clip.width));
					bottom = std::min(bottom, static_cast<float>(placement.clip.y + placement.clip.height));
				}
				const auto [firstColumn, endColumn] = cellRange(origin.x, cellWidth, left, right, layer.width);
				const auto [firstRow, endRow] = cellRange(origin.y, cellHeight, top, bottom, layer.height);
				for (int row = firstRow; row < endRow; ++row)
				{
					for (int column = firstColumn; column < endColumn; ++column)
					{
						const tilemap::TileId id = tilemap::TileAt(layer, {column, row});
						if (id == tilemap::kNoTile) continue;
						const PixelRect source = tileset->Rect(id);
						if (source.width == 0) continue;
						const Position screen{origin.x + static_cast<float>(column) * cellWidth,
						                      origin.y + static_cast<float>(row) * cellHeight};
						if (!visible(placement, screen, cellWidth, cellHeight)) continue;
						entries.push_back({.screen = screen,
						                   .layer = layer.layer,
						                   .sortY = layer.ySort ? screen.y + cellHeight : kUnsorted,
						                   .color = layer.tint,
						                   .clipped = placement.clipped,
						                   .clip = placement.clip,
						                   .textured = true,
						                   .source = source,
						                   .size = {cellWidth, cellHeight}});
					}
				}
			};
			registry.Each<Transform, tilemap::TileLayer>(collectTiles);
		}

		const auto collectText = [&place, &emitText](ecs::Entity entity, const Transform& transform, const Text& text)
		{ emitText(place(entity, transform), text); };
		registry.Each<Transform, Text>(collectText);

		// The game's screen draw list comes last, so within a layer it is above whatever the entities draw, in the
		// order it was added.
		if (settings.screen != nullptr)
		{
			for (const DrawList::Item& item : settings.screen->Items())
			{
				// Where the item shows: inside the view and inside its clip.
				const auto shows = [&](Position topLeft, float width, float height)
				{
					return Overlaps(topLeft, width, height, camera) &&
					       (!item.clipped || OverlapsRect(topLeft, width, height, item.clip));
				};
				if (item.kind == DrawList::Kind::Rect)
				{
					const auto width = static_cast<float>(item.width);
					const auto height = static_cast<float>(item.height);
					if (width <= 0.0f || height <= 0.0f || !shows(item.at, width, height)) continue;
					entries.push_back({.screen = item.at,
					                   .layer = item.layer,
					                   .sortY = item.depth,
					                   .color = item.color,
					                   .clipped = item.clipped,
					                   .clip = item.clip,
					                   .shape = {.kind = ShapeKind::Rectangle,
					                             .width = width,
					                             .height = height,
					                             .color = item.color,
					                             .layer = item.layer}});
				}
				else if (item.kind == DrawList::Kind::Sprite)
				{
					if (!hasAtlas) continue;
					const Position screen = Snap(item.at);
					const auto width = static_cast<float>(item.width > 0 ? item.width : item.source.width);
					const auto height = static_cast<float>(item.height > 0 ? item.height : item.source.height);
					if (width <= 0.0f || height <= 0.0f) continue;
					Position drawnAt = screen;
					Position drawnSize{width, height};
					PixelRect from = item.source;
					if (item.look == SpriteLook::Outline && item.source.width > 0 && item.source.height > 0)
					{
						// One picture pixel more on every side that has a pixel of atlas to spare: that is where the
						// outline lies. (A picture's own size is in pixels of the atlas; width and height may stretch it.)
						const float pixelX = width / static_cast<float>(item.source.width);
						const float pixelY = height / static_cast<float>(item.source.height);
						if (from.x >= 1 && from.x + from.width + 1 <= settings.atlasWidth)
						{
							--from.x;
							from.width += 2;
							drawnAt.x -= pixelX;
							drawnSize.x += 2.0f * pixelX;
						}
						if (from.y >= 1 && from.y + from.height + 1 <= settings.atlasHeight)
						{
							--from.y;
							from.height += 2;
							drawnAt.y -= pixelY;
							drawnSize.y += 2.0f * pixelY;
						}
					}
					// Shown if any of what is drawn is in view, the outline included.
					if (!shows(drawnAt, drawnSize.x, drawnSize.y)) continue;
					entries.push_back({.screen = drawnAt,
					                   .layer = item.layer,
					                   .sortY = item.depth,
					                   .color = item.color,
					                   .clipped = item.clipped,
					                   .clip = item.clip,
					                   .textured = true,
					                   .source = from,
					                   .size = drawnSize,
					                   .flipX = item.flipX,
					                   .look = item.look});
				}
				else if (item.kind == DrawList::Kind::TexturedQuad)
				{
					// Culled by the box round its corners, like a polygon.
					const std::span<const Position> corners = settings.screen->Points(item);
					float left = corners.front().x;
					float right = left;
					float top = corners.front().y;
					float bottom = top;
					for (const Position corner : corners)
					{
						left = std::min(left, corner.x);
						right = std::max(right, corner.x);
						top = std::min(top, corner.y);
						bottom = std::max(bottom, corner.y);
					}
					if (!shows({left, top}, right - left, bottom - top)) continue;
					const std::size_t first = polygonPoints.size();
					polygonPoints.insert(polygonPoints.end(), corners.begin(), corners.end());
					entries.push_back({.screen = {left, top},
					                   .layer = item.layer,
					                   .sortY = item.depth,
					                   .color = item.color,
					                   .clipped = item.clipped,
					                   .clip = item.clip,
					                   .textured = true,
					                   .source = item.source,
					                   .freeQuad = true,
					                   .texture = item.texture,
					                   .textureWidth = item.textureWidth,
					                   .textureHeight = item.textureHeight,
					                   .pointFirst = first,
					                   .pointCount = corners.size()});
				}
				else if (item.kind == DrawList::Kind::Polygon)
				{
					// Culled by the box round its corners.
					const std::span<const Position> corners = settings.screen->Points(item);
					float left = corners.front().x;
					float right = left;
					float top = corners.front().y;
					float bottom = top;
					for (const Position corner : corners)
					{
						left = std::min(left, corner.x);
						right = std::max(right, corner.x);
						top = std::min(top, corner.y);
						bottom = std::max(bottom, corner.y);
					}
					if (!shows({left, top}, right - left, bottom - top)) continue;
					const std::size_t first = polygonPoints.size();
					polygonPoints.insert(polygonPoints.end(), corners.begin(), corners.end());
					entries.push_back({.screen = {left, top},
					                   .layer = item.layer,
					                   .sortY = item.depth,
					                   .color = item.color,
					                   .clipped = item.clipped,
					                   .clip = item.clip,
					                   .polygon = true,
					                   .pointFirst = first,
					                   .pointCount = corners.size()});
				}
				else
				{
					Text& text = listText; // reused, so its string keeps its capacity from frame to frame
					text.value = item.text;
					text.color = item.color;
					text.layer = item.layer;
					text.scale = item.scale;
					text.wrapWidth = item.wrapWidth;
					text.align = item.align;
					text.markup = item.markup;
					text.visibleBytes = item.visibleBytes;
					text.shadowColor = item.shadowColor;
					text.shadowX = item.shadowX;
					text.shadowY = item.shadowY;
					text.outlineColor = item.outlineColor;
					text.outlineWidth = item.outlineWidth;
					text.depth = item.depth;
					emitText(Placement{.screen = item.at, .zoom = 1, .clipped = item.clipped, .clip = item.clip}, text);
				}
			}
		}

		const auto byLayer = [](const Entry& a, const Entry& b)
		{
			return a.layer != b.layer ? a.layer < b.layer : a.sortY < b.sortY;
		};
		std::ranges::stable_sort(entries, byLayer);

		// Shapes sample the middle of the solid pixel, so they come out in their own colour.
		const Position solidUv =
		    hasAtlas
		        ? Position{(static_cast<float>(settings.solid.x) + 0.5f) / static_cast<float>(settings.atlasWidth),
		                   (static_cast<float>(settings.solid.y) + 0.5f) / static_cast<float>(settings.atlasHeight)}
		        : Position{};

		for (Entry entry : entries)
		{
			const auto firstIndex = static_cast<int>(indices.size());
			if (entry.layer < settings.untintedFromLayer) entry.color = Multiply(entry.color, settings.tint);
			if (entry.textured)
			{
				AddQuad(entry, settings);
			}
			else if (entry.polygon)
			{
				AddPolygon(entry, solidUv);
			}
			else if (entry.shape.kind == ShapeKind::Circle)
			{
				AddCircle(entry, solidUv);
			}
			else
			{
				AddRectangle(entry, solidUv);
			}

			// Entries drawn one after another inside the same clip share a run, so the renderer sets
			// the clip once for all of them.
			const bool overlay = settings.collectLights && entry.layer >= settings.overlayFromLayer;
			const bool sameRun = !runs.empty() && runs.back().clipped == entry.clipped && runs.back().look == entry.look && runs.back().texture == entry.texture &&
			                     runs.back().overlay == overlay &&
			                     runs.back().blend == entry.blend &&
			                     (!entry.clipped || runs.back().clip == entry.clip);
			if (!sameRun) runs.push_back({.firstIndex = firstIndex, .clipped = entry.clipped, .clip = entry.clip, .look = entry.look, .texture = entry.texture, .blend = entry.blend,
			                          .overlay = overlay});
			runs.back().indexCount += static_cast<int>(indices.size()) - firstIndex;
		}
	}

	void DrawBatch::AddRectangle(const Entry& entry, Position uv)
	{
		const int first = static_cast<int>(vertices.size());
		const auto corners =
		    BoxCorners(entry.screen, entry.shape.width, entry.shape.height, entry.rotation, entry.scale);
		for (const Position corner : corners)
		{
			vertices.push_back({corner, entry.color, uv});
		}

		for (const int corner : {0, 1, 2, 0, 2, 3})
		{
			indices.push_back(first + corner);
		}
	}

	void DrawBatch::AddPolygon(const Entry& entry, Position uv)
	{
		// A fan from the first corner, one triangle for each corner after the second.
		const int first = static_cast<int>(vertices.size());
		for (std::size_t i = 0; i < entry.pointCount; ++i)
		{
			vertices.push_back({polygonPoints[entry.pointFirst + i], entry.color, uv});
		}
		for (int i = 1; i + 1 < static_cast<int>(entry.pointCount); ++i)
		{
			indices.push_back(first);
			indices.push_back(first + i);
			indices.push_back(first + i + 1);
		}
	}

	int DrawBatch::CircleSegmentsFor(float screenRadius) noexcept
	{
		if (!(screenRadius >= 3.0f)) return 8; // also NaN
		if (screenRadius < 5.0f) return 10;
		if (screenRadius < 8.0f) return 12;
		if (screenRadius < 12.0f) return 16;
		if (screenRadius < 18.0f) return 20;
		return kCircleSegments;
	}

	void DrawBatch::AddCircle(const Entry& entry, Position uv)
	{
		// A fan around the centre: one centre vertex, one rim vertex per segment (fewer for a small circle), and one
		// triangle per segment. A rotation or scale turns and stretches the fan about the centre.
		const int centre = static_cast<int>(vertices.size());
		const float radius = entry.shape.radius;
		const Turn turn = TurnOf(entry.rotation);
		const int segments = CircleSegmentsFor(radius * std::max(std::abs(entry.scale.x), std::abs(entry.scale.y)));
		const Position middle{entry.screen.x + radius, entry.screen.y + radius};

		vertices.push_back({middle, entry.color, uv});
		for (int i = 0; i < segments; ++i)
		{
			const float angle =
			    2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(segments);
			vertices.push_back(
			    {FromCentre(middle, turn, entry.scale, radius * std::cos(angle), radius * std::sin(angle)), entry.color,
			     uv});
		}

		for (int i = 0; i < segments; ++i)
		{
			indices.push_back(centre);
			indices.push_back(centre + 1 + i);
			indices.push_back(centre + 1 + (i + 1) % segments);
		}
	}

	void DrawBatch::AddQuad(const Entry& entry, const BatchSettings& settings)
	{
		const int first = static_cast<int>(vertices.size());
		std::array<Position, 4> corners{};
		float textureWidth = static_cast<float>(settings.atlasWidth);
		float textureHeight = static_cast<float>(settings.atlasHeight);
		if (entry.freeQuad)
		{
			for (std::size_t i = 0; i < corners.size(); ++i) corners[i] = polygonPoints[entry.pointFirst + i];
			textureWidth = static_cast<float>(entry.textureWidth);
			textureHeight = static_cast<float>(entry.textureHeight);
		}
		else
		{
			corners = BoxCorners(entry.screen, entry.size.x, entry.size.y, entry.rotation, entry.scale);
		}

		float u0 = static_cast<float>(entry.source.x) / textureWidth;
		float u1 = static_cast<float>(entry.source.x + entry.source.width) / textureWidth;
		const float v0 = static_cast<float>(entry.source.y) / textureHeight;
		const float v1 = static_cast<float>(entry.source.y + entry.source.height) / textureHeight;
		if (entry.flipX) std::swap(u0, u1);

		vertices.push_back({corners[0], entry.color, {u0, v0}});
		vertices.push_back({corners[1], entry.color, {u1, v0}});
		vertices.push_back({corners[2], entry.color, {u1, v1}});
		vertices.push_back({corners[3], entry.color, {u0, v1}});

		for (const int corner : {0, 1, 2, 0, 2, 3})
		{
			indices.push_back(first + corner);
		}
	}
} // namespace engine::graphics
