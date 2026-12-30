#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "graphics/camera.hpp"
#include "graphics/color.hpp"
#include "graphics/drawlist.hpp"
#include "graphics/font.hpp"
#include "graphics/light.hpp"
#include "graphics/image.hpp"
#include "graphics/shape.hpp"
#include "graphics/textureid.hpp"
#include "graphics/textmarkup.hpp"
#include "graphics/transform.hpp"

namespace engine::ecs
{
	class Registry;
}

namespace engine::graphics
{
	// A corner of a triangle, in screen (logical-pixel) coordinates, with the point of the atlas
	// it shows (0-1 across and down the atlas).
	struct Vertex
	{
		Position position;
		Color color;
		Position uv{};
	};

	// What a DrawBatch is built against.
	struct BatchSettings
	{
		Camera camera{};
		// The atlas sprites and text are cut from. Without one (0 x 0) only shapes are drawn.
		int atlasWidth = 0;
		int atlasHeight = 0;
		PixelRect solid{};                // an opaque white pixel of the atlas, which shapes sample
		const BitmapFont* font = nullptr; // for Text; without one, Text is skipped
		// Multiplies the colour of everything below untintedFromLayer, e.g. {128, 128, 128} to
		// dim the scene behind a pause screen. White (the default) leaves colours unchanged.
		Color tint{};
		int untintedFromLayer = 256;
		// How far this frame is between the last two updates, 0-1: entities with an Interpolation
		// are drawn that far from their previous position to their current one. 1 draws every
		// entity where it is now.
		float alpha = 1.0f;
		// The game's screen draw list, drawn with the entities (graphics/drawlist.hpp); nullptr for none.
		const DrawList* screen = nullptr;
		// Lighting (graphics/light.hpp). With collectLights the batch also gathers the visible Light components (at
		// most maxLights, the ones nearest the middle of the view first) for the renderer's light pass, and marks
		// runs from layer overlayFromLayer up as overlay: drawn after the light, so unlit.
		bool collectLights = false;
		int overlayFromLayer = 256;
		int maxLights = 64;
		float lightTime = 0.0f; // Lighting::time, for flicker
	};

	// A light ready to draw, on the screen: the circle it reaches, in logical pixels, and the colour it adds at its
	// centre (the light's colour times its intensity and flicker).
	struct LightQuad
	{
		Position center{};
		float radius = 0.0f;
		Color color{};
		LightFalloff falloff = LightFalloff::Smooth;
	};

	// Turns every Transform + Shape, Transform + Sprite and Transform + Text entity into one
	// indexed triangle list over one atlas, so the whole scene can be drawn in a single call.
	// Pure: no SDL, so the tests can check it directly.
	//
	// Everything is drawn in ascending layer order; within a layer, shapes come first, then
	// sprites, then text, each in the registry's iteration order (kept stable by the sort).
	// Anything entirely outside the camera is skipped. Sprites and text are placed on whole
	// logical pixels, so pixel art stays sharp.
	class DrawBatch
	{
	public:
		// A stretch of Indices() drawn with the same clip rectangle: the renderer sets the clip, then draws
		// indexCount indices from firstIndex, and repeats for the next run.
		struct Run
		{
			int firstIndex = 0;
			int indexCount = 0;
			bool clipped = false; // otherwise nothing is clipped
			PixelRect clip{};     // logical screen pixels
			SpriteLook look = SpriteLook::Normal; // the copy of the atlas it samples; a run never mixes
			TextureId texture = kNoTexture;       // the game's own texture it samples, or kNoTexture for the atlas; a run never mixes
			BlendMode blend = BlendMode::Alpha;   // a run never mixes blends either
			bool overlay = false;                 // drawn after the light pass (see BatchSettings::overlayFromLayer)
		};

	private:
		// The sort key of everything that is not y-sorted: below any real key, so it draws first in its layer.
		static constexpr float kUnsorted = kNoDepth;

