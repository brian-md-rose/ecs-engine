#pragma once

#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <vector>

// Where the engine reads the game's assets from. Every loader (images, sounds, music, scenes, data tables, sprite
// sheets, the game's own text files) asks the current AssetSource for bytes rather than opening files itself, so the
// place the bytes come from can change without touching the loaders. The default source, LooseFolderSource, reads
// plain files, which is what every game did before this existed. Pure: no SDL.
//
// Only assets go through here. Things the player or the editor writes (save files, settings, screenshots, a scene the
// editor saves) are plain files and keep using the filesystem.
namespace engine::core
{
	using ByteBuffer = std::vector<unsigned char>;

	inline constexpr std::uintmax_t kNoByteLimit = std::numeric_limits<std::uintmax_t>::max();

	struct BytesResult
	{
		std::optional<ByteBuffer> bytes; // nullopt on failure
		std::string error;               // why, when bytes is empty
	};

	class AssetSource
	{
	public:
		AssetSource() = default;
		AssetSource(const AssetSource&) = delete;
		AssetSource& operator=(const AssetSource&) = delete;
		virtual ~AssetSource() = default;

		// The whole file, unless it is bigger than maxBytes (then it is not read, and the error says so).
		[[nodiscard]] virtual BytesResult ReadBytes(const std::filesystem::path& file,
		                                            std::uintmax_t maxBytes) const = 0;

		[[nodiscard]] virtual bool Exists(const std::filesystem::path& file) const = 0;

		// The files directly inside a folder (not folders), sorted by path. nullopt if the folder can't be read, with
		// the reason in `error`.
		[[nodiscard]] virtual std::optional<std::vector<std::filesystem::path>>
		ListFiles(const std::filesystem::path& folder, std::string& error) const = 0;

		// A number that changes when the file's contents change (a write time, for plain files); nullopt if there is no
		// such file. Only compared with an earlier value from the same source, never read as a time.
		[[nodiscard]] virtual std::optional<std::int64_t> Stamp(const std::filesystem::path& file) const = 0;
	};

	// Plain files on disk, with the paths used as given.
	class LooseFolderSource final : public AssetSource
	{
	public:
		[[nodiscard]] BytesResult ReadBytes(const std::filesystem::path& file, std::uintmax_t maxBytes) const override;
		[[nodiscard]] bool Exists(const std::filesystem::path& file) const override;
		[[nodiscard]] std::optional<std::vector<std::filesystem::path>> ListFiles(const std::filesystem::path& folder,
		                                                                          std::string& error) const override;
		[[nodiscard]] std::optional<std::int64_t> Stamp(const std::filesystem::path& file) const override;
	};

	// The source the loaders use: a LooseFolderSource until SetAssetSource says otherwise. Not thread-safe: set it
	// at start-up, before anything loads.
	[[nodiscard]] const AssetSource& Assets();

	// Use `source` from now on (it must outlive its use), or the loose-folder default for nullptr.
	void SetAssetSource(const AssetSource* source) noexcept;

	// Sets a source for a scope (a test), then puts the previous one back.
	class ScopedAssetSource
	{
	public:
		explicit ScopedAssetSource(const AssetSource& source) noexcept;
		ScopedAssetSource(const ScopedAssetSource&) = delete;
		ScopedAssetSource& operator=(const ScopedAssetSource&) = delete;
		~ScopedAssetSource();

	private:
		const AssetSource* previous;
	};

	// Shorthands on Assets().
	[[nodiscard]] BytesResult ReadAssetBytes(const std::filesystem::path& file,
	                                         std::uintmax_t maxBytes = kNoByteLimit);
	[[nodiscard]] std::optional<std::string> ReadAssetText(const std::filesystem::path& file);
} // namespace engine::core
