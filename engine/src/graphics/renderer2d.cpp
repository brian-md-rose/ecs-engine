#include "graphics/renderer2d.hpp"

#include <SDL3/SDL.h>
#include <chrono>
#include <utility>

#include "graphics/renderer.hpp"

namespace engine::graphics
{
	namespace
	{
		// One channel in SDL's 0-1 range.
		float Channel(std::uint8_t colour)
		{
			return static_cast<float>(colour) / 255.0f;
		}
	} // namespace

	Renderer2D::Renderer2D(const Camera& initialCamera) : camera(initialCamera)
	{
	}

	Renderer2D::~Renderer2D() = default;

	void Renderer2D::SetAtlas(Atlas newAtlas)
	{
		atlas = std::move(newAtlas);
		uploadPending = true;
	}

	void Renderer2D::SetFont(const BitmapFont& newFont)
	{
		font = newFont;
		hasFont = true;
	}

	void Renderer2D::Draw(Renderer& renderer, ecs::Registry& registry, float alpha)
	{
		const auto start = std::chrono::steady_clock::now();
		Submit(renderer, registry, alpha);
		screen.Clear();
		lastDrawTime = std::chrono::steady_clock::now() - start;
	}

	void Renderer2D::Submit(Renderer& renderer, ecs::Registry& registry, float alpha)
	{
		if (uploadPending)
		{
			renderer.DestroyTexture(texture);
			texture = renderer.CreateTexture(atlas.image);
			// The copies for Flat and Outline sprites are made again, when next wanted.
			renderer.DestroyTexture(silhouetteTexture);
			renderer.DestroyTexture(outlineTexture);
			silhouetteTexture = kNoTexture;
			outlineTexture = kNoTexture;
			uploadPending = false;
		}
		SDL_Texture* handle = renderer.GetTextureHandle(texture);

		// Without a texture, sprites and text can't be drawn: build the batch with no atlas.
		BatchSettings settings{.camera = camera, .tint = tint, .untintedFromLayer = untintedFromLayer, .alpha = alpha, .screen = &screen};
		if (handle != nullptr)
		{
			settings.atlasWidth = atlas.image.Width();
			settings.atlasHeight = atlas.image.Height();
			settings.solid = atlas.solid;
			settings.font = hasFont ? &font : nullptr;
		}
		batch.Build(registry, settings);
		if (batch.Indices().empty())
		{
			return;
		}

		sdlVertices.clear();
		for (const Vertex& vertex : batch.Vertices())
		{
			const SDL_FColor colour{Channel(vertex.color.r), Channel(vertex.color.g), Channel(vertex.color.b),
			                          Channel(vertex.color.a)};
			sdlVertices.push_back({{vertex.position.x, vertex.position.y}, colour, {vertex.uv.x, vertex.uv.y}});
		}

		// One draw call per stretch of the same clip rectangle; usually just one. The clip is in logical
		// pixels, like everything else drawn here, and is switched off again afterwards.
		SDL_Renderer* sdlRenderer = renderer.GetRendererHandle();
		const int indexCount = static_cast<int>(batch.Indices().size());
		for (const DrawBatch::Run& run : batch.Runs())
		{
			const SDL_Rect rect{run.clip.x, run.clip.y, run.clip.width, run.clip.height};
			if (!SDL_SetRenderClipRect(sdlRenderer, run.clipped ? &rect : nullptr))
			{
				SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetRenderClipRect failed: %s", SDL_GetError());
			}
			if (run.firstIndex + run.indexCount > indexCount) break;
			SDL_Texture* runTexture = handle;
			if (run.look == SpriteLook::Flat)
			{
				if (silhouetteTexture == kNoTexture) silhouetteTexture = renderer.CreateTexture(detail::SilhouetteOf(atlas.image));
				runTexture = renderer.GetTextureHandle(silhouetteTexture);
			}
			else if (run.look == SpriteLook::Outline)
			{
				if (outlineTexture == kNoTexture) outlineTexture = renderer.CreateTexture(detail::OutlineOf(atlas.image));
				runTexture = renderer.GetTextureHandle(outlineTexture);
			}
			if (runTexture == nullptr) continue;
			if (!SDL_SetTextureBlendMode(runTexture, run.blend == BlendMode::Additive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND))
			{
				SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetTextureBlendMode failed: %s", SDL_GetError());
			}
			if (!SDL_RenderGeometry(sdlRenderer, runTexture, sdlVertices.data(), static_cast<int>(sdlVertices.size()),
			                        batch.Indices().data() + run.firstIndex, run.indexCount))
			{
				SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_RenderGeometry failed: %s", SDL_GetError());
			}
		}
		SDL_SetRenderClipRect(sdlRenderer, nullptr);
		// The textures are shared, so leave them as the rest of the engine expects them.
		for (SDL_Texture* used : {handle, renderer.GetTextureHandle(silhouetteTexture), renderer.GetTextureHandle(outlineTexture)})
		{
			if (used != nullptr) SDL_SetTextureBlendMode(used, SDL_BLENDMODE_BLEND);
		}
	}
} // namespace engine::graphics
