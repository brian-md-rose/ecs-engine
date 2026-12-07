#include "content/sheetcheck.hpp"

#include <algorithm>
#include <string>
#include <system_error>
#include <vector>

#include "graphics/sheetmanifest.hpp"

namespace engine::content
{
	void CheckSheets(const std::filesystem::path& folder, ecs::Issues& issues)
	{
		std::error_code error;
		std::vector<std::filesystem::path> manifests;
		for (std::filesystem::recursive_directory_iterator it(folder, error), end; !error && it != end;
		     it.increment(error))
		{
			if (it->is_regular_file(error) && it->path().extension() == ".sheet") manifests.push_back(it->path());
		}
		if (error)
		{
			issues.errors.push_back({folder.generic_string(), "could not read the folder: " + error.message()});
			return;
		}
		std::ranges::sort(manifests);
		for (const std::filesystem::path& manifest : manifests)
		{
			const graphics::PixelSheetResult result = graphics::LoadSheetManifest(manifest);
			if (result.sheet) continue;
			std::string path = std::filesystem::relative(manifest, folder, error).generic_string();
			if (error) path = manifest.generic_string();
			if (result.error.line > 0) path += ":" + std::to_string(result.error.line);
			issues.errors.push_back({std::move(path), result.error.message});
		}
	}
} // namespace engine::content
