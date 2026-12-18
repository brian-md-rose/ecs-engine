#include "graphics/imagefile.hpp"

#include <SDL3/SDL.h>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>

#include "core/assetsource.hpp"
#include "core/text.hpp"

namespace engine::graphics
{
	namespace
	{
		struct SurfaceDeleter
		{
			void operator()(SDL_Surface* surface) const noexcept { SDL_DestroySurface(surface); }
		};
		using SurfacePtr = std::unique_ptr<SDL_Surface, SurfaceDeleter>;

		[[nodiscard]] ImageResult Fail(std::string message)
		{
			return {.image = std::nullopt, .error = std::move(message)};
		}
	} // namespace

	ImageResult LoadImage(const std::filesystem::path& file)
	{
		core::BytesResult read = core::ReadAssetBytes(file, static_cast<std::uintmax_t>(std::numeric_limits<int>::max()));
		if (!read.bytes) return Fail("can't load the PNG: " + read.error);
		return LoadImageFromMemory(*read.bytes);
	}

	ImageResult LoadImageFromMemory(std::span<const unsigned char> bytes)
	{
		if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
			return Fail("can't load the PNG: the data is empty or too big");
		// The stream only borrows bytes, and LoadPNG_IO closes it (closeio = true) whether or not it succeeds.
		SDL_IOStream* stream = SDL_IOFromConstMem(bytes.data(), bytes.size());
		if (stream == nullptr) return Fail(std::string("can't load the PNG: ") + SDL_GetError());
		const SurfacePtr loaded(SDL_LoadPNG_IO(stream, true));
		if (!loaded) return Fail(std::string("can't load the PNG: ") + SDL_GetError());

		SurfacePtr rgba(SDL_ConvertSurface(loaded.get(), SDL_PIXELFORMAT_RGBA32));
		if (!rgba) return Fail(std::string("can't convert the PNG to RGBA: ") + SDL_GetError());

		Image image(rgba->w, rgba->h);
		const auto* source = static_cast<const std::uint8_t*>(rgba->pixels);
		for (int y = 0; y < rgba->h; ++y)
		{
			const std::uint8_t* row = source + static_cast<std::ptrdiff_t>(y) * rgba->pitch;
			for (int x = 0; x < rgba->w; ++x)
			{
				const std::uint8_t* p = row + static_cast<std::ptrdiff_t>(x) * 4;
				image.Set(x, y, Rgba{p[0], p[1], p[2], p[3]});
			}
		}
		return {.image = std::move(image), .error = {}};
	}

	bool SaveImage(const Image& image, const std::filesystem::path& file)
	{
		if (image.IsEmpty()) return false;
		const std::string path = core::PathText(file);
		// The surface only borrows the pixels, and SDL_SavePNG doesn't write to them.
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
		void* pixels = const_cast<Rgba*>(image.Pixels().data());
		const SurfacePtr surface(
		    SDL_CreateSurfaceFrom(image.Width(), image.Height(), SDL_PIXELFORMAT_RGBA32, pixels, image.Width() * 4));
		if (!surface || !SDL_SavePNG(surface.get(), path.c_str()))
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SaveImage failed: %s", SDL_GetError());
			return false;
		}
		return true;
	}
} // namespace engine::graphics
