#include "graphics/spritelibraryfile.hpp"

#include "core/text.hpp"
#include "graphics/sheetmanifest.hpp"

namespace engine::graphics
{
	std::vector<std::string> LoadSpriteFiles(SpriteLibrary& library, std::span<const std::filesystem::path> files)
	{
		std::vector<std::string> problems;
		for (const std::filesystem::path& file : files)
		{
			const PixelSheetResult result = LoadSheetFile(file);
			if (!result.sheet)
			{
				problems.push_back(core::FormatError(file.generic_string(), result.error));
				continue;
			}
			library.Add(*result.sheet, file.generic_string());
		}
		return problems;
	}
} // namespace engine::graphics
