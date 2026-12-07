#include "graphics/spritelibrary.hpp"

#include <utility>

#include "core/assert.hpp"

namespace engine::graphics
{
	const SpriteLibrary::Entry* SpriteLibrary::Find(std::string_view name) const noexcept
	{
		const auto found = byName.find(std::string(name));
		return found == byName.end() ? nullptr : &entries[found->second];
	}

	bool SpriteLibrary::Add(std::string name, Image image, int frames, std::string_view source)
	{
		ENGINE_VERIFY(frames >= 1 && image.Width() % frames == 0, "a sprite's width must be a whole number of frames");
		atlas.reset();
		Entry entry{.name = name,
		            .source = std::string(source),
		            .frameWidth = image.Width() / frames,
		            .frameHeight = image.Height(),
		            .frames = frames,
		            .image = std::move(image)};
		const auto found = byName.find(name);
		if (found != byName.end())
		{
			entries[found->second] = std::move(entry);
			return true;
		}
		byName.emplace(std::move(name), entries.size());
		entries.push_back(std::move(entry));
		return false;
	}

	std::size_t SpriteLibrary::Add(const PixelSheet& sheet, std::string_view source)
	{
		std::size_t replaced = 0;
		for (const SheetSprite& sprite : sheet.sprites)
			if (Add(sprite.name, sprite.image, sprite.frames, source)) ++replaced;
		return replaced;
	}

	std::vector<std::string> SpriteLibrary::Names() const
	{
		std::vector<std::string> names;
		names.reserve(entries.size());
		for (const Entry& entry : entries) names.push_back(entry.name);
		return names;
	}

	std::string_view SpriteLibrary::Source(std::string_view name) const noexcept
	{
		const Entry* entry = Find(name);
		return entry == nullptr ? std::string_view{} : std::string_view(entry->source);
	}

	const Atlas& SpriteLibrary::GetAtlas() const
	{
		if (!atlas)
		{
			std::vector<const Image*> images;
			images.reserve(entries.size());
			for (const Entry& entry : entries) images.push_back(&entry.image);
			atlas = PackAtlas(images);
		}
		return *atlas;
	}

	std::optional<PixelRect> SpriteLibrary::Region(std::string_view name) const
	{
		const Entry* entry = Find(name);
		if (entry == nullptr) return std::nullopt;
		PixelRect region = GetAtlas().regions[static_cast<std::size_t>(entry - entries.data())];
		region.width = entry->frameWidth;
		return region;
	}

	std::optional<Clip> SpriteLibrary::ClipOf(std::string_view name, float secondsPerFrame, bool loop) const
	{
		const Entry* entry = Find(name);
		const std::optional<PixelRect> region = Region(name);
		if (entry == nullptr || !region) return std::nullopt;
		return Clip{.firstFrame = *region, .frames = entry->frames, .secondsPerFrame = secondsPerFrame, .loop = loop};
	}

	std::optional<Sprite> SpriteLibrary::SpriteOf(std::string_view name) const
	{
		const std::optional<PixelRect> region = Region(name);
		if (!region) return std::nullopt;
		return Sprite{.source = *region};
	}
} // namespace engine::graphics
