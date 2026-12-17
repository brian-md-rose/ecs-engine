#pragma once

#include <array>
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
//   header   48 bytes: magic "ECSPAK\x1a\n" (8), version u32 (=1), header size u32 (=48), flags u32, key id u32,
//            index offset u64, index size u64, index CRC-32 u32 (of the index bytes as stored), reserved u32 (0)
//   files    each file's bytes, one after another in path order
//   index    count u32, then per file (sorted by path, each path once):
//            path length u32, path (UTF-8, '/' separators, relative), offset u64, size u64, CRC-32 of the file u32,
//            compression u32 (0 = none), reserved u32 (0)
//
// Encrypted packs (flags = 1, key id = the id of the key): the same layout, but the index and every file are sealed with
// XChaCha20-Poly1305 (Monocypher). A sealed piece is nonce (24 bytes), tag (16 bytes), then the encrypted bytes; for a
// file the entry's size is the size of the file itself and what is stored is size + 40 bytes. The tag covers more than the
// bytes: the index's covers the whole header (with its index CRC field as zero), a file's covers its path and size, so a
// header can't be edited and a file can't be moved to another path. The nonces come from a keyed hash of what is being
// sealed, so the same files and key always give the same pack. A game that has a key refuses a pack that is not
// encrypted with it, so an attacker can't swap in a plain pack of their own.
//
// A pack that is not exactly this, or whose numbers don't add up, is refused with a message; nothing in it is trusted
// before it has been checked. A key in an executable can be found by anyone who looks: this keeps files from being read
// or changed casually, nothing more.
namespace engine::core
{
	inline constexpr std::uint32_t kPackVersion = 1;

