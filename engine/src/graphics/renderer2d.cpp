#include "graphics/renderer2d.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <utility>
#include <vector>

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

	void Renderer2D::DrawLightPass(Renderer& renderer)
	{
		SDL_Renderer* sdlRenderer = renderer.GetRendererHandle();
		const int divisor = std::max(lighting->lightMapDivisor, 1);
		const int width = std::max((camera.logicalWidth + divisor - 1) / divisor, 1);
		const int height = std::max((camera.logicalHeight + divisor - 1) / divisor, 1);
		if (lightMap == kNoTexture || width != lightMapWidth || height != lightMapHeight)
		{
			renderer.DestroyTexture(lightMap);
			lightMap = renderer.CreateRenderTarget(width, height);
			lightMapWidth = width;
			lightMapHeight = height;
			SDL_Texture* map = renderer.GetTextureHandle(lightMap);
			if (map != nullptr)
			{
				SDL_SetTextureBlendMode(map, SDL_BLENDMODE_MOD); // multiplies what is under it
				// A half-size map is stretched smoothly; at full size it maps one to one.
				SDL_SetTextureScaleMode(map, divisor > 1 ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
			}
		}
		SDL_Texture* map = renderer.GetTextureHandle(lightMap);
		if (map == nullptr) return;

		SDL_Texture* previous = SDL_GetRenderTarget(sdlRenderer);
		if (!SDL_SetRenderTarget(sdlRenderer, map))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetRenderTarget (light map) failed: %s", SDL_GetError());
			return;
		}
		SDL_SetRenderDrawColor(sdlRenderer, lighting->ambient.r, lighting->ambient.g, lighting->ambient.b, SDL_ALPHA_OPAQUE);
		SDL_RenderClear(sdlRenderer);

		// The map is stretched over the whole screen, so scale by its own size (not exactly 1 / divisor for odd sizes).
		const float shrinkX = static_cast<float>(width) / static_cast<float>(std::max(camera.logicalWidth, 1));
		const float shrinkY = static_cast<float>(height) / static_cast<float>(std::max(camera.logicalHeight, 1));
		for (std::size_t falloff = 0; falloff < lightGradients.size(); ++falloff)
		{
			lightVertices.clear();
			lightIndices.clear();
			for (const LightQuad& light : batch.Lights())
			{
				if (static_cast<std::size_t>(light.falloff) != falloff) continue;
				const auto first = static_cast<int>(lightVertices.size());
				const SDL_FColor colour{Channel(light.color.r), Channel(light.color.g), Channel(light.color.b), 1.0f};
				const float left = (light.center.x - light.radius) * shrinkX;
				const float right = (light.center.x + light.radius) * shrinkX;
				const float top = (light.center.y - light.radius) * shrinkY;
				const float bottom = (light.center.y + light.radius) * shrinkY;
				lightVertices.push_back({{left, top}, colour, {0.0f, 0.0f}});
				lightVertices.push_back({{right, top}, colour, {1.0f, 0.0f}});
				lightVertices.push_back({{right, bottom}, colour, {1.0f, 1.0f}});
				lightVertices.push_back({{left, bottom}, colour, {0.0f, 1.0f}});
				for (const int corner : {0, 1, 2, 0, 2, 3})
					lightIndices.push_back(first + corner);
			}
			if (lightIndices.empty()) continue;
			if (lightGradients[falloff] == kNoTexture)
			{
				lightGradients[falloff] = renderer.CreateTexture(MakeLightGradient(static_cast<LightFalloff>(falloff), 64));
				SDL_Texture* gradient = renderer.GetTextureHandle(lightGradients[falloff]);
				if (gradient != nullptr)
				{
					SDL_SetTextureBlendMode(gradient, SDL_BLENDMODE_ADD);
					SDL_SetTextureScaleMode(gradient, SDL_SCALEMODE_LINEAR);
				}
			}
			SDL_Texture* gradient = renderer.GetTextureHandle(lightGradients[falloff]);
			if (gradient == nullptr) continue;
			if (!SDL_RenderGeometry(sdlRenderer, gradient, lightVertices.data(), static_cast<int>(lightVertices.size()),
			                        lightIndices.data(), static_cast<int>(lightIndices.size())))
			{
				SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_RenderGeometry (lights) failed: %s", SDL_GetError());
			}
		}

		SDL_SetRenderTarget(sdlRenderer, previous);
		// Over the picture so far, multiplying: lit areas keep their colours, dark ones go dark.
		if (!SDL_RenderTexture(sdlRenderer, map, nullptr, nullptr))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_RenderTexture (light map) failed: %s", SDL_GetError());
		}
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
		settings.collectLights = lighting->enabled;
		settings.overlayFromLayer = lighting->litBelowLayer;
		settings.maxLights = lighting->maxLights;
		settings.lightTime = lighting->time;
		if (handle != nullptr)
		{
			settings.atlasWidth = atlas.image.Width();
			settings.atlasHeight = atlas.image.Height();
			settings.solid = atlas.solid;
			settings.font = hasFont ? &font : nullptr;
		}
		batch.Build(registry, settings);
		if (batch.Indices().empty() && !lighting->enabled)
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
		bool lightsDrawn = !lighting->enabled;
		for (const DrawBatch::Run& run : batch.Runs())
		{
			if (run.overlay && !lightsDrawn)
			{
				SDL_SetRenderClipRect(sdlRenderer, nullptr);
				DrawLightPass(renderer);
				lightsDrawn = true;
			}
			const SDL_Rect rect{run.clip.x, run.clip.y, run.clip.width, run.clip.height};
			if (!SDL_SetRenderClipRect(sdlRenderer, run.clipped ? &rect : nullptr))
			{
				SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetRenderClipRect failed: %s", SDL_GetError());
			}
			if (run.firstIndex + run.indexCount > indexCount) break;
			SDL_Texture* runTexture = handle;
			const bool ownTexture = run.texture != kNoTexture;
			if (ownTexture) runTexture = renderer.GetTextureHandle(run.texture);
			// The game's own texture is drawn as it is (Flat and Outline apply to the atlas only).
			if (!ownTexture && run.look == SpriteLook::Flat)
			{
				if (silhouetteTexture == kNoTexture) silhouetteTexture = renderer.CreateTexture(detail::SilhouetteOf(atlas.image));
				runTexture = renderer.GetTextureHandle(silhouetteTexture);
			}
			else if (!ownTexture && run.look == SpriteLook::Outline)
			{
				if (outlineTexture == kNoTexture) outlineTexture = renderer.CreateTexture(detail::OutlineOf(atlas.image));
				runTexture = renderer.GetTextureHandle(outlineTexture);
			}
			if (runTexture == nullptr)
			{
				if (ownTexture && std::ranges::find(missingTextures, run.texture) == missingTextures.end())
				{
					missingTextures.push_back(run.texture); // say so once per texture, not every frame
					SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "A textured quad uses texture %u, which no longer exists", run.texture);
				}
				continue;
			}
			if (!SDL_SetTextureBlendMode(runTexture, run.blend == BlendMode::Additive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND))
			{
				SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetTextureBlendMode failed: %s", SDL_GetError());
			}
			if (!SDL_RenderGeometry(sdlRenderer, runTexture, sdlVertices.data(), static_cast<int>(sdlVertices.size()),
			                        batch.Indices().data() + run.firstIndex, run.indexCount))
			{
				SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_RenderGeometry failed: %s", SDL_GetError());
			}
			// A texture of the game's is not ours to leave in another blend mode.
			if (ownTexture && run.blend == BlendMode::Additive) SDL_SetTextureBlendMode(runTexture, SDL_BLENDMODE_BLEND);
		}
		SDL_SetRenderClipRect(sdlRenderer, nullptr);
		if (!lightsDrawn) DrawLightPass(renderer);
		// The textures are shared, so leave them as the rest of the engine expects them.
		for (SDL_Texture* used : {handle, renderer.GetTextureHandle(silhouetteTexture), renderer.GetTextureHandle(outlineTexture)})
		{
			if (used != nullptr) SDL_SetTextureBlendMode(used, SDL_BLENDMODE_BLEND);
		}
	}
} // namespace engine::graphics
