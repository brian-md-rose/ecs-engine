#pragma once
#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/json.hpp"
#include "difficulty.hpp"
#include "enemytuning.hpp"
#include "graphics/animation.hpp"
#include "graphics/atlas.hpp"
#include "graphics/font.hpp"
#include "graphics/pixelsheet.hpp"
#include "pickups.hpp"
#include "walltiles.hpp"

// Everything MazeGame loads from assets/ besides the maze: the pictures (packed into one atlas),
// the font and the animation clips cut from it, and how hard each level is.
namespace game
{
	// The scene files (assets/scenes/*.json), parsed, by file name without the extension.
	using SceneFiles = std::map<std::string, engine::core::JsonValue, std::less<>>;

	inline constexpr int kGlyphAdvance = 6;    // pixels from one character to the next
	inline constexpr int kGlyphLineHeight = 8; // and from one line to the next

	// Resource: every animation the game shows, cut from the atlas, with its timing. A clip that
	// was never loaded is empty (0 x 0) and draws nothing, which is what the tests run with.
	struct SpriteClips
	{
		engine::graphics::Clip playerRight; // drawn mirrored for left
		engine::graphics::Clip playerDown;
		engine::graphics::Clip playerUp;
		engine::graphics::Clip playerDeath; // plays once while Dying
		std::array<engine::graphics::Clip, kPersonalityCount> enemies{};
		engine::graphics::Clip frightened;
		engine::graphics::Clip frightenedFlash; // the fright's warning, alternating with frightened
		engine::graphics::Clip returning;
		engine::graphics::Clip pellet;
		engine::graphics::Clip powerPellet;
		engine::graphics::Clip fruit;
		engine::graphics::Clip door;
		// The UI demo's pictures (see uidemo.hpp): one frame each, so firstFrame is the whole picture.
		engine::graphics::Clip panel;
		engine::graphics::Clip button;
		engine::graphics::Clip buttonHover;
		engine::graphics::Clip buttonPressed;
		engine::graphics::Clip cursor;
		std::array<engine::graphics::Clip, kWallTileCount> walls{}; // by WallMask
		// All the wall tiles side by side, in WallMask order: the Tileset picture of the maze's wall layer. Each
		// walls[mask] is one cell of it.
		engine::graphics::PixelRect wallStrip{};
	};

	struct GameAssets
	{
		engine::graphics::Atlas atlas; // empty until loaded: then nothing but shapes is drawn
		engine::graphics::BitmapFont font;
		SpriteClips clips;
		DifficultyTable difficulty = FallbackDifficulty(); // assets/levels.txt once loaded
		SceneFiles scenes;                                 // assets/scenes/*.json once loaded; empty if not
		PickupPoints points;                               // assets/data/pickups.json once loaded
		std::filesystem::path rules;                       // assets/scripts/rules.lua: the gameplay rules (luarules.hpp)
		std::filesystem::path ai;                          // assets/scripts/ai.lua: the enemies' AI (luarules.hpp)
	};

	// The sprites the game needs that spriteSheet doesn't have.
	[[nodiscard]] std::vector<std::string> MissingSprites(const engine::graphics::PixelSheet& spriteSheet);

	// Packs the sheets into one atlas, with the sixteen wall tiles built from the wall pieces.
	// Every sprite of fontSheet whose name is a single character becomes that character's glyph;
	// spriteSheet's sprites become the clips. Sprites that are missing (MissingSprites) give
	// empty clips. Pure: no files, no SDL.
	[[nodiscard]] GameAssets BuildGameAssets(const engine::graphics::PixelSheet& fontSheet,
	                                         const engine::graphics::PixelSheet& spriteSheet);

	// Reads sprites/font and sprites/sprites (each a .sheet manifest of PNGs if there is one,
	// else the .txt pixel sheet) and levels.txt from folder (the assets folder) and builds the
	// assets. On failure, logs the error with the file, line and column (or the
	// missing sprites) to the log and returns nothing.
	[[nodiscard]] std::optional<GameAssets> LoadGameAssets(const std::filesystem::path& folder);
} // namespace game
