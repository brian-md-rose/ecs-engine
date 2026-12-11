#include "graphics/drawlist.hpp"

#include <algorithm>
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
	                         bool flipX, float depth)
	{
		Item item{.kind = Kind::Sprite,
		          .at = at,
		          .width = width,
		          .height = height,
		          .color = tint,
		          .layer = layer,
		          .source = source,
		          .flipX = flipX,
		          .depth = depth};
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
