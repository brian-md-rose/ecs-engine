#pragma once
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "graphics/spritelibrary.hpp"

namespace engine::graphics
{
	// Loads sheet files (a .sheet manifest of PNGs, or a text pixel sheet; see LoadSheetFile) into the library in
	// order, so a later file overrides the sprites of an earlier one by name. A file that is missing or does not load
	// is skipped and reported: the result has one "path:line: message" per problem and is empty when every file
	// loaded. Each sprite's Source is the file's path as given.
	[[nodiscard]] std::vector<std::string> LoadSpriteFiles(SpriteLibrary& library,
	                                                       std::span<const std::filesystem::path> files);
} // namespace engine::graphics
