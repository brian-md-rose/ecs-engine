#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "graphics/display.hpp"
#include "graphics/image.hpp"
#include "graphics/textureid.hpp"

// SDL types are only forward-declared here: SDL is linked PRIVATE to the engine, so its headers
// are not visible to the game or tests. Only engine .cpp files include <SDL3/...>.
struct SDL_Renderer;
struct SDL_Texture;

namespace engine::graphics
{
	class Window;

	// How a texture is sampled when it is drawn bigger or smaller than its pixels. Nearest keeps pixels sharp (pixel art,
	// the default); Linear blends neighbouring pixels (a picture that is turned or scaled freely).
	enum class TextureFilter : std::uint8_t
	{
		Nearest,
		Linear
	};


	// Owns the SDL renderer, and every texture made with it, for the lifetime of the object.
	// Draws into a Window, which must outlive the Renderer (declare the Window first).
	class Renderer
	{
		SDL_Renderer* renderer = nullptr;
		std::vector<SDL_Texture*> textures; // TextureId i is textures[i - 1]; null once destroyed
		int logicalWidth = 0;
		int logicalHeight = 0;
		Scaling scaling = Scaling::Integer;

	public:
		// renderWidth/renderHeight is the game's fixed logical resolution. With Scaling::Integer (the default) it
		// is scaled up by the largest whole number that fits the window, with black bars around the rest; with
		// Scaling::Fit by any amount, letterboxed. VSync starts on.
		Renderer(Window& window, int renderWidth, int renderHeight, Scaling scaling = Scaling::Integer);
		~Renderer();

		Renderer(const Renderer&) = delete;
		Renderer& operator=(const Renderer&) = delete;
		Renderer(Renderer&&) = delete;
		Renderer& operator=(Renderer&&) = delete;

		// False if the renderer couldn't be created (the reason is logged).
		[[nodiscard]] bool IsValid() const noexcept { return renderer != nullptr; }

		// Changes how the logical picture is scaled to the window, from the next frame. Returns false (the reason
		// logged) if SDL refused.
		bool SetScaling(Scaling mode);
		[[nodiscard]] Scaling GetScaling() const noexcept { return scaling; }

		// VSync on or off. Returns false (logged) if SDL refused, as some drivers do for off.
		bool SetVSync(bool enabled);

		void Clear(std::uint8_t r, std::uint8_t g, std::uint8_t b);

		// Covers the whole target with a colour, blended by alpha (0 = nothing, 255 = solid), over what is drawn so far.
		// For screen fades; draw it after everything else. Ignores the clip rectangle.
		void FillScreen(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a);

		// Uploads image as a texture with alpha blending. By default it is sampled nearest-neighbour, so
		// its pixels stay sharp when the logical resolution is scaled up to the window. Returns
		// kNoTexture if it couldn't be created (the reason is logged). The texture lives until
		// DestroyTexture or the Renderer's end, whichever comes first.
		[[nodiscard]] TextureId CreateTexture(const Image& image, TextureFilter filter = TextureFilter::Nearest);
		void DestroyTexture(TextureId texture);

		// A texture that can be drawn into, width by height pixels, for drawing a picture off screen (the editor's
		// viewport). Draw into it between SetRenderTarget(it) and SetRenderTarget(kNoTexture); then it is drawn like
		// any texture. While it is the target, positions are in its pixels, not the window's logical size. Returns
		// kNoTexture if it couldn't be made (logged). Destroyed like any texture.
		[[nodiscard]] TextureId CreateRenderTarget(int width, int height);
		// Draws into texture from now on, or into the window again for kNoTexture. False (logged) if SDL refused or the
		// texture is not a render target.
		bool SetRenderTarget(TextureId texture);

		// For engine code that draws with SDL directly, such as Renderer2D.
		[[nodiscard]] SDL_Renderer* GetRendererHandle() const noexcept { return renderer; }
		// The name SDL gave the backend it picked ("direct3d11", "opengl", "software", ...); empty without a renderer.
		[[nodiscard]] std::string BackendName() const;
		// nullptr for kNoTexture or a texture that no longer exists.
		[[nodiscard]] SDL_Texture* GetTextureHandle(TextureId texture) const noexcept;

		// The frame drawn so far, read back from the renderer, so call it after drawing and before Present. Both give
		// an empty Image (the reason logged) if SDL refused. ReadWindowPixels is the whole window as it will appear,
		// black bars and anything drawn over the logical scaling included. ReadLogicalPixels is just the game's
		// picture, without the bars, shrunk to exactly the logical width x height.
		[[nodiscard]] Image ReadWindowPixels();
		[[nodiscard]] Image ReadLogicalPixels();

		void Present();
	};
} // namespace engine::graphics
