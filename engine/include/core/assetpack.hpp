#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/assetsource.hpp"

// A pack: many asset files in one file, read back by their path. This is the on-disk format (version 1) plus a writer, a
// reader and an AssetSource over a pack. No SDL.
//
// Layout, all numbers little-endian whatever the machine:
//
//   header   48 bytes: magic "ECSPAK\x1a\n" (8), version u32 (=1), header size u32 (=48), flags u32 (0), key id u32 (0),
//            index offset u64, index size u64, index CRC-32 u32, reserved u32 (0)
//   files    each file's bytes, one after another in path order
//   index    count u32, then per file (sorted by path, each path once):
//            path length u32, path (UTF-8, '/' separators, relative), offset u64, size u64, CRC-32 of the file u32,
//            compression u32 (0 = none), reserved u32 (0)
//
// A pack that is not exactly this, or whose numbers don't add up, is refused with a message; nothing in it is trusted
// before it has been checked. The flags and the key id are reserved for an encrypted index and files (a later step);
// a pack with either set is refused for now.
namespace engine::core
{
	inline constexpr std::uint32_t kPackVersion = 1;
	inline constexpr std::size_t kPackHeaderBytes = 48;
	inline constexpr std::uint32_t kPackMaxEntries = 1'000'000;
	inline constexpr std::size_t kPackMaxPathBytes = 1024;

	// The CRC-32 (the zlib/PNG one) of bytes.
	[[nodiscard]] std::uint32_t Crc32(std::span<const unsigned char> bytes) noexcept;

	// Whether text is a path a pack can hold: relative, '/' separators, no empty, "." or ".." parts, no backslash, colon
	// or control character, at most kPackMaxPathBytes long.
	[[nodiscard]] bool IsValidPackPath(std::string_view text) noexcept;

	// `file` as a pack path relative to `root` (both compared after cleaning up "." and ".."), or nothing if it isn't
	// inside root or isn't a valid pack path.
	[[nodiscard]] std::optional<std::string> PackPathOf(const std::filesystem::path& file,
	                                                    const std::filesystem::path& root);

	// Collects files and writes a pack. The same files always give the same bytes.
	class PackWriter
	{
	public:
		// Adds a file. False, with the reason in `error`, if the path is not valid or is already in the pack.
		bool Add(std::string_view path, std::span<const unsigned char> bytes, std::string& error);

		[[nodiscard]] std::size_t Count() const noexcept { return files.size(); }

		// The whole pack.
		[[nodiscard]] ByteBuffer Build() const;

		// Build(), written to `file` (via a temporary file, so a failed write leaves the old one). False if it can't
		// be written, with the reason in `error`.
		bool WriteFile(const std::filesystem::path& file, std::string& error) const;

	private:
		std::map<std::string, ByteBuffer, std::less<>> files; // sorted by path
	};

	// Adds every file below `folder`, at any depth, to `writer` under its path relative to `folder`. Reads plain files
	// whatever the current AssetSource is. `include`, if given, is asked with each relative path and leaves out the file
	// when it says false. False, with the reason (naming the file) in `error`, if a file can't be read or its path can't
	// go in a pack; the writer may then hold some of the files.
	bool AddFolderToPack(PackWriter& writer, const std::filesystem::path& folder, std::string& error,
	                     const std::function<bool(std::string_view)>& include = {});

	// An opened pack: the index in memory, the files read on request.
	class AssetPack
	{
	public:
		struct Entry
		{
			std::string path;
			std::uint64_t offset = 0;
			std::uint64_t size = 0;
			std::uint32_t crc = 0;
		};

		// Opens a pack held in memory (the bytes are kept) or in a file (the index is read; files are read on demand
		// from the open file). nullptr, with the reason in `error`, if it is not a good pack.
		[[nodiscard]] static std::unique_ptr<AssetPack> OpenMemory(ByteBuffer bytes, std::string& error);
		[[nodiscard]] static std::unique_ptr<AssetPack> OpenFile(const std::filesystem::path& file, std::string& error);

		AssetPack(const AssetPack&) = delete;
		AssetPack& operator=(const AssetPack&) = delete;
		~AssetPack() = default;

		// Sorted by path.
		[[nodiscard]] const std::vector<Entry>& Entries() const noexcept { return entries; }
		[[nodiscard]] const Entry* Find(std::string_view path) const noexcept;

		// A file's bytes, checked against its CRC-32; not read if bigger than maxBytes. Not thread-safe.
		[[nodiscard]] BytesResult Read(std::string_view path, std::uintmax_t maxBytes) const;

	private:
		AssetPack() = default;

		// Reads and checks the header and the index; fills entries. totalSize and the backing must be set first.
		[[nodiscard]] bool Load(std::string& error);
		[[nodiscard]] bool ParseIndex(const ByteBuffer& index, std::string& error);
		[[nodiscard]] bool ReadRange(std::uint64_t offset, std::uint64_t size, ByteBuffer& out) const;

		std::vector<Entry> entries;
		ByteBuffer memory;                    // the whole pack, when opened from memory
		mutable std::ifstream stream;         // the pack file, when opened from a file
		std::uint64_t totalSize = 0;          // bytes in the pack
		std::uint64_t dataEnd = 0;            // where the files stop and the index starts
	};

	// An AssetSource that serves the files of a pack. A path is looked up relative to `root` (for a game, its assets
	// folder, as the loaders are given paths like root/scenes/title.json); anything outside root or not in the pack
	// does not exist. The pack never changes, so every Stamp stays the same. Use with SetAssetSource.
	class PackSource final : public AssetSource
	{
	public:
		PackSource(std::unique_ptr<AssetPack> pack, std::filesystem::path root);

		[[nodiscard]] BytesResult ReadBytes(const std::filesystem::path& file, std::uintmax_t maxBytes) const override;
		[[nodiscard]] bool Exists(const std::filesystem::path& file) const override;
		[[nodiscard]] std::optional<std::vector<std::filesystem::path>> ListFiles(const std::filesystem::path& folder,
		                                                                          std::string& error) const override;
		[[nodiscard]] std::optional<std::int64_t> Stamp(const std::filesystem::path& file) const override;

	private:
		std::unique_ptr<AssetPack> pack;
		std::filesystem::path root;
	};
} // namespace engine::core

namespace engine::core
{
	// Opens `pakFile` and makes it the asset source (see SetAssetSource), with `root` the folder the loaders' paths start
	// with (for a game: its assets folder next to the executable). The pack stays open for the rest of the run; calling
	// this again replaces it. False, with the reason in `error`, if the file isn't a good pack; the asset source is then
	// unchanged. Call it once at start-up, before anything loads (not thread-safe).
	bool UseAssetPack(const std::filesystem::path& pakFile, const std::filesystem::path& root, std::string& error);

	// Stops using the pack UseAssetPack opened and closes its file (the loose-folder source is current again). Does
	// nothing if there is none. A pack file stays open, and on Windows locked, until this or the end of the run.
	void ReleaseAssetPack() noexcept;
} // namespace engine::core
