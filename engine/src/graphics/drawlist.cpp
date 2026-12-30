#include "graphics/drawlist.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace engine::graphics
{
	namespace
	{
		[[nodiscard]] PixelRect Intersect(const PixelRect& a, const PixelRect& b)
		{
			const int left = std::max(a.x, b.x);
			const int top = std::max(a.y, b.y);
			const int right = std::min(a.x + a.width, b.x + b.width);
			const int bottom = std::min(a.y + a.height, b.y + b.height);
			return {.x = left, .y = top, .width = std::max(right - left, 0), .height = std::max(bottom - top, 0)};
		}
	} // namespace

	void DrawList::Place(Item& item) const
	{
		if (clips.empty()) return;
		item.clipped = true;
		item.clip = clips.back();
	}

	void DrawList::AddRect(Position at, int width, int height, Color color, std::uint8_t layer, float depth)
	{
		Item item{.kind = Kind::Rect,
		          .at = at,
		          .width = width,
		          .height = height,
		          .color = color,
		          .layer = layer,
		          .depth = depth};
		Place(item);
		items.push_back(std::move(item));
	}

	void DrawList::AddSprite(PixelRect source, Position at, Color tint, std::uint8_t layer, int width, int height,
	                         bool flipX, float depth, SpriteLook look)
	{
		Item item{.kind = Kind::Sprite,
		          .at = at,
		          .width = width,
		          .height = height,
		          .color = tint,
		          .layer = layer,
		          .source = source,
		          .flipX = flipX,
		          .depth = depth,
		          .look = look};
		Place(item);
		items.push_back(std::move(item));
	}

	void DrawList::AddTexturedQuad(const QuadTexture& texture, const std::array<Position, 4>& corners, PixelRect source,
	                               Color tint, std::uint8_t layer, float depth)
	{
		if (texture.id == kNoTexture || texture.width <= 0 || texture.height <= 0 || source.width <= 0 ||
		    source.height <= 0)
		{
			return;
		}
		Item item{.kind = Kind::TexturedQuad, .color = tint, .layer = layer, .source = source, .depth = depth};
		item.pointFirst = pointPool.size();
		item.pointCount = corners.size();
		item.texture = texture.id;
		item.textureWidth = texture.width;
		item.textureHeight = texture.height;
		pointPool.insert(pointPool.end(), corners.begin(), corners.end());
		Place(item);
		items.push_back(std::move(item));
	}

	void DrawList::AddTriangle(Position a, Position b, Position c, Color color, std::uint8_t layer, float depth)
	{
		const std::array<Position, 3> points{a, b, c};
		AddPolygon(points, color, layer, depth);
	}

	void DrawList::AddQuad(Position a, Position b, Position c, Position d, Color color, std::uint8_t layer, float depth)
	{
		const std::array<Position, 4> points{a, b, c, d};
		AddPolygon(points, color, layer, depth);
	}

	void DrawList::AddPolygon(std::span<const Position> points, Color color, std::uint8_t layer, float depth)
	{
		if (points.size() < 3) return;
		Item item{.kind = Kind::Polygon, .color = color, .layer = layer, .depth = depth};
		item.pointFirst = pointPool.size();
		item.pointCount = points.size();
		pointPool.insert(pointPool.end(), points.begin(), points.end());
		Place(item);
		items.push_back(std::move(item));
	}

	void DrawList::AddText(std::string_view value, Position at, const Text& style)
	{
		Item item{.kind = Kind::Text,
		          .at = at,
		          .color = style.color,
		          .layer = style.layer,
		          .text = std::string(value),
		          .scale = style.scale,
		          .wrapWidth = style.wrapWidth,
		          .align = style.align,
		          .markup = style.markup,
		          .visibleBytes = style.visibleBytes,
		          .shadowColor = style.shadowColor,
		          .shadowX = style.shadowX,
		          .shadowY = style.shadowY,
		          .outlineColor = style.outlineColor,
		          .outlineWidth = style.outlineWidth,
		          .depth = style.depth};
		Place(item);
		items.push_back(std::move(item));
	}

	void DrawList::PushClip(PixelRect rect)
	{
		clips.push_back(clips.empty() ? rect : Intersect(clips.back(), rect));
	}

	void DrawList::PopClip()
	{
		if (!clips.empty()) clips.pop_back();
	}
} // namespace engine::graphics
