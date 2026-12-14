#include "core/assetpack.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <system_error>
#include <utility>

#include "core/files.hpp"

namespace engine::core
{
	namespace
	{
		constexpr std::array<unsigned char, 8> kMagic{'E', 'C', 'S', 'P', 'A', 'K', 0x1A, '\n'};
		constexpr std::size_t kMinEntryBytes = 4 + 1 + 8 + 8 + 4 + 4 + 4; // a one-letter path

		[[nodiscard]] constexpr std::array<std::uint32_t, 256> MakeCrcTable() noexcept
		{
			std::array<std::uint32_t, 256> table{};
			std::uint32_t next = 0;
			for (std::uint32_t& entry : table) // no indexing: MSVC's analyzer can't see that an index stays below 256
			{
				std::uint32_t c = next++;
				for (int bit = 0; bit < 8; ++bit) c = (c & 1U) != 0 ? 0xEDB88320U ^ (c >> 1) : c >> 1;
				entry = c;
			}
			return table;
		}
		constexpr std::array<std::uint32_t, 256> kCrcTable = MakeCrcTable();

		// Little-endian writing, a byte at a time, so the result doesn't depend on the machine.
		class ByteWriter
		{
		public:
			explicit ByteWriter(ByteBuffer& target) : out(target) {}

			void Put32(std::uint32_t value)
			{
				for (unsigned shift = 0; shift < 32; shift += 8) out.push_back(static_cast<unsigned char>((value >> shift) & 0xFFU));
			}
			void Put64(std::uint64_t value)
			{
				for (unsigned shift = 0; shift < 64; shift += 8) out.push_back(static_cast<unsigned char>((value >> shift) & 0xFFU));
			}
			void PutBytes(std::span<const unsigned char> bytes) { out.insert(out.end(), bytes.begin(), bytes.end()); }

		private:
			ByteBuffer& out;
		};

		// Little-endian reading with every read checked against the end. A failed read leaves ok false for good.
		struct ByteReader
		{
			std::span<const unsigned char> data;
			std::size_t pos = 0;
			bool ok = true;

			[[nodiscard]] std::size_t Left() const noexcept { return data.size() - pos; }

			std::uint32_t Get32()
			{
				if (!ok || Left() < 4)
				{
					ok = false;
					return 0;
				}
				std::uint32_t value = 0;
				for (unsigned i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(data[pos + i]) << (8 * i);
				pos += 4;
				return value;
			}
			std::uint64_t Get64()
			{
				if (!ok || Left() < 8)
				{
					ok = false;
					return 0;
				}
				std::uint64_t value = 0;
				for (unsigned i = 0; i < 8; ++i) value |= static_cast<std::uint64_t>(data[pos + i]) << (8 * i);
				pos += 8;
				return value;
			}
			std::string_view GetText(std::size_t length)
			{
				if (!ok || Left() < length)
				{
					ok = false;
					return {};
				}
				const std::string_view text(reinterpret_cast<const char*>(data.data() + pos), length);
				pos += length;
				return text;
			}
		};

		[[nodiscard]] std::filesystem::path PathFromUtf8(std::string_view text)
		{
			return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
		}

		[[nodiscard]] std::string Utf8Of(const std::filesystem::path& path)
		{
			const std::u8string text = path.generic_u8string();
			return std::string(reinterpret_cast<const char*>(text.data()), text.size());
		}

		[[nodiscard]] std::string_view ParentOf(std::string_view path) noexcept
		{
			const std::size_t slash = path.rfind('/');
			return slash == std::string_view::npos ? std::string_view{} : path.substr(0, slash);
		}
	} // namespace

	std::uint32_t Crc32(std::span<const unsigned char> bytes) noexcept
	{
		std::uint32_t crc = 0xFFFFFFFFU;
		for (const unsigned char byte : bytes) crc = kCrcTable[(crc ^ byte) & 0xFFU] ^ (crc >> 8);
		return crc ^ 0xFFFFFFFFU;
	}

	bool IsValidPackPath(std::string_view text) noexcept
	{
		if (text.empty() || text.size() > kPackMaxPathBytes) return false;
		std::size_t partStart = 0;
		for (std::size_t i = 0; i <= text.size(); ++i)
		{
			if (i < text.size())
			{
				const unsigned char c = static_cast<unsigned char>(text[i]);
				if (c < 0x20 || c == 0x7F || c == '\\' || c == ':') return false;
				if (c != '/') continue;
			}
			const std::string_view part = text.substr(partStart, i - partStart);
			if (part.empty() || part == "." || part == "..") return false;
			partStart = i + 1;
		}
		return true;
	}