		struct Entry
		{
			Position screen{}; // top-left, camera applied
			std::uint8_t layer = 0;
			float sortY = kUnsorted; // within a layer, entries draw in ascending order of this
			Color color{};
			bool clipped = false;  // drawn only inside clip
			PixelRect clip{};      // logical screen pixels
			bool textured = false; // a quad cut from the atlas; otherwise a shape
			Shape shape{};         // shapes
			PixelRect source{};    // textured quads
			Position size{};       // textured quads: on-screen size in pixels
			bool flipX = false;    // textured quads
			float rotation = 0;    // degrees, about the middle of the box; shapes and textured quads (not text)
			Scale scale{};         // stretches the box about its middle
			bool polygon = false;          // a convex fan over polygonPoints[pointFirst, pointFirst + pointCount)
			bool freeQuad = false;         // a textured quad with free corners: polygonPoints[pointFirst, +4), cut from `texture`
			TextureId texture = kNoTexture; // freeQuad: the texture; otherwise the atlas
			int textureWidth = 0;           // freeQuad: its size in pixels
			int textureHeight = 0;
			std::size_t pointFirst = 0;
			std::size_t pointCount = 0;
			SpriteLook look = SpriteLook::Normal; // textured quads: which copy of the atlas they sample
			BlendMode blend = BlendMode::Alpha;
			bool overlay = false;
		};

		std::vector<Entry> entries;
		std::vector<Position> polygonPoints; // the corners of the draw list's polygons, as given (the list is in screen pixels)
		std::vector<GlyphQuad> glyphs; // reused by text layout
		std::vector<ColoredGlyphQuad> coloredGlyphs; // reused by markup text layout
		Text listText;                 // reused for the draw list's text
		std::vector<Vertex> vertices;
		std::vector<int> indices; // int because SDL_RenderGeometry takes int indices
		std::vector<Run> runs;
		std::vector<LightQuad> lights;
		struct LightCandidate
		{
			LightQuad quad;
			float distance = 0.0f;
		};
		std::vector<LightCandidate> candidates; // reused by Build

		void AddRectangle(const Entry& entry, Position uv);
		void AddCircle(const Entry& entry, Position uv);
		void AddQuad(const Entry& entry, const BatchSettings& settings);
		void AddPolygon(const Entry& entry, Position uv);

	public:
		// The most rim points a circle gets: enough to look round when big.
		static constexpr int kCircleSegments = 24;

		// Rim points for a circle with this radius on the screen, in logical pixels: a small circle looks round with
		// far fewer than a big one (8 under 3 pixels, 10 under 5, 12 under 8, 16 under 12, 20 under 18, then kCircleSegments). Each
		// segment costs a vertex and a triangle, and circles were the dearest thing to draw at 10k on screen.
		[[nodiscard]] static int CircleSegmentsFor(float screenRadius) noexcept;

		// Rebuilds the batch from the registry. Only reads components; non-const because
		// Registry::Each is. The buffers are reused, so this doesn't allocate once warm.
		void Build(ecs::Registry& registry, const BatchSettings& settings);

		// Shapes only, with no atlas.
		void Build(ecs::Registry& registry, const Camera& camera);

		[[nodiscard]] std::span<const Vertex> Vertices() const noexcept { return vertices; }
		[[nodiscard]] std::span<const int> Indices() const noexcept { return indices; }

		// The indices in drawing order, split wherever the clip changes. Without any ClipRect component
		// this is one run over every index. Empty if nothing is drawn.
		[[nodiscard]] std::span<const Run> Runs() const noexcept { return runs; }
		// The lights gathered by the last Build (BatchSettings::collectLights), nearest the middle first.
		[[nodiscard]] std::span<const LightQuad> Lights() const noexcept { return lights; }

		// Shapes, sprites and characters that made it into the batch (after culling).
		[[nodiscard]] std::size_t ItemCount() const noexcept { return entries.size(); }
	};
} // namespace engine::graphics
