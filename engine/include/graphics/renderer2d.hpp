#pragma once
#include <array>
#include <chrono>
#include <cstddef>
#include <vector>

#include "graphics/atlas.hpp"
#include "graphics/drawlist.hpp"
#include "graphics/camera.hpp"
#include "graphics/color.hpp"
#include "graphics/drawbatch.hpp"
#include "graphics/font.hpp"
#include "graphics/light.hpp"
#include "graphics/renderer.hpp"

// Only forward-declared: see renderer.hpp. The vector below is defined in renderer2d.cpp,
// where SDL_Vertex is complete, which is why the constructor and destructor live there too.
struct SDL_Vertex;

namespace engine::ecs
{
	class Registry;
}

namespace engine::graphics
{
	// Draws every shape, sprite and text entity in one batched call, from one atlas texture.
	// The game owns one, gives it an atlas and a font at setup, and calls Draw from its Render,
	// after Clear; Application presents the frame afterwards.
	//
	// The atlas is kept as an Image and uploaded to the Renderer on the first Draw after
	// SetAtlas, so a game can be set up (and tested) before any renderer exists. The texture
	// belongs to the Renderer, so it is never used after the Renderer is gone.
	class Renderer2D
	{
		DrawBatch batch;
		std::vector<SDL_Vertex> sdlVertices; // reused each frame
		std::vector<SDL_Vertex> lightVertices;
		Atlas atlas;
		DrawList screen;
		BitmapFont font;
		bool hasFont = false;
		TextureId texture = kNoTexture;
		bool uploadPending = false;
		TextureId lastMissingTexture = kNoTexture; // the last destroyed texture a quad named, so the warning is not repeated
		TextureId silhouetteTexture = kNoTexture; // made the first time a Flat sprite is drawn
		TextureId outlineTexture = kNoTexture;    // likewise for Outline
		Color tint{255, 255, 255};
		int untintedFromLayer = 256;
		graphics::Lighting ownLighting;
		graphics::Lighting* lighting = &ownLighting; // see UseLighting
		std::vector<int> lightIndices;               // reused each frame by the light pass
		TextureId lightMap = kNoTexture; // the render target the lights are drawn into, made on first use
		int lightMapWidth = 0;
		int lightMapHeight = 0;
		std::array<TextureId, 3> lightGradients{{kNoTexture, kNoTexture, kNoTexture}}; // one per LightFalloff
		std::chrono::steady_clock::duration lastDrawTime{};

		// Draw without the timing.
		void Submit(Renderer& renderer, ecs::Registry& registry, float alpha);
		// Draws the dark and the lights over what is on the screen so far (see Lighting).
		void DrawLightPass(Renderer& renderer);

	public:
		Camera camera;

		explicit Renderer2D(const Camera& initialCamera);
		~Renderer2D();

		Renderer2D(const Renderer2D&) = delete;
		Renderer2D& operator=(const Renderer2D&) = delete;
		Renderer2D(Renderer2D&&) = delete;
		Renderer2D& operator=(Renderer2D&&) = delete;

		// The atlas sprites and text are cut from (see PackAtlas). Until one is set, only shapes
		// are drawn. Always draw with the same Renderer: the texture is made on it.
		void SetAtlas(Atlas newAtlas);
		[[nodiscard]] const Atlas& GetAtlas() const noexcept { return atlas; }

		// The font Text components are drawn with; its glyphs are in the atlas.
		void SetFont(const BitmapFont& newFont);
		[[nodiscard]] const BitmapFont* GetFont() const noexcept { return hasFont ? &font : nullptr; }

		// Multiplies the colour of everything below untintedFrom, e.g. {128, 128, 128} to dim
		// the scene by half while a menu on a higher layer stays bright. White (the default)
		// leaves colours unchanged.
		void SetTint(Color color, int untintedFrom = 256) noexcept
		{
			tint = color;
			untintedFromLayer = untintedFrom;
		}
		[[nodiscard]] Color Tint() const noexcept { return tint; }

		// Lights and dark rooms (graphics/light.hpp): while enabled, Light entities brighten the ambient dark laid over
		// the layers below litBelowLayer. Off by default; nothing extra is drawn then.
		[[nodiscard]] graphics::Lighting& Lighting() noexcept { return *lighting; }
		[[nodiscard]] const graphics::Lighting& Lighting() const noexcept { return *lighting; }
		// Reads the lighting settings from settings (e.g. a world resource, so scripts and LightingSystem can reach
		// them) instead of the Renderer2D's own; it must outlive the Renderer2D's drawing. UseOwnLighting goes back.
		void UseLighting(graphics::Lighting& settings) noexcept { lighting = &settings; }
		void UseOwnLighting() noexcept { lighting = &ownLighting; }
		// Lights drawn by the last Draw, after culling and the maxLights limit.
		[[nodiscard]] std::size_t LightCount() const noexcept { return batch.Lights().size(); }

		// The boxes, pictures and text for the screen that the next Draw draws with the entities and then forgets: add to
		// it each frame before Draw (graphics/drawlist.hpp).
		[[nodiscard]] DrawList& Screen() noexcept { return screen; }

		// Only reads the registry; see DrawBatch::Build. alpha is the Render phase's
		// FrameContext::alpha, for entities with an Interpolation (see BatchSettings::alpha).
		void Draw(Renderer& renderer, ecs::Registry& registry, float alpha = 1.0f);

		// Shapes, sprites and characters drawn by the last Draw, after culling.
		[[nodiscard]] std::size_t ItemCount() const noexcept { return batch.ItemCount(); }

		// How long the last Draw took, building the batch and handing it to the GPU.
		[[nodiscard]] std::chrono::steady_clock::duration LastDrawTime() const noexcept { return lastDrawTime; }
	};
} // namespace engine::graphics