	std::optional<std::string> PackPathOf(const std::filesystem::path& file, const std::filesystem::path& root)
	{
		const std::filesystem::path relative = file.lexically_normal().lexically_relative(root.lexically_normal());
		std::string text = Utf8Of(relative);
		if (!IsValidPackPath(text)) return std::nullopt; // empty, ".", or outside root ("..")
		return text;
	}

	// ---- PackWriter ----

	bool PackWriter::Add(std::string_view path, std::span<const unsigned char> bytes, std::string& error)
	{
		if (!IsValidPackPath(path))
		{
			error = "\"" + std::string(path) + "\" is not a path a pack can hold";
			return false;
		}
		if (files.find(path) != files.end())
		{
			error = "\"" + std::string(path) + "\" is already in the pack";
			return false;
		}
		if (files.size() >= kPackMaxEntries)
		{
			error = "too many files for one pack";
			return false;
		}
		files.emplace(std::string(path), ByteBuffer(bytes.begin(), bytes.end()));
		return true;
	}

	ByteBuffer PackWriter::Build() const
	{
		std::uint64_t dataBytes = 0;
		for (const auto& [path, bytes] : files) dataBytes += bytes.size();

		ByteBuffer index;
		ByteWriter indexOut{index};
		indexOut.Put32(static_cast<std::uint32_t>(files.size()));
		std::uint64_t offset = kPackHeaderBytes;
		for (const auto& [path, bytes] : files)
		{
			indexOut.Put32(static_cast<std::uint32_t>(path.size()));
			indexOut.PutBytes({reinterpret_cast<const unsigned char*>(path.data()), path.size()});
			indexOut.Put64(offset);
			indexOut.Put64(bytes.size());
			indexOut.Put32(Crc32(bytes));
			indexOut.Put32(0); // compression: none
			indexOut.Put32(0); // reserved
			offset += bytes.size();
		}

		ByteBuffer pack;
		pack.reserve(kPackHeaderBytes + dataBytes + index.size());
		ByteWriter out{pack};
		out.PutBytes(kMagic);
		out.Put32(kPackVersion);
		out.Put32(static_cast<std::uint32_t>(kPackHeaderBytes));
		out.Put32(0); // flags
		out.Put32(0); // key id
		out.Put64(offset);                    // index offset: where the files stop
		out.Put64(index.size());              // index size
		out.Put32(Crc32(index));
		out.Put32(0); // reserved
		for (const auto& [path, bytes] : files) out.PutBytes(bytes);
		out.PutBytes(index);
		return pack;
	}

	bool PackWriter::WriteFile(const std::filesystem::path& file, std::string& error) const
	{
		const ByteBuffer bytes = Build();
		if (!WriteFileAtomic(file, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size())))
		{
			error = "can't write the pack file";
			return false;
		}
		return true;
	}

	bool AddFolderToPack(PackWriter& writer, const std::filesystem::path& folder, std::string& error,
	                     const std::function<bool(std::string_view)>& include)
	{
		const LooseFolderSource disk;
		std::error_code code;
		std::filesystem::recursive_directory_iterator it(folder, code);
		if (code)
		{
			error = Utf8Of(folder) + ": can't read the folder (" + code.message() + ")";
			return false;
		}
		for (const std::filesystem::recursive_directory_iterator end; it != end; it.increment(code))
		{
			if (code) break;
			std::error_code statusError;
			if (!it->is_regular_file(statusError))
			{
				if (statusError)
				{
					error = Utf8Of(it->path()) + ": can't tell what this is (" + statusError.message() + ")";
					return false;
				}
				continue;
			}
			const std::string relative = Utf8Of(it->path().lexically_relative(folder));
			if (include && !include(relative)) continue; // a file left out is never checked
			if (!IsValidPackPath(relative))
			{
				error = Utf8Of(it->path()) + ": its name can't go in a pack (no colons, backslashes or control characters)";
				return false;
			}
			BytesResult read = disk.ReadBytes(it->path(), kNoByteLimit);
			if (!read.bytes)
			{
				error = Utf8Of(it->path()) + ": " + read.error;
				return false;
			}
			std::string addError;
			if (!writer.Add(relative, *read.bytes, addError))
			{
				error = Utf8Of(it->path()) + ": " + addError;
				return false;
			}
		}
		if (code)
		{
			error = Utf8Of(folder) + ": can't read the folder (" + code.message() + ")";
			return false;
		}
		return true;
	}

	// ---- AssetPack ----

	std::unique_ptr<AssetPack> AssetPack::OpenMemory(ByteBuffer bytes, std::string& error)
	{
		std::unique_ptr<AssetPack> pack(new AssetPack());
		pack->memory = std::move(bytes);
		pack->totalSize = pack->memory.size();
		if (!pack->Load(error)) return nullptr;
		return pack;
	}

