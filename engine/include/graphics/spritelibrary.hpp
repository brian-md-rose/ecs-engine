#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "graphics/animation.hpp"
#include "graphics/atlas.hpp"
#include "graphics/image.hpp"
#include "graphics/pixelsheet.hpp"
#include "graphics/sprite.hpp"

// Sprites by name, from as many sheets as a game likes. Add the engine's or a template's sheet first, then the game's
// own: a sprite whose name is already there is replaced, so a game restyles one picture by drawing a sprite of the
// same name instead of copying a whole sheet. The library packs everything into one atlas for the Renderer2D and
// finds each sprite's place in it by name.
//
//     graphics::SpriteLibrary sprites;
//     sprites.Add(graphics::StockFontSheet(), "stock font");
//     sprites.Add(*LoadSheetFile("sprites/sprites.sheet").sheet, "sprites/sprites.sheet");
//     sprites.Add(*LoadSheetFile("sprites/mods.sheet").sheet, "sprites/mods.sheet");   // overrides by name
//
//     renderer2d.SetAtlas(sprites.GetAtlas());
//     world.registry.Add<graphics::Sprite>(npc, *sprites.SpriteOf("villager"));
//     world.registry.Add<graphics::Animation>(npc, {.clip = *sprites.ClipOf("villager_walk", 0.15f)});
//
// Files are read by LoadSpriteFiles (graphics/spritelibraryfile.hpp). Adding or replacing a sprite makes the atlas be
// packed again the next time GetAtlas or a region is asked for, so regions and the atlas from before are out of date:
// ask again after changes.
namespace engine::graphics
{
	class SpriteLibrary
	{
		struct Entry
		{
			std::string name;
			std::string source;
			int frameWidth = 0;
			int frameHeight = 0;
			int frames = 1;
			Image image;
		};
		std::vector<Entry> entries;
		std::unordered_map<std::string, std::size_t> byName;
		mutable std::optional<Atlas> atlas;

		[[nodiscard]] const Entry* Find(std::string_view name) const noexcept;

	public:
		// Adds every sprite of the sheet; one with a name the library has replaces it (and keeps its place in the
		// order). `source` says where the sheet came from, for Source. Returns how many sprites it replaced.
		std::size_t Add(const PixelSheet& sheet, std::string_view source = {});

		// Adds one sprite of `frames` frames side by side in image, or replaces the one of that name. Returns true if
		// it replaced one. The image's width must be a whole number of frames.
		bool Add(std::string name, Image image, int frames = 1, std::string_view source = {});

		[[nodiscard]] bool Has(std::string_view name) const noexcept { return Find(name) != nullptr; }
		[[nodiscard]] std::size_t Count() const noexcept { return entries.size(); }

		// Every name, in the order the sprites were first added.
		[[nodiscard]] std::vector<std::string> Names() const;

		// Where the sprite now defined came from: the `source` of the sheet that last set it. Empty if there is no
		// such sprite.
		[[nodiscard]] std::string_view Source(std::string_view name) const noexcept;

		// All the sprites in one atlas (plus its solid pixel), packed when needed.
		[[nodiscard]] const Atlas& GetAtlas() const;

		// Where the first frame of the sprite is in the atlas (its frame size), or nothing if there is no such sprite.
		[[nodiscard]] std::optional<PixelRect> Region(std::string_view name) const;

		// The sprite's frames as an animation clip, or nothing if there is no such sprite.
		[[nodiscard]] std::optional<Clip> ClipOf(std::string_view name, float secondsPerFrame = 0.125f,
		                                         bool loop = true) const;

		// A Sprite component showing the first frame, or nothing if there is no such sprite.
		[[nodiscard]] std::optional<Sprite> SpriteOf(std::string_view name) const;
	};
} // namespace engine::graphics
