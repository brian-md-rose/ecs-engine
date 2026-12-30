#pragma once
#include <cstddef>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "graphics/color.hpp"
#include "graphics/font.hpp"
#include "graphics/image.hpp"
#include "graphics/textureid.hpp"
#include "graphics/transform.hpp"

// Boxes, pictures and text for the screen that last one frame, with no entity for each: a menu, a HUD or a battle
// screen that is redrawn from the game's state every frame can say what it shows instead of creating, moving and
// destroying entities to show it.
//
//     auto& screen = renderer2d.Screen();                       // the list the next Draw uses, then empties
//     screen.AddRect({40, 40}, 200, 60, {0, 0, 0}, 5);
//     screen.AddText("Fight", {52, 48}, {.color = {255, 255, 255}, .layer = 6});
//     ui::AddPanel(screen, panelPatch, {40, 120});              // a nine-patch box (ui/ninepatch.hpp)
//     screen.AddSprite(heroPicture, {60, 70}, {255, 255, 255}, 6);
//
// Everything is in logical screen pixels, as ScreenSpace entities are, so the camera does not move or zoom it. It is
// drawn with the entities, by layer (a higher layer is on top); within a layer it comes after everything the entities
// draw, in the order it was added. A clip pushed with PushClip applies to what is added until the matching PopClip,
// the way a ClipRect does to an entity and what is under it.
namespace engine::graphics
{
	// How AddSprite draws a picture. Flat and Outline use the colour passed as the tint, not as a multiplier.
	enum class SpriteLook : std::uint8_t
	{
		Normal,  // the picture, multiplied by the tint
		Flat,    // every visible pixel in the tint colour, keeping the picture's alpha (a silhouette, a hit flash)
		Outline  // only a one-pixel outline just outside the shape, in the tint colour (the shape itself is not drawn)
	};

	// A texture the game made with Renderer::CreateTexture, and its size in pixels, for AddTexturedQuad.
	struct QuadTexture
	{
		TextureId id = kNoTexture;
		int width = 0;
		int height = 0;
	};

	class DrawList
	{
	public:
		enum class Kind : std::uint8_t
		{
			Rect,
			Sprite,
			Text,
			Polygon,
			TexturedQuad
		};

		struct Item
		{
			Kind kind = Kind::Rect;
			Position at{};         // top-left, in logical screen pixels
			int width = 0;         // Rect and Sprite: the size drawn (a Sprite with 0 draws at its picture's size)
			int height = 0;
			Color color{};         // the fill, the tint, or the text's colour
			std::uint8_t layer = 0;
			PixelRect source{};    // Sprite: the part of the atlas
			bool flipX = false;    // Sprite
			std::string text{};    // Text
			int scale = 1;         // Text
			int wrapWidth = 0;     // Text
			Align align = Align::Left; // Text
			bool markup = false;   // Text
			int visibleBytes = -1; // Text, with markup
			Color shadowColor{0, 0, 0}; // Text: see graphics::Text
			int shadowX = 0;            // Text
			int shadowY = 0;            // Text
			Color outlineColor{0, 0, 0}; // Text
			int outlineWidth = 0;       // Text
			float depth = kNoDepth;     // the sort key within the layer
			SpriteLook look = SpriteLook::Normal; // Sprite
			std::size_t pointFirst = 0; // Polygon and TexturedQuad: its corners are Points(item), in order, in logical screen pixels
			std::size_t pointCount = 0;
			TextureId texture = kNoTexture; // TexturedQuad: the texture it is cut from; source is in its pixels
			int textureWidth = 0;           // TexturedQuad: that texture's size, to turn source into 0-1 coordinates
			int textureHeight = 0;
			bool clipped = false;
			PixelRect clip{};
		};

	private:
		std::vector<Item> items;
		std::vector<PixelRect> clips; // the stack; the last is the one in force (already narrowed by those below)
		std::vector<Position> pointPool; // every polygon's corners, one after another