	// The format's internals (Internal, docs/api-stability.md). The old names in engine::core forward for one release.
	namespace detail
	{
		inline constexpr std::size_t kPackHeaderBytes = 48;
		inline constexpr std::uint32_t kPackMaxEntries = 1'000'000;
		inline constexpr std::size_t kPackMaxPathBytes = 1024;
		inline constexpr std::uint32_t kPackFlagEncrypted = 1;
		inline constexpr std::size_t kPackSealOverhead = 24 + 16; // nonce and tag in front of each sealed piece
	} // namespace detail
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]]
	inline constexpr std::size_t kPackHeaderBytes = detail::kPackHeaderBytes;
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]]
	inline constexpr std::uint32_t kPackMaxEntries = detail::kPackMaxEntries;
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]]
	inline constexpr std::size_t kPackMaxPathBytes = detail::kPackMaxPathBytes;
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]]
	inline constexpr std::uint32_t kPackFlagEncrypted = detail::kPackFlagEncrypted;
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]]
	inline constexpr std::size_t kPackSealOverhead = detail::kPackSealOverhead;

	// A pack's secret: 32 bytes and a number that says which key it is (not secret, never 0), so a game can tell that a
	// pack was made for another key and so keys can change between versions.
	struct PackKey
	{
		std::uint32_t id = 0;
		std::array<unsigned char, 32> bytes{};
	};

	// A key from 64 hexadecimal digits (surrounding whitespace is ignored). Nothing if the text isn't that or `id` is 0.
	[[nodiscard]] std::optional<PackKey> ParsePackKey(std::string_view hex, std::uint32_t id);

	// Writes a new random key (64 hexadecimal digits and a newline) to `file`, limited to its owner where the system
	// has such permissions. Refuses to overwrite a file. False, with the reason in `error`, if it can't.
	bool WritePackKeyFile(const std::filesystem::path& file, std::string& error);

	// Reads a key file (64 hex digits, see ParsePackKey) from disk, as a plain file, not an asset. Nothing, with the
	// reason in `error`, if it can't be read or isn't a key.
	[[nodiscard]] std::optional<PackKey> ReadPackKeyFile(const std::filesystem::path& file, std::uint32_t id,
	                                                    std::string& error);

	namespace detail
	{
		// The CRC-32 (the zlib/PNG one) of bytes.
		[[nodiscard]] std::uint32_t Crc32(std::span<const unsigned char> bytes) noexcept;

		// Whether text is a path a pack can hold: relative, '/' separators, no empty, "." or ".." parts, no backslash,
		// colon or control character, at most kPackMaxPathBytes long.
		[[nodiscard]] bool IsValidPackPath(std::string_view text) noexcept;

		// `file` as a pack path relative to `root` (both compared after cleaning up "." and ".."), or nothing if it
		// isn't inside root or isn't a valid pack path.
		[[nodiscard]] std::optional<std::string> PackPathOf(const std::filesystem::path& file,
		                                                    const std::filesystem::path& root);
	} // namespace detail
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline std::uint32_t Crc32(std::span<const unsigned char> bytes) noexcept
	{
		return detail::Crc32(bytes);
	}
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline bool IsValidPackPath(std::string_view text) noexcept
	{
		return detail::IsValidPackPath(text);
	}
	[[deprecated("moved to engine::core::detail (Internal); removed in the next minor release")]] [[nodiscard]]
	inline std::optional<std::string> PackPathOf(const std::filesystem::path& file, const std::filesystem::path& root)
	{
		return detail::PackPathOf(file, root);
	}

	// Collects files and writes a pack. The same files always give the same bytes.
	class PackWriter
	{
	public:
		// Seals the pack with `key` when it is built. False if the key's id is 0.
		bool SetKey(const PackKey& newKey);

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
		std::optional<PackKey> key;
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
		//
		// `key` is the game's key, or nullptr for a game with none. A game with a key opens only packs sealed with that
		// key (an unsealed pack, or one made with another key, is refused); a game without one opens only unsealed packs.
		[[nodiscard]] static std::unique_ptr<AssetPack> OpenMemory(ByteBuffer bytes, std::string& error,
		                                                           const PackKey* key = nullptr);
		[[nodiscard]] static std::unique_ptr<AssetPack> OpenFile(const std::filesystem::path& file, std::string& error,
		                                                         const PackKey* key = nullptr);

		AssetPack(const AssetPack&) = delete;
		AssetPack& operator=(const AssetPack&) = delete;
		~AssetPack(); // wipes the key

		// Sorted by path.
		[[nodiscard]] const std::vector<Entry>& Entries() const noexcept { return entries; }
		[[nodiscard]] const Entry* Find(std::string_view path) const noexcept;

		// A file's bytes, checked against its CRC-32; not read if bigger than maxBytes. Not thread-safe.
		[[nodiscard]] BytesResult Read(std::string_view path, std::uintmax_t maxBytes) const;

	private:
		AssetPack() = default;

		// Reads and checks the header and the index; fills entries. totalSize and the backing must be set first.
		[[nodiscard]] bool Load(std::string& error, const PackKey* key);
		[[nodiscard]] bool ParseIndex(const ByteBuffer& index, std::string& error);
		[[nodiscard]] bool ReadRange(std::uint64_t offset, std::uint64_t size, ByteBuffer& out) const;

		std::vector<Entry> entries;
		ByteBuffer memory;                    // the whole pack, when opened from memory
		mutable std::ifstream stream;         // the pack file, when opened from a file
		std::uint64_t totalSize = 0;          // bytes in the pack
		std::uint64_t dataEnd = 0;            // where the files stop and the index starts
		std::optional<std::array<unsigned char, 32>> sealKey; // set for an encrypted pack: derived from the game's key
		std::size_t overhead = 0;             // bytes stored with each file besides its own: kPackSealOverhead when sealed
	};

	// An AssetSource that serves the files of a pack. A path is looked up relative to `root` (for a game, its assets
	// folder, as the loaders are given paths like root/scenes/title.json); anything outside root or not in the pack
	// does not exist. The pack never changes, so every Stamp stays the same. Use with SetAssetSource.
	class PackSource final : public AssetSource
	{
	public:
		PackSource(std::unique_ptr<AssetPack> pack, std::filesystem::path root);

		// Paths outside root (a game's own `data/` folder beside `assets/`) are normally "not there". With this on they
		// are read from the plain files instead, so a game can pack only its assets folder. Paths under root still come
		// from the pack alone: a file missing from the pack does not fall back to a loose one. Off by default.
		void SetLooseOutsideRoot(bool on) noexcept { looseOutsideRoot = on; }

		[[nodiscard]] BytesResult ReadBytes(const std::filesystem::path& file, std::uintmax_t maxBytes) const override;
		[[nodiscard]] bool Exists(const std::filesystem::path& file) const override;
		[[nodiscard]] std::optional<std::vector<std::filesystem::path>> ListFiles(const std::filesystem::path& folder,
		                                                                          std::string& error) const override;
		[[nodiscard]] std::optional<std::int64_t> Stamp(const std::filesystem::path& file) const override;

	private:
		std::unique_ptr<AssetPack> pack;
		std::filesystem::path root;
		bool looseOutsideRoot = false;
		LooseFolderSource loose;

		[[nodiscard]] bool Loose(const std::filesystem::path& file) const;
	};
} // namespace engine::core

namespace engine::core
{
	// Opens `pakFile` and makes it the asset source (see SetAssetSource), with `root` the folder the loaders' paths start
	// with (for a game: its assets folder next to the executable). The pack stays open for the rest of the run; calling
	// this again replaces it. `key` is the game's key (see AssetPack::OpenFile). False, with the reason in `error`, if the
	// file isn't a good pack; the asset source is then unchanged. Call it once at start-up, before anything loads (not
	// thread-safe). With looseOutsideRoot, paths outside `root` (a `data/` folder beside `assets/`) are read as plain
	// files while everything under `root` still comes from the pack alone (see PackSource::SetLooseOutsideRoot).
	bool UseAssetPack(const std::filesystem::path& pakFile, const std::filesystem::path& root, std::string& error,
	                  const PackKey* key = nullptr, bool looseOutsideRoot = false);

	// Stops using the pack UseAssetPack opened and closes its file (the loose-folder source is current again). Does
	// nothing if there is none. A pack file stays open, and on Windows locked, until this or the end of the run.
	void ReleaseAssetPack() noexcept;
} // namespace engine::core
