#pragma once

// Provisional: may change in a minor release (docs/api-stability.md).

#include <filesystem>

#include "ecs/typeregistry.hpp"

namespace engine::content
{
	// Reads every sprite sheet under folder (each .sheet manifest) and reports what the engine's own loader finds: a
	// manifest that does not parse, a PNG that is missing or cannot be read, a PNG whose size does not fit the frames
	// the manifest says, a name used twice. This needs the image loader, so it is in engine::platform, though it
	// opens no window. The path of an issue is the manifest's path relative to folder, with ":line" where known.
	void CheckSheets(const std::filesystem::path& folder, ecs::Issues& issues);
} // namespace engine::content
