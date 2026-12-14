#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/assetsource.hpp"

// An AssetSource over files held in memory, for tests of code that loads assets: nothing touches the disk. Paths are
// compared as given.
namespace engine::test
{
	class MemorySource final : public core::AssetSource
	{
	public:
		void Put(const std::filesystem::path& file, const std::string& text)
		{
			Put(file, core::ByteBuffer(text.begin(), text.end()));
		}

		void Put(const std::filesystem::path& file, core::ByteBuffer bytes)
		{
			Entry& entry = files[file];
			entry.bytes = std::move(bytes);
			++entry.stamp;
		}

		void Remove(const std::filesystem::path& file) { files.erase(file); }

		// How many times ReadBytes was asked for a file.
		[[nodiscard]] int Reads(const std::filesystem::path& file) const
		{
			const auto found = reads.find(file);
			return found == reads.end() ? 0 : found->second;
		}

		[[nodiscard]] core::BytesResult ReadBytes(const std::filesystem::path& file,
		                                          std::uintmax_t maxBytes) const override
		{
			++reads[file];
			const auto found = files.find(file);
			if (found == files.end()) return {.bytes = std::nullopt, .error = "no such file in memory"};
			if (found->second.bytes.size() > maxBytes) return {.bytes = std::nullopt, .error = "the file is too big"};
			return {.bytes = found->second.bytes, .error = {}};
		}

		[[nodiscard]] bool Exists(const std::filesystem::path& file) const override { return files.contains(file); }

		[[nodiscard]] std::optional<std::vector<std::filesystem::path>> ListFiles(const std::filesystem::path& folder,
		                                                                          std::string& error) const override
		{
			std::vector<std::filesystem::path> found;
			bool folderKnown = false;
			for (const auto& [path, entry] : files)
			{
				if (path.parent_path() == folder) found.push_back(path);
				if (path.parent_path() == folder || path.string().starts_with(folder.string())) folderKnown = true;
			}
			if (!folderKnown)
			{
				error = "no such folder in memory";
				return std::nullopt;
			}
			std::sort(found.begin(), found.end());
			return found;
		}

		[[nodiscard]] std::optional<std::int64_t> Stamp(const std::filesystem::path& file) const override
		{
			const auto found = files.find(file);
			if (found == files.end()) return std::nullopt;
			return found->second.stamp;
		}

	private:
		struct Entry
		{
			core::ByteBuffer bytes;
			std::int64_t stamp = 0;
		};
		std::map<std::filesystem::path, Entry> files;
		mutable std::map<std::filesystem::path, int> reads;
	};
} // namespace engine::test
