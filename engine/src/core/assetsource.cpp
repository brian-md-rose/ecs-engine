#include "core/assetsource.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <system_error>
#include <utility>

namespace engine::core
{
	namespace
	{
		const LooseFolderSource kLooseSource;
		// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
		const AssetSource* current = nullptr; // nullptr: kLooseSource
	} // namespace

	BytesResult LooseFolderSource::ReadBytes(const std::filesystem::path& file, std::uintmax_t maxBytes) const
	{
		std::error_code error;
		const std::uintmax_t size = std::filesystem::file_size(file, error);
		if (error) return {.bytes = std::nullopt, .error = "can't read the file (" + error.message() + ")"};
		if (size > maxBytes || size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max()))
			return {.bytes = std::nullopt, .error = "the file is too big"};

		ByteBuffer bytes(static_cast<std::size_t>(size));
		std::ifstream in(file, std::ios::binary);
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
		if (!in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
			return {.bytes = std::nullopt, .error = "can't read the file"};
		return {.bytes = std::move(bytes), .error = {}};
	}

	bool LooseFolderSource::Exists(const std::filesystem::path& file) const
	{
		std::error_code error;
		return std::filesystem::exists(file, error) && !error;
	}

	std::optional<std::vector<std::filesystem::path>> LooseFolderSource::ListFiles(const std::filesystem::path& folder,
	                                                                               std::string& error) const
	{
		std::error_code code;
		std::vector<std::filesystem::path> files;
		for (const auto& entry : std::filesystem::directory_iterator(folder, code))
		{
			std::error_code statusError;
			const bool regular = entry.is_regular_file(statusError);
			if (statusError)
			{
				code = statusError; // can't tell what it is: report it rather than guess
				break;
			}
			if (regular) files.push_back(entry.path());
		}
		if (code)
		{
			error = code.message();
			return std::nullopt;
		}
		std::sort(files.begin(), files.end());
		return files;
	}

	std::optional<std::int64_t> LooseFolderSource::Stamp(const std::filesystem::path& file) const
	{
		std::error_code error;
		const auto time = std::filesystem::last_write_time(file, error);
		if (error) return std::nullopt;
		return static_cast<std::int64_t>(time.time_since_epoch().count());
	}

	const AssetSource& Assets()
	{
		return current != nullptr ? *current : kLooseSource;
	}

	void SetAssetSource(const AssetSource* source) noexcept
	{
		current = source;
	}

	ScopedAssetSource::ScopedAssetSource(const AssetSource& source) noexcept : previous(current)
	{
		current = &source;
	}

	ScopedAssetSource::~ScopedAssetSource()
	{
		current = previous;
	}

	BytesResult ReadAssetBytes(const std::filesystem::path& file, std::uintmax_t maxBytes)
	{
		return Assets().ReadBytes(file, maxBytes);
	}

	std::optional<std::string> ReadAssetText(const std::filesystem::path& file)
	{
		BytesResult result = Assets().ReadBytes(file, kNoByteLimit);
		if (!result.bytes) return std::nullopt;
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
		return std::string(reinterpret_cast<const char*>(result.bytes->data()), result.bytes->size());
	}
} // namespace engine::core
