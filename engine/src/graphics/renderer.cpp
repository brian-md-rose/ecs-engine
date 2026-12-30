#include "graphics/renderer.hpp"

#include <SDL3/SDL.h>
#include <cstddef>
#include <memory>

#include "graphics/image.hpp"
#include "graphics/screenshot.hpp"
#include "graphics/window.hpp"

namespace engine::graphics
{
	namespace
	{
		SDL_RendererLogicalPresentation PresentationOf(Scaling scaling) noexcept
		{
			return scaling == Scaling::Fit ? SDL_LOGICAL_PRESENTATION_LETTERBOX
			                               : SDL_LOGICAL_PRESENTATION_INTEGER_SCALE;
		}
	} // namespace

	Renderer::Renderer(Window& window, int renderWidth, int renderHeight, Scaling scalingMode)
	    : logicalWidth(renderWidth), logicalHeight(renderHeight), scaling(scalingMode)
	{
		if (!window.IsValid())
		{
			return;
		}

		renderer = SDL_CreateRenderer(window.GetWindowHandle(), nullptr);
		if (renderer == nullptr)
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_CreateRenderer failed: %s", SDL_GetError());
			return;
		}

		SetScaling(scaling);
		SetVSync(true);
	}

	bool Renderer::SetScaling(Scaling mode)
	{
		if (renderer == nullptr) return false;
		if (!SDL_SetRenderLogicalPresentation(renderer, logicalWidth, logicalHeight, PresentationOf(mode)))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetRenderLogicalPresentation failed: %s", SDL_GetError());
			return false;
		}
		scaling = mode;
		return true;
	}

	bool Renderer::SetVSync(bool enabled)
	{
		if (renderer == nullptr) return false;
		if (!SDL_SetRenderVSync(renderer, enabled ? 1 : 0))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetRenderVSync failed: %s", SDL_GetError());
			return false;
		}
		return true;
	}

	Renderer::~Renderer()
	{
		for (SDL_Texture* texture : textures)
		{
			if (texture != nullptr) SDL_DestroyTexture(texture);
		}
		if (renderer != nullptr)
		{
			SDL_DestroyRenderer(renderer);
		}
	}

	std::string Renderer::BackendName() const
	{
		const char* name = renderer != nullptr ? SDL_GetRendererName(renderer) : nullptr;
		return name != nullptr ? name : "";
	}

	void Renderer::Clear(std::uint8_t r, std::uint8_t g, std::uint8_t b)
	{
		SDL_SetRenderDrawColor(renderer, r, g, b, SDL_ALPHA_OPAQUE);
		SDL_RenderClear(renderer);
	}

	void Renderer::FillScreen(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a)
	{
		if (a == 0) return;
		SDL_SetRenderClipRect(renderer, nullptr);
		SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
		SDL_SetRenderDrawColor(renderer, r, g, b, a);
		SDL_RenderFillRect(renderer, nullptr); // nullptr: the whole target (the logical area when presenting)
		SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
	}

	TextureId Renderer::CreateTexture(const Image& image, TextureFilter filter)
	{
		if (renderer == nullptr || image.IsEmpty()) return kNoTexture;

		// RGBA32 is R, G, B, A bytes in memory, whatever the CPU's byte order: the layout of Rgba.
		SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
		                                         image.Width(), image.Height());
		if (texture == nullptr)
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_CreateTexture failed: %s", SDL_GetError());
			return kNoTexture;
		}
		if (!SDL_UpdateTexture(texture, nullptr, image.Pixels().data(), image.Width() * 4))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_UpdateTexture failed: %s", SDL_GetError());
		}
		if (!SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetTextureBlendMode failed: %s", SDL_GetError());
		}
		if (!SDL_SetTextureScaleMode(texture, filter == TextureFilter::Linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetTextureScaleMode failed: %s", SDL_GetError());
		}

		textures.push_back(texture);
		return static_cast<TextureId>(textures.size());
	}

	TextureId Renderer::CreateRenderTarget(int width, int height)
	{
		if (renderer == nullptr || width <= 0 || height <= 0) return kNoTexture;
		SDL_Texture* texture =
		    SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height);
		if (texture == nullptr)
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_CreateTexture (render target) failed: %s", SDL_GetError());
			return kNoTexture;
		}
		if (!SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetTextureScaleMode failed: %s", SDL_GetError());
		}
		textures.push_back(texture);
		return static_cast<TextureId>(textures.size());
	}

	bool Renderer::SetRenderTarget(TextureId texture)
	{
		if (renderer == nullptr) return false;
		SDL_Texture* handle = nullptr;
		if (texture != kNoTexture)
		{
			handle = GetTextureHandle(texture);
			if (handle == nullptr) return false;
		}
		if (!SDL_SetRenderTarget(renderer, handle))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetRenderTarget failed: %s", SDL_GetError());
			return false;
		}
		return true;
	}

	void Renderer::DestroyTexture(TextureId texture)
	{
		if (texture == kNoTexture || texture > textures.size()) return;
		SDL_Texture*& handle = textures[texture - 1];
		if (handle != nullptr) SDL_DestroyTexture(handle);
		handle = nullptr;
	}

	SDL_Texture* Renderer::GetTextureHandle(TextureId texture) const noexcept
	{
		if (texture == kNoTexture || texture > textures.size()) return nullptr;
		return textures[texture - 1];
	}

	namespace
	{
		struct SurfaceFree
		{
			void operator()(SDL_Surface* surface) const noexcept { SDL_DestroySurface(surface); }
		};

		// An opaque Image of surface's pixels, or an empty one.
		[[nodiscard]] Image ImageOfSurface(SDL_Surface* surface)
		{
			if (surface == nullptr) return {};
			const std::unique_ptr<SDL_Surface, SurfaceFree> rgba(SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32));
			if (!rgba)
			{
				SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_ConvertSurface failed: %s", SDL_GetError());
				return {};
			}
			Image image(rgba->w, rgba->h);
			const auto* bytes = static_cast<const unsigned char*>(rgba->pixels);
			for (int y = 0; y < rgba->h; ++y)
			{
				const unsigned char* row = bytes + static_cast<std::ptrdiff_t>(y) * rgba->pitch;
				for (int x = 0; x < rgba->w; ++x)
				{
					const unsigned char* pixel = row + static_cast<std::ptrdiff_t>(x) * 4;
					image.Set(x, y, Rgba{pixel[0], pixel[1], pixel[2], 255}); // the backbuffer has no alpha
				}
			}
			return image;
		}
	} // namespace

	Image Renderer::ReadWindowPixels()
	{
		if (renderer == nullptr) return {};
		// The logical scaling would read only the scaled picture, so switch it off for the read, as the editor does
		// to draw its windows.
		int width = 0;
		int height = 0;
		SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
		SDL_GetRenderLogicalPresentation(renderer, &width, &height, &mode);
		SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
		SDL_Surface* surface = SDL_RenderReadPixels(renderer, nullptr);
		if (surface == nullptr)
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_RenderReadPixels failed: %s", SDL_GetError());
		}
		SDL_SetRenderLogicalPresentation(renderer, width, height, mode);
		const std::unique_ptr<SDL_Surface, SurfaceFree> owned(surface);
		return ImageOfSurface(surface);
	}

	Image Renderer::ReadLogicalPixels()
	{
		if (renderer == nullptr) return {};
		SDL_FRect area{};
		if (!SDL_GetRenderLogicalPresentationRect(renderer, &area))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_GetRenderLogicalPresentationRect failed: %s",
			             SDL_GetError());
			return {};
		}
		const Image window = ReadWindowPixels();
		const PixelRect rect{.x = static_cast<int>(SDL_roundf(area.x)),
		                     .y = static_cast<int>(SDL_roundf(area.y)),
		                     .width = static_cast<int>(SDL_roundf(area.w)),
		                     .height = static_cast<int>(SDL_roundf(area.h))};
		return ResizeImage(CropImage(window, rect), logicalWidth, logicalHeight);
	}

	void Renderer::Present()
	{
		SDL_RenderPresent(renderer);
	}
} // namespace engine::graphics
