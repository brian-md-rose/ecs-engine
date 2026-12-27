#include "core/assetpack.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <limits>
#include <random>
#include <string_view>
#include <system_error>
#include <utility>

#include <monocypher.h>

#include "core/files.hpp"

namespace engine::core
{
	namespace
	{
		constexpr std::array<unsigned char, 8> kMagic{{'E', 'C', 'S', 'P', 'A', 'K', 0x1A, '\n'}};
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
				// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
				const std::string_view text(reinterpret_cast<const char*>(data.data() + pos), length);
				pos += length;
				return text;
			}
		};

		[[nodiscard]] std::filesystem::path PathFromUtf8(std::string_view text)
		{
			// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
			return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
		}

		[[nodiscard]] std::string Utf8Of(const std::filesystem::path& path)
		{
			const std::u8string text = path.generic_u8string();
			// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
			return std::string(reinterpret_cast<const char*>(text.data()), text.size());
		}

		[[nodiscard]] std::string_view ParentOf(std::string_view path) noexcept
		{
			const std::size_t slash = path.rfind('/');
			return slash == std::string_view::npos ? std::string_view{} : path.substr(0, slash);
		}

		using Key32 = std::array<unsigned char, 32>;
		using Nonce24 = std::array<unsigned char, 24>;

		// The two keys a pack key makes: one to seal with, one to make nonces from. Different keys for different jobs.
		struct SubKeys
		{
			Key32 seal{};
			Key32 nonce{};
			~SubKeys()
			{
				crypto_wipe(seal.data(), seal.size());
				crypto_wipe(nonce.data(), nonce.size());
			}
			SubKeys() = default;
			SubKeys(const SubKeys&) = delete;
			SubKeys& operator=(const SubKeys&) = delete;
		};

		void Derive(const PackKey& key, SubKeys& out)
		{
			const auto derive = [&key](std::string_view context, Key32& result)
			{
				crypto_blake2b_keyed(result.data(), result.size(), key.bytes.data(), key.bytes.size(),
				                     // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
				                     reinterpret_cast<const std::uint8_t*>(context.data()), context.size());
			};
			derive("ecs-engine asset pack v1: sealing key", out.seal);
			derive("ecs-engine asset pack v1: nonce key", out.nonce);
		}

		void PutLe64(std::string& out, std::uint64_t value)
		{
			for (unsigned shift = 0; shift < 64; shift += 8) out.push_back(static_cast<char>((value >> shift) & 0xFFU));
		}

		// The nonce for sealing `plain`: a keyed hash of what it is for and what it is, so the same thing always gets the
		// same nonce (a same-named file with other contents gets another one). No random numbers are needed.
		Nonce24 MakeNonce(const Key32& nonceKey, std::string_view domain, std::string_view path,
		                  std::span<const unsigned char> plain)
		{
			std::string head(domain);
			PutLe64(head, path.size());
			crypto_blake2b_ctx ctx;
			crypto_blake2b_keyed_init(&ctx, 24, nonceKey.data(), nonceKey.size());
			// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
			crypto_blake2b_update(&ctx, reinterpret_cast<const std::uint8_t*>(head.data()), head.size());
			// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
			crypto_blake2b_update(&ctx, reinterpret_cast<const std::uint8_t*>(path.data()), path.size());
			if (!plain.empty()) crypto_blake2b_update(&ctx, plain.data(), plain.size());
			Nonce24 nonce{};
			crypto_blake2b_final(&ctx, nonce.data());
			return nonce;
		}

		// nonce, tag, encrypted bytes.
		void Seal(ByteWriter& out, const Key32& key, const Nonce24& nonce, std::span<const unsigned char> associated,
		          std::span<const unsigned char> plain)
		{
			std::array<unsigned char, 16> tag{};
			ByteBuffer cipher(plain.size());
			crypto_aead_lock(cipher.data(), tag.data(), key.data(), nonce.data(), associated.data(), associated.size(),
			                 plain.data(), plain.size());
			out.PutBytes(nonce);
			out.PutBytes(tag);
			out.PutBytes(cipher);
		}

		// The plain bytes of a sealed piece (nonce, tag, encrypted bytes), or false if it was changed or isn't ours.
		bool Unseal(const Key32& key, std::span<const unsigned char> associated, std::span<const unsigned char> sealed,
		            ByteBuffer& plain)
		{
			if (sealed.size() < detail::kPackSealOverhead) return false;
			const unsigned char* nonce = sealed.data();
			const unsigned char* tag = sealed.data() + 24;
			const unsigned char* cipher = sealed.data() + detail::kPackSealOverhead;
			const std::size_t size = sealed.size() - detail::kPackSealOverhead;
			plain.resize(size);
			return crypto_aead_unlock(plain.data(), tag, key.data(), nonce, associated.data(), associated.size(), cipher,
			                          size) == 0;
		}

		// What a file's tag covers besides its bytes: its path and its size.
		ByteBuffer FileAssociatedData(std::string_view path, std::uint64_t size)
		{
			std::string text(path);
			PutLe64(text, size);
			return ByteBuffer(text.begin(), text.end());
		}
	} // namespace

	std::uint32_t detail::Crc32(std::span<const unsigned char> bytes) noexcept
	{
		std::uint32_t crc = 0xFFFFFFFFU;
		for (const unsigned char byte : bytes) crc = kCrcTable[(crc ^ byte) & 0xFFU] ^ (crc >> 8);
		return crc ^ 0xFFFFFFFFU;
	}

	bool detail::IsValidPackPath(std::string_view text) noexcept
	{
		if (text.empty() || text.size() > detail::kPackMaxPathBytes) return false;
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

	std::optional<PackKey> ParsePackKey(std::string_view hex, std::uint32_t id)
	{
		while (!hex.empty() && (hex.front() == ' ' || hex.front() == '\t' || hex.front() == '\r' || hex.front() == '\n'))
			hex.remove_prefix(1);
		while (!hex.empty() && (hex.back() == ' ' || hex.back() == '\t' || hex.back() == '\r' || hex.back() == '\n'))
			hex.remove_suffix(1);
		PackKey key;
		if (id == 0 || hex.size() != key.bytes.size() * 2) return std::nullopt;
		const auto digit = [](char c) -> int
		{
			if (c >= '0' && c <= '9') return c - '0';
			if (c >= 'a' && c <= 'f') return c - 'a' + 10;
			if (c >= 'A' && c <= 'F') return c - 'A' + 10;
			return -1;
		};
		for (std::size_t i = 0; i < key.bytes.size(); ++i)
		{
			const int high = digit(hex[2 * i]);
			const int low = digit(hex[2 * i + 1]);
			if (high < 0 || low < 0) return std::nullopt;
			key.bytes[i] = static_cast<unsigned char>(high * 16 + low);
		}
		key.id = id;
		return key;
	}

	bool WritePackKeyFile(const std::filesystem::path& file, std::string& error)
	{
		std::error_code code;
		if (std::filesystem::exists(file, code))
		{
			error = file.string() + " already exists; not overwriting a key";
			return false;
		}
		std::random_device random;
		std::string hex;
		for (int i = 0; i < 32; ++i)
		{
			static constexpr std::string_view digits = "0123456789abcdef";
			const unsigned byte = random() & 0xFFU;
			hex += digits[byte >> 4];
			hex += digits[byte & 0xFU];
		}
		{
			const std::ofstream create(file, std::ios::binary); // made empty first so it can be limited to the owner before the key goes in
		}
		std::filesystem::permissions(file, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
		                             std::filesystem::perm_options::replace, code);
		std::ofstream out(file, std::ios::binary | std::ios::trunc);
		out << hex << '\n';
		out.flush();
		if (!out)
		{
			out.close();
			std::filesystem::remove(file, code); // no empty or cut-off key left to be mistaken for one
			error = "can't write " + file.string();
			return false;
		}
		return true;
	}

	std::optional<PackKey> ReadPackKeyFile(const std::filesystem::path& file, std::uint32_t id, std::string& error)
	{
		if (id == 0)
		{
			error = "the key id must be 1 or more";
			return std::nullopt;
		}
		std::ifstream in(file, std::ios::binary);
		if (!in)
		{
			error = "can't read the key file " + file.string();
			return std::nullopt;
		}
		std::string text(130, '\0'); // a key is 64 digits; read a little more to notice a longer file
		in.read(text.data(), static_cast<std::streamsize>(text.size()));
		text.resize(static_cast<std::size_t>(in.gcount()));
		std::optional<PackKey> key = ParsePackKey(text, id);
		if (!key) error = file.string() + " isn't a key (it must hold 64 hexadecimal digits)";
		return key;
	}

	std::optional<std::string> detail::PackPathOf(const std::filesystem::path& file, const std::filesystem::path& root)
	{
		const std::filesystem::path relative = file.lexically_normal().lexically_relative(root.lexically_normal());
		std::string text = Utf8Of(relative);
		if (!detail::IsValidPackPath(text)) return std::nullopt; // empty, ".", or outside root ("..")
		return text;
	}

	// ---- PackWriter ----

	bool PackWriter::SetKey(const PackKey& newKey)
	{
		if (newKey.id == 0) return false;
		key = newKey;
		return true;
	}

	bool PackWriter::Add(std::string_view path, std::span<const unsigned char> bytes, std::string& error)
	{
		if (!detail::IsValidPackPath(path))
		{
			error = "\"" + std::string(path) + "\" is not a path a pack can hold";
			return false;
		}
		if (files.find(path) != files.end())
		{
			error = "\"" + std::string(path) + "\" is already in the pack";
			return false;
		}
		if (files.size() >= detail::kPackMaxEntries)
		{
			error = "too many files for one pack";
			return false;
		}
		files.emplace(std::string(path), ByteBuffer(bytes.begin(), bytes.end()));
		return true;
	}

	ByteBuffer PackWriter::Build() const
	{
		SubKeys subKeys;
		if (key) Derive(*key, subKeys);

		// The files (sealed when there is a key) and the index describing them.
		ByteBuffer data;
		ByteBuffer index;
		ByteWriter dataOut{data};
		ByteWriter indexOut{index};
		indexOut.Put32(static_cast<std::uint32_t>(files.size()));
		for (const auto& [path, bytes] : files)
		{
			const std::uint64_t offset = detail::kPackHeaderBytes + data.size();
			if (key)
			{
				const ByteBuffer associated = FileAssociatedData(path, bytes.size());
				Seal(dataOut, subKeys.seal, MakeNonce(subKeys.nonce, "file", path, bytes), associated, bytes);
			}
			else
			{
				dataOut.PutBytes(bytes);
			}
			indexOut.Put32(static_cast<std::uint32_t>(path.size()));
			// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
			indexOut.PutBytes({reinterpret_cast<const unsigned char*>(path.data()), path.size()});
			indexOut.Put64(offset);
			indexOut.Put64(bytes.size());
			indexOut.Put32(detail::Crc32(bytes));
			indexOut.Put32(0); // compression: none
			indexOut.Put32(0); // reserved
		}

		const std::uint64_t indexOffset = detail::kPackHeaderBytes + data.size();
		const std::uint64_t indexSize = index.size() + (key ? detail::kPackSealOverhead : 0);

		// The header, with the index checksum left as zero until the index is stored.
		const auto header = [&](std::uint32_t indexCrc)
		{
			ByteBuffer bytes;
			ByteWriter out{bytes};
			out.PutBytes(kMagic);
			out.Put32(kPackVersion);
			out.Put32(static_cast<std::uint32_t>(detail::kPackHeaderBytes));
			out.Put32(key ? detail::kPackFlagEncrypted : 0);
			out.Put32(key ? key->id : 0);
			out.Put64(indexOffset);
			out.Put64(indexSize);
			out.Put32(indexCrc);
			out.Put32(0); // reserved
			return bytes;
		};

		ByteBuffer storedIndex;
		if (key)
		{
			// The header, as it will be written but for the index checksum, is what the index's tag covers.
			const ByteBuffer associated = header(0);
			ByteWriter storedOut{storedIndex};
			Seal(storedOut, subKeys.seal, MakeNonce(subKeys.nonce, "index", {}, index), associated, index);
		}
		else
		{
			storedIndex = std::move(index);
		}

		ByteBuffer pack = header(detail::Crc32(storedIndex));
		pack.reserve(detail::kPackHeaderBytes + data.size() + storedIndex.size());
		pack.insert(pack.end(), data.begin(), data.end());
		pack.insert(pack.end(), storedIndex.begin(), storedIndex.end());
		return pack;
	}

	bool PackWriter::WriteFile(const std::filesystem::path& file, std::string& error) const
	{
		const ByteBuffer bytes = Build();
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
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
			if (!detail::IsValidPackPath(relative))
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

	std::unique_ptr<AssetPack> AssetPack::OpenMemory(ByteBuffer bytes, std::string& error, const PackKey* key)
	{
		std::unique_ptr<AssetPack> pack(new AssetPack());
		pack->memory = std::move(bytes);
		pack->totalSize = pack->memory.size();
		if (!pack->Load(error, key)) return nullptr;
		return pack;
	}

	AssetPack::~AssetPack()
	{
		if (sealKey) crypto_wipe(sealKey->data(), sealKey->size());
	}

	std::unique_ptr<AssetPack> AssetPack::OpenFile(const std::filesystem::path& file, std::string& error,
	                                               const PackKey* key)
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
		if (!pack->Load(error, key)) return nullptr;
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
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
		return static_cast<bool>(stream.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size())));
	}

	bool AssetPack::Load(std::string& error, const PackKey* key)
	{
		ByteBuffer header;
		if (totalSize < detail::kPackHeaderBytes || !ReadRange(0, detail::kPackHeaderBytes, header))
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
		if (headerSize != detail::kPackHeaderBytes || reserved != 0)
		{
			error = "bad pack header";
			return false;
		}
		const bool encrypted = flags == detail::kPackFlagEncrypted;
		if (flags != 0 && !encrypted)
		{
			error = "this pack uses features this engine doesn't support";
			return false;
		}
		if (!encrypted && keyId != 0)
		{
			error = "bad pack header";
			return false;
		}
		// The game's key decides what it will open: with a key only a pack sealed with it (so nobody can swap in a plain
		// pack of their own), without one only a plain pack.
		if (encrypted && key == nullptr)
		{
			error = "this pack is encrypted and the game has no key for it";
			return false;
		}
		if (!encrypted && key != nullptr)
		{
			error = "this pack is not encrypted, but the game only accepts a pack encrypted with its key";
			return false;
		}
		if (encrypted && keyId != key->id)
		{
			error = "this pack was made with another key (key " + std::to_string(keyId) + ", the game has key " +
			        std::to_string(key->id) + ")";
			return false;
		}
		overhead = encrypted ? detail::kPackSealOverhead : 0;
		// The index is the last thing in the file and starts after the header.
		if (indexOffset < detail::kPackHeaderBytes || indexSize < 4 + overhead || indexSize > totalSize ||
		    indexOffset != totalSize - indexSize)
		{
			error = "bad pack: the index is not where the header says (truncated?)";
			return false;
		}
		ByteBuffer stored;
		if (!ReadRange(indexOffset, indexSize, stored))
		{
			error = "can't read the pack's index";
			return false;
		}
		if (detail::Crc32(stored) != indexCrc)
		{
			error = "bad pack: the index is damaged";
			return false;
		}
		dataEnd = indexOffset;
		if (!encrypted) return ParseIndex(stored, error);

		SubKeys subKeys;
		Derive(*key, subKeys);
		sealKey = subKeys.seal;
		// The index's tag covers the header as stored, with the index checksum as zero.
		ByteBuffer associated = header;
		// The header is kPackHeaderBytes long (checked above); the bound only keeps GCC 15 from warning (-Warray-bounds).
		for (std::size_t i = 40; i < 44 && i < associated.size(); ++i) associated[i] = 0;
		ByteBuffer index;
		if (!Unseal(subKeys.seal, associated, stored, index))
		{
			error = "bad pack: the index has been changed, or the key is not the one it was made with";
			return false;
		}
		return ParseIndex(index, error);
	}

	bool AssetPack::ParseIndex(const ByteBuffer& index, std::string& error)
	{
		ByteReader in{index};
		const std::uint32_t count = in.Get32();
		if (count > detail::kPackMaxEntries || static_cast<std::uint64_t>(count) * kMinEntryBytes > index.size() - 4)
		{
			error = "bad pack: the file count doesn't fit the index";
			return false;
		}
		entries.clear();
		entries.reserve(count);
		for (std::uint32_t i = 0; i < count; ++i)
		{
			const std::uint32_t pathLength = in.Get32();
			if (pathLength == 0 || pathLength > detail::kPackMaxPathBytes)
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
			if (!detail::IsValidPackPath(entry.path))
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
			if (entry.offset < detail::kPackHeaderBytes || entry.size > dataEnd || overhead > dataEnd - entry.size ||
			    entry.offset > dataEnd - (entry.size + overhead))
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
		ByteBuffer stored;
		if (!ReadRange(entry->offset, entry->size + overhead, stored))
			return {.bytes = std::nullopt, .error = "can't read the file from the pack"};

		ByteBuffer bytes;
		if (sealKey)
		{
			const ByteBuffer associated = FileAssociatedData(path, entry->size);
			if (!Unseal(*sealKey, associated, stored, bytes))
				return {.bytes = std::nullopt, .error = "the file in the pack has been changed or is damaged"};
		}
		else
		{
			bytes = std::move(stored);
		}
		if (detail::Crc32(bytes) != entry->crc)
			return {.bytes = std::nullopt, .error = "the file in the pack is damaged (checksum mismatch)"};
		return {.bytes = std::move(bytes), .error = {}};
	}

	// ---- PackSource ----

	PackSource::PackSource(std::unique_ptr<AssetPack> packToServe, std::filesystem::path rootFolder)
	    : pack(std::move(packToServe)), root(std::move(rootFolder))
	{
	}

	bool PackSource::Loose(const std::filesystem::path& file) const
	{
		if (!looseOutsideRoot) return false;
		const std::filesystem::path relative = file.lexically_normal().lexically_relative(root.lexically_normal());
		// An empty result means the two paths can't be related (one relative and one absolute, another drive): that is
		// not "outside root", so it stays pack-only and the file is simply not found.
		return !relative.empty() && *relative.begin() == "..";
	}

	BytesResult PackSource::ReadBytes(const std::filesystem::path& file, std::uintmax_t maxBytes) const
	{
		if (Loose(file)) return loose.ReadBytes(file, maxBytes);
		const std::optional<std::string> path = detail::PackPathOf(file, root);
		if (!path) return {.bytes = std::nullopt, .error = "not in the pack"};
		return pack->Read(*path, maxBytes);
	}

	bool PackSource::Exists(const std::filesystem::path& file) const
	{
		if (Loose(file)) return loose.Exists(file);
		const std::optional<std::string> path = detail::PackPathOf(file, root);
		return path && pack->Find(*path) != nullptr;
	}

	std::optional<std::vector<std::filesystem::path>> PackSource::ListFiles(const std::filesystem::path& folder,
	                                                                        std::string& error) const
	{
		if (Loose(folder)) return loose.ListFiles(folder, error);
		std::string prefix; // the folder as a pack path; empty for the root itself
		// "game/assets/" and "game/assets" are the same folder: compare by how one is relative to the other.
		if (folder.lexically_normal().lexically_relative(root.lexically_normal()) != ".")
		{
			const std::optional<std::string> relative = detail::PackPathOf(folder, root);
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
		if (Loose(file)) return loose.Stamp(file);
		const std::optional<std::string> path = detail::PackPathOf(file, root);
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
		// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
		std::unique_ptr<PackSource> usedPack; // alive for the rest of the run
	} // namespace

	bool UseAssetPack(const std::filesystem::path& pakFile, const std::filesystem::path& root, std::string& error,
	                  const PackKey* key, bool looseOutsideRoot)
	{
		std::unique_ptr<AssetPack> pack = AssetPack::OpenFile(pakFile, error, key);
		if (!pack) return false;
		auto source = std::make_unique<PackSource>(std::move(pack), root);
		source->SetLooseOutsideRoot(looseOutsideRoot);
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