	std::unique_ptr<AssetPack> AssetPack::OpenFile(const std::filesystem::path& file, std::string& error)
	{
		std::error_code code;
		const std::uintmax_t size = std::filesystem::file_size(file, code);
		if (code)
		{
			error = "can't read the pack file (" + code.message() + ")";
			return nullptr;
		}
		std::unique_ptr<AssetPack> pack(new AssetPack());
		pack->stream.open(file, std::ios::binary);
		if (!pack->stream)
		{
			error = "can't open the pack file";
			return nullptr;
		}
		pack->totalSize = size;
		if (!pack->Load(error)) return nullptr;
		return pack;
	}

	bool AssetPack::ReadRange(std::uint64_t offset, std::uint64_t size, ByteBuffer& out) const
	{
		if (size > totalSize || offset > totalSize - size) return false;
		if (size > std::numeric_limits<std::size_t>::max() ||
		    size > static_cast<std::uint64_t>(std::numeric_limits<std::streamsize>::max()))
			return false;
		out.resize(static_cast<std::size_t>(size));
		if (size == 0) return true;
		if (!memory.empty())
		{
			std::memcpy(out.data(), memory.data() + offset, out.size());
			return true;
		}
		stream.clear();
		stream.seekg(static_cast<std::streamoff>(offset));
		return static_cast<bool>(stream.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size())));
	}

	bool AssetPack::Load(std::string& error)
	{
		ByteBuffer header;
		if (totalSize < kPackHeaderBytes || !ReadRange(0, kPackHeaderBytes, header))
		{
			error = "not a pack: too short";
			return false;
		}
		ByteReader in{header};
		if (!std::equal(kMagic.begin(), kMagic.end(), header.begin()))
		{
			error = "not a pack: wrong signature";
			return false;
		}
		in.pos = kMagic.size();
		const std::uint32_t version = in.Get32();
		const std::uint32_t headerSize = in.Get32();
		const std::uint32_t flags = in.Get32();
		const std::uint32_t keyId = in.Get32();
		const std::uint64_t indexOffset = in.Get64();
		const std::uint64_t indexSize = in.Get64();
		const std::uint32_t indexCrc = in.Get32();
		const std::uint32_t reserved = in.Get32();
		if (version != kPackVersion)
		{
			error = "unsupported pack version " + std::to_string(version) + " (this engine reads version " +
			        std::to_string(kPackVersion) + ")";
			return false;
		}
		if (headerSize != kPackHeaderBytes || reserved != 0)
		{
			error = "bad pack header";
			return false;
		}
		if (flags != 0 || keyId != 0)
		{
			error = "this pack uses features this engine doesn't support (encryption)";
			return false;
		}
		// The index is the last thing in the file and starts after the header.
		if (indexOffset < kPackHeaderBytes || indexSize < 4 || indexSize > totalSize ||
		    indexOffset != totalSize - indexSize)
		{
			error = "bad pack: the index is not where the header says (truncated?)";
			return false;
		}
		ByteBuffer index;
		if (!ReadRange(indexOffset, indexSize, index))
		{
			error = "can't read the pack's index";
			return false;
		}
		if (Crc32(index) != indexCrc)
		{
			error = "bad pack: the index is damaged";
			return false;
		}
		dataEnd = indexOffset;
		return ParseIndex(index, error);
	}

	bool AssetPack::ParseIndex(const ByteBuffer& index, std::string& error)
	{
		ByteReader in{index};
		const std::uint32_t count = in.Get32();
		if (count > kPackMaxEntries || static_cast<std::uint64_t>(count) * kMinEntryBytes > index.size() - 4)
		{
			error = "bad pack: the file count doesn't fit the index";
			return false;
		}
		entries.clear();
		entries.reserve(count);
		for (std::uint32_t i = 0; i < count; ++i)
		{
			const std::uint32_t pathLength = in.Get32();
			if (pathLength == 0 || pathLength > kPackMaxPathBytes)
			{
				error = "bad pack: a path has a bad length";
				return false;
			}
			Entry entry;
			entry.path = std::string(in.GetText(pathLength));
			entry.offset = in.Get64();
			entry.size = in.Get64();
			entry.crc = in.Get32();
			const std::uint32_t compression = in.Get32();
			const std::uint32_t entryReserved = in.Get32();
			if (!in.ok)
			{
				error = "bad pack: the index ends in the middle of a file's entry";
				return false;
			}
			if (!IsValidPackPath(entry.path))
			{
				error = "bad pack: a file has an invalid path";
				return false;
			}
			if (!entries.empty() && !(entries.back().path < entry.path))
			{
				error = "bad pack: the paths are not in order or one is repeated (\"" + entry.path + "\")";
				return false;
			}
			if (compression != 0 || entryReserved != 0)
			{
				error = "bad pack: \"" + entry.path + "\" uses a feature this engine doesn't support";
				return false;
			}
			if (entry.offset < kPackHeaderBytes || entry.size > dataEnd || entry.offset > dataEnd - entry.size)
			{
				error = "bad pack: \"" + entry.path + "\" is outside the file area";
				return false;
			}
			entries.push_back(std::move(entry));
		}
		if (in.Left() != 0)
		{
			error = "bad pack: extra bytes after the index";
			return false;
		}
		return true;
	}

	const AssetPack::Entry* AssetPack::Find(std::string_view path) const noexcept
	{
		const auto found = std::lower_bound(entries.begin(), entries.end(), path,
		                                    [](const Entry& entry, std::string_view key) { return entry.path < key; });
		return found != entries.end() && found->path == path ? &*found : nullptr;
	}

	BytesResult AssetPack::Read(std::string_view path, std::uintmax_t maxBytes) const
	{
		const Entry* entry = Find(path);
		if (entry == nullptr) return {.bytes = std::nullopt, .error = "not in the pack"};
		if (entry->size > maxBytes) return {.bytes = std::nullopt, .error = "the file is too big"};
		ByteBuffer bytes;
		if (!ReadRange(entry->offset, entry->size, bytes))
			return {.bytes = std::nullopt, .error = "can't read the file from the pack"};
		if (Crc32(bytes) != entry->crc)
			return {.bytes = std::nullopt, .error = "the file in the pack is damaged (checksum mismatch)"};
		return {.bytes = std::move(bytes), .error = {}};
	}

	// ---- PackSource ----

	PackSource::PackSource(std::unique_ptr<AssetPack> packToServe, std::filesystem::path rootFolder)
	    : pack(std::move(packToServe)), root(std::move(rootFolder))
	{
	}

	BytesResult PackSource::ReadBytes(const std::filesystem::path& file, std::uintmax_t maxBytes) const
	{
		const std::optional<std::string> path = PackPathOf(file, root);
		if (!path) return {.bytes = std::nullopt, .error = "not in the pack"};
		return pack->Read(*path, maxBytes);
	}

	bool PackSource::Exists(const std::filesystem::path& file) const
	{
		const std::optional<std::string> path = PackPathOf(file, root);
		return path && pack->Find(*path) != nullptr;
	}

	std::optional<std::vector<std::filesystem::path>> PackSource::ListFiles(const std::filesystem::path& folder,
	                                                                        std::string& error) const
	{
		std::string prefix; // the folder as a pack path; empty for the root itself
		// "game/assets/" and "game/assets" are the same folder: compare by how one is relative to the other.
		if (folder.lexically_normal().lexically_relative(root.lexically_normal()) != ".")
		{
			const std::optional<std::string> relative = PackPathOf(folder, root);
			if (!relative)
			{
				error = "not in the pack";
				return std::nullopt;
			}
			prefix = *relative;
		}

		std::vector<std::filesystem::path> files;
		bool folderExists = prefix.empty();
		for (const AssetPack::Entry& entry : pack->Entries())
		{
			if (ParentOf(entry.path) == prefix) files.push_back(root / PathFromUtf8(entry.path));
			if (!prefix.empty() && entry.path.size() > prefix.size() && entry.path.starts_with(prefix) &&
			    entry.path[prefix.size()] == '/')
				folderExists = true;
		}
		if (!folderExists)
		{
			error = "no such folder in the pack";
			return std::nullopt;
		}
		std::sort(files.begin(), files.end());
		return files;
	}

	std::optional<std::int64_t> PackSource::Stamp(const std::filesystem::path& file) const
	{
		const std::optional<std::string> path = PackPathOf(file, root);
		if (!path) return std::nullopt;
		const AssetPack::Entry* entry = pack->Find(*path);
		if (entry == nullptr) return std::nullopt;
		return static_cast<std::int64_t>(entry->crc);
	}
} // namespace engine::core

namespace engine::core
{
	namespace
	{
		std::unique_ptr<PackSource> usedPack; // alive for the rest of the run
	} // namespace

	bool UseAssetPack(const std::filesystem::path& pakFile, const std::filesystem::path& root, std::string& error)
	{
		std::unique_ptr<AssetPack> pack = AssetPack::OpenFile(pakFile, error);
		if (!pack) return false;
		auto source = std::make_unique<PackSource>(std::move(pack), root);
		SetAssetSource(source.get());
		usedPack = std::move(source); // the old pack is closed only now that nothing points at it
		return true;
	}

	void ReleaseAssetPack() noexcept
	{
		if (!usedPack) return;
		if (&Assets() == usedPack.get()) SetAssetSource(nullptr);
		usedPack.reset();
	}
} // namespace engine::core