		void Place(Item& item) const;

	public:
		// Forgets everything added. Renderer2D::Draw does this itself once it has drawn the list.
		void Clear() noexcept
		{
			items.clear();
			clips.clear();
			pointPool.clear();
		}

		[[nodiscard]] bool Empty() const noexcept { return items.empty(); }
		[[nodiscard]] std::size_t Size() const noexcept { return items.size(); }
		[[nodiscard]] const std::vector<Item>& Items() const noexcept { return items; }

		// The corners of a Polygon item, which live in one pool so that adding one allocates nothing once warm.
		[[nodiscard]] std::span<const Position> Points(const Item& item) const noexcept
		{
			return std::span<const Position>(pointPool).subspan(item.pointFirst, item.pointCount);
		}

		// A filled box, `at` its top-left.
		//
		// Every Add takes an optional depth, a sort key within its layer: items with a depth draw after those without
		// one, smallest first, so a scene of overlapping things can sort by (say) the y of their feet instead of
		// sorting a list itself. Equal depths keep the order added. kNoDepth, the default, is not sorted.
		void AddRect(Position at, int width, int height, Color color, std::uint8_t layer = 0, float depth = kNoDepth);

		// A filled triangle with free corners, in logical screen pixels.
		void AddTriangle(Position a, Position b, Position c, Color color, std::uint8_t layer = 0, float depth = kNoDepth);

		// A filled quad with free corners, in order round its edge (clockwise or not). It must be convex.
		void AddQuad(Position a, Position b, Position c, Position d, Color color, std::uint8_t layer = 0,
		             float depth = kNoDepth);

		// A filled convex polygon, its corners in order round the edge. Fewer than 3 corners draw nothing. A concave
		// polygon fills wrongly (it is drawn as a fan from the first corner), so split it into convex parts. The edges
		// are not smoothed, as for every other shape. Corners are used as given, not snapped to pixels.
		void AddPolygon(std::span<const Position> points, Color color, std::uint8_t layer = 0, float depth = kNoDepth);

		// A picture cut from the atlas, `at` its top-left; width and height of 0 draw it at its own size. tint
		// multiplies its colours (white leaves them as drawn). With look Flat the tint is the one colour the picture is
		// drawn in (its alpha is kept); with Outline it is the colour of a one-pixel outline, in the picture's own pixels
		// (so scaled with it), drawn just outside its shape: the picture needs a transparent pixel round it in the
		// atlas, as PackAtlas leaves.
		void AddSprite(PixelRect source, Position at, Color tint = {}, std::uint8_t layer = 0, int width = 0,
		               int height = 0, bool flipX = false, float depth = kNoDepth, SpriteLook look = SpriteLook::Normal);

		// A picture from a texture of the game's own, with its four corners placed freely (so it can turn, shear or
		// shrink to a point), in logical screen pixels. `source` is the part of that texture to show, in its pixels;
		// the corners are where its top-left, top-right, bottom-right and bottom-left land. tint multiplies the colours.
		// It is drawn in the same layer and depth order as everything else, so it can sit between other items. It is
		// sampled the way the texture was made (TextureFilter), and looks Flat and Outline do not apply: for a flat
		// colour, draw a white copy of the picture as its own texture and tint it. The corners are used as given, not
		// snapped to pixels. Does nothing for an empty texture or source.
		void AddTexturedQuad(const QuadTexture& texture, const std::array<Position, 4>& corners, PixelRect source,
		                     Color tint = {}, std::uint8_t layer = 0, float depth = kNoDepth);

		// Text in the Renderer2D's font, `at` its top-left (see Text: scale, wrapping, alignment, markup).
		// style.value is ignored; the text is the first argument. style.depth is the sort key.
		void AddText(std::string_view value, Position at, const Text& style = {});

		// Limits what is added next to rect, narrowed to the clip already in force. Pair each with PopClip.
		void PushClip(PixelRect rect);
		void PopClip();
	};
} // namespace engine::graphics
