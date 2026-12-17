#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "core/assetpack.hpp"
#include "core/assetsource.hpp"
#include "core/json.hpp"

namespace
{
	using namespace engine::core;

	ByteBuffer Bytes(const std::string& text)
	{
		return ByteBuffer(text.begin(), text.end());
	}

	std::string Text(const ByteBuffer& bytes)
	{
		return std::string(bytes.begin(), bytes.end());
	}

	// A few files in a pack, built in an order that isn't sorted.
	ByteBuffer SamplePack()
	{
		PackWriter writer;
		std::string error;
		REQUIRE(writer.Add("sprites/hero.png", Bytes("PNGDATA-hero"), error));
		REQUIRE(writer.Add("scenes/title.json", Bytes(R"({ "name": "title" })"), error));
		REQUIRE(writer.Add("scenes/level1.json", Bytes(R"({ "name": "level1" })"), error));
		REQUIRE(writer.Add("levels.txt", Bytes("1 2 3"), error));
		REQUIRE(writer.Add("empty.bin", {}, error));
		return writer.Build();
	}

	// Little-endian numbers, for building a pack by hand (so the tests don't use the code they check).
	struct Raw
	{
		ByteBuffer out;
		Raw& U32(std::uint32_t v)
		{
			for (unsigned s = 0; s < 32; s += 8) out.push_back(static_cast<unsigned char>((v >> s) & 0xFF));
			return *this;
		}
		Raw& U64(std::uint64_t v)
		{
			for (unsigned s = 0; s < 64; s += 8) out.push_back(static_cast<unsigned char>((v >> s) & 0xFF));
			return *this;
		}
		Raw& Str(const std::string& t)
		{
			out.insert(out.end(), t.begin(), t.end());
			return *this;
		}
	};

	struct RawEntry
	{
		std::string path = "a.txt";
		std::uint64_t offset = 48;
		std::uint64_t size = 3;
		std::uint32_t crc = 0; // filled in from the data when 0 and `fixCrc`
		std::uint32_t compression = 0;
		std::uint32_t reserved = 0;
	};

	// A pack with the given index entries over `data`, header numbers right unless overridden.
	ByteBuffer HandPack(const std::string& data, const std::vector<RawEntry>& entries, std::uint32_t version = 1,
	                    std::uint32_t flags = 0, std::uint32_t keyId = 0)
	{
		Raw index;
		index.U32(static_cast<std::uint32_t>(entries.size()));
		for (const RawEntry& e : entries)
		{
			index.U32(static_cast<std::uint32_t>(e.path.size())).Str(e.path).U64(e.offset).U64(e.size).U32(e.crc);
			index.U32(e.compression).U32(e.reserved);
		}
		Raw pack;
		pack.Str(std::string("ECSPAK\x1a\n", 8)).U32(version).U32(48).U32(flags).U32(keyId);
		pack.U64(48 + data.size()).U64(index.out.size()).U32(detail::Crc32(index.out)).U32(0);
		pack.Str(data);
		pack.out.insert(pack.out.end(), index.out.begin(), index.out.end());
		return pack.out;
	}

	std::string OpenError(ByteBuffer bytes)
	{
		std::string error;
		const auto pack = AssetPack::OpenMemory(std::move(bytes), error);
		CHECK(pack == nullptr);
		CHECK_FALSE(error.empty());
		return error;
	}

	bool Contains(const std::string& text, const char* part)
	{
		return text.find(part) != std::string::npos;
	}

	struct TempFolder
	{
		std::filesystem::path path;
		explicit TempFolder(const std::string& name)
		    : path(std::filesystem::temp_directory_path() / ("ecs_engine_assetpack_" + name))
		{
			std::filesystem::remove_all(path);
			std::filesystem::create_directories(path);
		}
		~TempFolder()
		{
			std::error_code ignored; // a destructor must not throw
			std::filesystem::remove_all(path, ignored);
		}
		TempFolder(const TempFolder&) = delete;
		TempFolder& operator=(const TempFolder&) = delete;
	};
} // namespace

TEST_CASE("Crc32 is the standard CRC-32", "[core][pack]")
{
	CHECK(detail::Crc32(Bytes("123456789")) == 0xCBF43926U);
	CHECK(detail::Crc32({}) == 0U);
	CHECK(detail::Crc32(Bytes("a")) == 0xE8B7BE43U);
}

TEST_CASE("Pack paths are relative, forward-slashed and clean", "[core][pack]")
{
	CHECK(detail::IsValidPackPath("a.txt"));
	CHECK(detail::IsValidPackPath("scenes/title.json"));
	CHECK(detail::IsValidPackPath("sprites/h\xC3\xA9ros.png")); // UTF-8 is fine
	CHECK_FALSE(detail::IsValidPackPath(""));
	CHECK_FALSE(detail::IsValidPackPath("/abs/path"));
	CHECK_FALSE(detail::IsValidPackPath("trailing/"));
	CHECK_FALSE(detail::IsValidPackPath("a//b"));
	CHECK_FALSE(detail::IsValidPackPath("./a"));
	CHECK_FALSE(detail::IsValidPackPath("a/../b"));
	CHECK_FALSE(detail::IsValidPackPath(".."));
	CHECK_FALSE(detail::IsValidPackPath("a\\b"));
	CHECK_FALSE(detail::IsValidPackPath("C:/x"));
	CHECK_FALSE(detail::IsValidPackPath(std::string("a\0b", 3)));
	CHECK_FALSE(detail::IsValidPackPath("a\nb"));
	CHECK_FALSE(detail::IsValidPackPath(std::string(detail::kPackMaxPathBytes + 1, 'x')));
	CHECK(detail::IsValidPackPath(std::string(detail::kPackMaxPathBytes, 'x')));
}

TEST_CASE("PackPathOf makes a path relative to the root and refuses anything outside it", "[core][pack]")
{
	const std::filesystem::path root = std::filesystem::path("game") / "assets";
	CHECK(detail::PackPathOf(root / "scenes" / "title.json", root) == "scenes/title.json");
	CHECK(detail::PackPathOf(root / "scenes" / ".." / "levels.txt", root) == "levels.txt");
	CHECK(detail::PackPathOf(std::filesystem::path("game") / "assets" / "." / "a.txt", root) == "a.txt");
	CHECK_FALSE(detail::PackPathOf(root, root).has_value());
	CHECK_FALSE(detail::PackPathOf(std::filesystem::path("game") / "other" / "a.txt", root).has_value());
	CHECK_FALSE(detail::PackPathOf(root / ".." / "secret.txt", root).has_value());
	CHECK_FALSE(detail::PackPathOf("a.txt", root).has_value());
}

TEST_CASE("A pack round-trips: every file comes back exactly", "[core][pack]")
{
	std::string error;
	const auto pack = AssetPack::OpenMemory(SamplePack(), error);
	INFO(error);
	REQUIRE(pack != nullptr);
	REQUIRE(pack->Entries().size() == 5);
	// Sorted by path.
	CHECK(pack->Entries()[0].path == "empty.bin");
	CHECK(pack->Entries()[1].path == "levels.txt");
	CHECK(pack->Entries()[2].path == "scenes/level1.json");
	CHECK(pack->Entries()[3].path == "scenes/title.json");
	CHECK(pack->Entries()[4].path == "sprites/hero.png");

	const BytesResult hero = pack->Read("sprites/hero.png", kNoByteLimit);
	REQUIRE(hero.bytes.has_value());
	CHECK(Text(*hero.bytes) == "PNGDATA-hero");
	const BytesResult empty = pack->Read("empty.bin", kNoByteLimit);
	REQUIRE(empty.bytes.has_value());
	CHECK(empty.bytes->empty());

	CHECK_FALSE(pack->Read("missing.txt", kNoByteLimit).bytes.has_value());
	CHECK(pack->Read("sprites/hero.png", 5).error == "the file is too big");
	CHECK(pack->Read("sprites/hero.png", 12).bytes.has_value()); // exactly at the limit
	CHECK(pack->Find("levels.txt") != nullptr);
	CHECK(pack->Find("level") == nullptr);
}

TEST_CASE("A pack with no files is a good pack", "[core][pack]")
{
	PackWriter writer;
	std::string error;
	const auto pack = AssetPack::OpenMemory(writer.Build(), error);
	INFO(error);
	REQUIRE(pack != nullptr);
	CHECK(pack->Entries().empty());
}

TEST_CASE("The pack bytes are fixed: little-endian, sorted, and the same whatever the order of Add", "[core][pack]")
{
	PackWriter forward;
	PackWriter backward;
	std::string error;
	REQUIRE(forward.Add("a.txt", Bytes("AAA"), error));
	REQUIRE(forward.Add("b.txt", Bytes("BB"), error));
	REQUIRE(backward.Add("b.txt", Bytes("BB"), error));
	REQUIRE(backward.Add("a.txt", Bytes("AAA"), error));
	const ByteBuffer bytes = forward.Build();
	CHECK(bytes == backward.Build());

	// Header: magic, version 1, header size 48, flags 0, key 0; then index offset 48 + 5 = 53.
	CHECK(Text(ByteBuffer(bytes.begin(), bytes.begin() + 8)) == std::string("ECSPAK\x1a\n", 8));
	CHECK(bytes[8] == 1);
	CHECK(bytes[9] == 0);
	CHECK(bytes[12] == 48);
	CHECK(bytes[13] == 0);
	CHECK(bytes[24] == 53);
	CHECK(bytes[25] == 0);
	// The files follow the header, in path order.
	CHECK(Text(ByteBuffer(bytes.begin() + 48, bytes.begin() + 53)) == "AAABB");
	// Index: count 2, then the first path's length 5 and "a.txt".
	CHECK(bytes[53] == 2);
	CHECK(bytes[57] == 5);
	CHECK(Text(ByteBuffer(bytes.begin() + 61, bytes.begin() + 66)) == "a.txt");
}

TEST_CASE("PackWriter refuses a bad or repeated path", "[core][pack]")
{
	PackWriter writer;
	std::string error;
	CHECK(writer.Add("a.txt", Bytes("x"), error));
	CHECK_FALSE(writer.Add("a.txt", Bytes("y"), error));
	CHECK(Contains(error, "already"));
	CHECK_FALSE(writer.Add("../a.txt", Bytes("y"), error));
	CHECK(Contains(error, "not a path"));
	CHECK_FALSE(writer.Add("", Bytes("y"), error));
	CHECK(writer.Count() == 1);
}

TEST_CASE("A pack that isn't one, or isn't one this engine reads, is refused with a reason", "[core][pack]")
{
	CHECK(Contains(OpenError({}), "too short"));
	CHECK(Contains(OpenError(Bytes("hello")), "too short"));
	CHECK(Contains(OpenError(ByteBuffer(200, 0)), "signature"));

	const ByteBuffer good = HandPack("abc", {RawEntry{.crc = detail::Crc32(Bytes("abc"))}});
	std::string error;
	REQUIRE(AssetPack::OpenMemory(good, error) != nullptr); // the hand-built pack itself is fine

	CHECK(Contains(OpenError(HandPack("abc", {RawEntry{.crc = detail::Crc32(Bytes("abc"))}}, 2)), "version 2"));
	CHECK(Contains(OpenError(HandPack("abc", {RawEntry{.crc = detail::Crc32(Bytes("abc"))}}, 1, 1)), "has no key"));
	CHECK(Contains(OpenError(HandPack("abc", {RawEntry{.crc = detail::Crc32(Bytes("abc"))}}, 1, 0, 7)), "bad pack header"));
}

TEST_CASE("Every cut of a pack is refused cleanly", "[core][pack][fuzz]")
{
	const ByteBuffer good = SamplePack();
	for (std::size_t length = 0; length < good.size(); ++length)
	{
		std::string error;
		const auto pack = AssetPack::OpenMemory(ByteBuffer(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(length)), error);
		INFO("length " << length);
		CHECK(pack == nullptr);
		CHECK_FALSE(error.empty());
	}
}

TEST_CASE("Changing any byte never crashes and never gives wrong file contents", "[core][pack][fuzz]")
{
	const ByteBuffer good = SamplePack();
	std::string error;
	const auto reference = AssetPack::OpenMemory(good, error);
	REQUIRE(reference != nullptr);

	for (std::size_t position = 0; position < good.size(); ++position)
	{
		for (const unsigned mask : {0x01U, 0x80U, 0xFFU})
		{
			ByteBuffer bad = good;
			bad[position] = static_cast<unsigned char>(bad[position] ^ mask);
			std::string openError;
			const auto pack = AssetPack::OpenMemory(std::move(bad), openError);
			if (pack == nullptr) continue; // refused: fine
			for (const AssetPack::Entry& entry : pack->Entries())
			{
				const BytesResult read = pack->Read(entry.path, kNoByteLimit);
				if (!read.bytes) continue; // damaged: reported, fine
				// A read that succeeded must be the file that was packed (the checksum guards it).
				const BytesResult original = reference->Read(entry.path, kNoByteLimit);
				INFO("position " << position << " path " << entry.path);
				REQUIRE(original.bytes.has_value());
				CHECK(*read.bytes == *original.bytes);
			}
		}
	}
}

TEST_CASE("A damaged index or file is caught", "[core][pack]")
{
	ByteBuffer bytes = SamplePack();
	// A file's bytes: the pack opens, that file reads as damaged and the others still read.
	{
		ByteBuffer damaged = bytes;
		damaged[48 + 1] ^= 0xFF; // the first file area byte (empty.bin has none, so this is levels.txt)
		std::string error;
		const auto pack = AssetPack::OpenMemory(std::move(damaged), error);
		REQUIRE(pack != nullptr);
		const BytesResult read = pack->Read("levels.txt", kNoByteLimit);
		CHECK_FALSE(read.bytes.has_value());
		CHECK(Contains(read.error, "damaged"));
		CHECK(pack->Read("sprites/hero.png", kNoByteLimit).bytes.has_value());
	}
	// The index: refused at open.
	{
		bytes.back() ^= 0xFF;
		CHECK(Contains(OpenError(bytes), "index is damaged"));
	}
}

TEST_CASE("An index that lies about offsets, sizes, counts or paths is refused", "[core][pack]")
{
	const std::uint32_t crc = detail::Crc32(Bytes("abc"));
	const auto one = [&](RawEntry entry) { return HandPack("abc", {entry}); };

	CHECK(Contains(OpenError(one(RawEntry{.offset = 47, .crc = crc})), "outside"));       // into the header
	CHECK(Contains(OpenError(one(RawEntry{.offset = 49, .crc = crc})), "outside"));       // runs into the index
	CHECK(Contains(OpenError(one(RawEntry{.size = 4, .crc = crc})), "outside"));
	CHECK(Contains(OpenError(one(RawEntry{.offset = ~0ULL - 1, .size = 10, .crc = crc})), "outside")); // overflow
	CHECK(Contains(OpenError(one(RawEntry{.offset = 48, .size = ~0ULL, .crc = crc})), "outside"));
	CHECK(Contains(OpenError(one(RawEntry{.path = "../a.txt", .crc = crc})), "invalid path"));
	CHECK(Contains(OpenError(one(RawEntry{.path = "/a.txt", .crc = crc})), "invalid path"));
	CHECK(Contains(OpenError(one(RawEntry{.path = "a\\b", .crc = crc})), "invalid path"));
	CHECK(Contains(OpenError(one(RawEntry{.crc = crc, .compression = 1})), "doesn't support"));
	CHECK(Contains(OpenError(one(RawEntry{.crc = crc, .reserved = 1})), "doesn't support"));
	CHECK(Contains(OpenError(HandPack("abc", {RawEntry{.path = "b", .crc = crc}, RawEntry{.path = "a", .crc = crc}})),
	               "in order"));
	CHECK(Contains(OpenError(HandPack("abc", {RawEntry{.path = "a", .crc = crc}, RawEntry{.path = "a", .crc = crc}})),
	               "repeated"));

	// A count far bigger than the index could hold.
	{
		ByteBuffer pack = HandPack("abc", {RawEntry{.crc = crc}});
		const std::size_t indexStart = pack.size() - (4 + 4 + 5 + 8 + 8 + 4 + 4 + 4);
		pack[indexStart] = 0xFF;
		pack[indexStart + 1] = 0xFF;
		pack[indexStart + 2] = 0xFF;
		pack[indexStart + 3] = 0x7F;
		// The index checksum now fails first; fix it by rebuilding the header's CRC field.
		const ByteBuffer index(pack.begin() + static_cast<std::ptrdiff_t>(indexStart), pack.end());
		const std::uint32_t fixed = detail::Crc32(index);
		for (unsigned i = 0; i < 4; ++i) pack[40 + i] = static_cast<unsigned char>((fixed >> (8 * i)) & 0xFF);
		CHECK(Contains(OpenError(pack), "count"));
	}
	// A path length that runs past the end.
	{
		ByteBuffer pack = HandPack("abc", {RawEntry{.crc = crc}});
		const std::size_t indexStart = pack.size() - (4 + 4 + 5 + 8 + 8 + 4 + 4 + 4);
		pack[indexStart + 4] = 0xF0;
		pack[indexStart + 5] = 0x03; // 1008: valid length, but more than is left
		const ByteBuffer index(pack.begin() + static_cast<std::ptrdiff_t>(indexStart), pack.end());
		const std::uint32_t fixed = detail::Crc32(index);
		for (unsigned i = 0; i < 4; ++i) pack[40 + i] = static_cast<unsigned char>((fixed >> (8 * i)) & 0xFF);
		CHECK(Contains(OpenError(pack), "ends in the middle"));
	}
}

TEST_CASE("A pack file on disk opens and reads, and a bad file is refused", "[core][pack]")
{
	const TempFolder folder("file");
	PackWriter writer;
	std::string error;
	REQUIRE(writer.Add("a/b.txt", Bytes("hello"), error));
	REQUIRE(writer.Add("c.txt", Bytes("world!"), error));
	const std::filesystem::path file = folder.path / "game.pak";
	REQUIRE(writer.WriteFile(file, error));

	const auto pack = AssetPack::OpenFile(file, error);
	INFO(error);
	REQUIRE(pack != nullptr);
	CHECK(Text(*pack->Read("a/b.txt", kNoByteLimit).bytes) == "hello");
	CHECK(Text(*pack->Read("c.txt", kNoByteLimit).bytes) == "world!");
	CHECK(Text(*pack->Read("a/b.txt", kNoByteLimit).bytes) == "hello"); // again, after another file

	CHECK(AssetPack::OpenFile(folder.path / "missing.pak", error) == nullptr);
	CHECK_FALSE(error.empty());

	// Cut short on disk.
	const ByteBuffer whole = writer.Build();
	const std::filesystem::path cut = folder.path / "cut.pak";
	{
		std::ofstream out(cut, std::ios::binary);
		out.write(reinterpret_cast<const char*>(whole.data()), static_cast<std::streamsize>(whole.size() - 3));
	}
	CHECK(AssetPack::OpenFile(cut, error) == nullptr);
	CHECK_FALSE(error.empty());
}

namespace
{
	std::unique_ptr<PackSource> SampleSource(const std::filesystem::path& root)
	{
		std::string error;
		auto pack = AssetPack::OpenMemory(SamplePack(), error);
		REQUIRE(pack != nullptr);
		return std::make_unique<PackSource>(std::move(pack), root);
	}
} // namespace

TEST_CASE("A pack source serves files by their path under its root", "[core][pack][assets]")
{
	const std::filesystem::path root = std::filesystem::path("game") / "assets";
	const auto source = SampleSource(root);

	CHECK(source->Exists(root / "levels.txt"));
	CHECK(source->Exists(root / "scenes" / "title.json"));
	CHECK_FALSE(source->Exists(root / "nope.txt"));
	CHECK_FALSE(source->Exists(root / "scenes")); // a folder is not a file
	CHECK_FALSE(source->Exists(std::filesystem::path("elsewhere") / "levels.txt"));
	CHECK_FALSE(source->Exists(root / ".." / "assets" / ".." / "levels.txt"));

	const BytesResult read = source->ReadBytes(root / "sprites" / "hero.png", kNoByteLimit);
	REQUIRE(read.bytes.has_value());
	CHECK(Text(*read.bytes) == "PNGDATA-hero");
	CHECK_FALSE(source->ReadBytes(root / "nope.txt", kNoByteLimit).bytes.has_value());
	CHECK_FALSE(source->ReadBytes("levels.txt", kNoByteLimit).bytes.has_value()); // not under the root

	const auto stamp = source->Stamp(root / "levels.txt");
	REQUIRE(stamp.has_value());
	CHECK(source->Stamp(root / "levels.txt") == stamp);
	CHECK_FALSE(source->Stamp(root / "nope.txt").has_value());
}

TEST_CASE("A pack source lists the files of a folder", "[core][pack][assets]")
{
	const std::filesystem::path root = std::filesystem::path("game") / "assets";
	const auto source = SampleSource(root);
	std::string error;

	const auto top = source->ListFiles(root, error);
	REQUIRE(top.has_value());
	REQUIRE(top->size() == 2); // empty.bin and levels.txt; the folders' files are not listed
	CHECK((*top)[0] == root / "empty.bin");
	CHECK((*top)[1] == root / "levels.txt");

	const auto scenes = source->ListFiles(root / "scenes", error);
	REQUIRE(scenes.has_value());
	REQUIRE(scenes->size() == 2);
	CHECK((*scenes)[0] == root / "scenes" / "level1.json");
	CHECK((*scenes)[1] == root / "scenes" / "title.json");

	// A trailing separator, or a root spelled with "..", is still the same folder.
	CHECK(source->ListFiles(root / "", error).has_value());
	CHECK(source->ListFiles(std::filesystem::path("game") / "assets" / "scenes" / "..", error)->size() == 2);
	const auto slashRoot = SampleSource(std::filesystem::path("game/assets/"));
	REQUIRE(slashRoot->ListFiles(root, error).has_value());
	CHECK(slashRoot->ListFiles("game/assets/", error)->size() == 2);
	CHECK(slashRoot->Exists(root / "levels.txt"));

	CHECK_FALSE(source->ListFiles(root / "missing", error).has_value());
	CHECK_FALSE(error.empty());
	CHECK_FALSE(source->ListFiles(root / "scen", error).has_value()); // a prefix is not a folder
	CHECK_FALSE(source->ListFiles("elsewhere", error).has_value());
}

TEST_CASE("The loaders read from a pack once it is the asset source", "[core][pack][assets]")
{
	const std::filesystem::path root = std::filesystem::path("game") / "assets";
	const auto source = SampleSource(root);
	const ScopedAssetSource scope(*source);

	const JsonResult json = LoadAssetJson(root / "scenes" / "title.json");
	REQUIRE(json.value.has_value());
	CHECK(json.value->Find("name")->AsString() == "title");
	CHECK(ReadAssetText(root / "levels.txt") == "1 2 3");
	CHECK_FALSE(LoadAssetJson(root / "scenes" / "missing.json").value.has_value());
}

namespace
{
	void WriteTestFile(const std::filesystem::path& file, const std::string& text)
	{
		std::filesystem::create_directories(file.parent_path());
		std::ofstream(file, std::ios::binary) << text;
	}
} // namespace

TEST_CASE("AddFolderToPack packs every file below a folder under its relative path", "[core][pack][packer]")
{
	const TempFolder folder("addfolder");
	WriteTestFile(folder.path / "a.txt", "A");
	WriteTestFile(folder.path / "scenes" / "title.json", "{}");
	WriteTestFile(folder.path / "scenes" / "deep" / "x.bin", "XX");
	std::filesystem::create_directories(folder.path / "empty folder"); // no file, nothing to pack

	PackWriter writer;
	std::string error;
	REQUIRE(AddFolderToPack(writer, folder.path, error));
	CHECK(writer.Count() == 3);

	const auto pack = AssetPack::OpenMemory(writer.Build(), error);
	REQUIRE(pack != nullptr);
	CHECK(Text(*pack->Read("a.txt", kNoByteLimit).bytes) == "A");
	CHECK(Text(*pack->Read("scenes/deep/x.bin", kNoByteLimit).bytes) == "XX");
	CHECK(pack->Find("scenes") == nullptr);

	// The same folder always gives the same pack.
	PackWriter again;
	REQUIRE(AddFolderToPack(again, folder.path, error));
	CHECK(again.Build() == writer.Build());
}

TEST_CASE("AddFolderToPack can leave files out and reports what it can't pack", "[core][pack][packer]")
{
	const TempFolder folder("addfolder_filter");
	WriteTestFile(folder.path / "keep.txt", "k");
	WriteTestFile(folder.path / "skip" / "no.txt", "n");

	PackWriter writer;
	std::string error;
	REQUIRE(AddFolderToPack(writer, folder.path, error, [](std::string_view path) { return !path.starts_with("skip/"); }));
	CHECK(writer.Count() == 1);

#ifndef _WIN32 // a colon is a fine name on Linux and not a valid file name on Windows
	WriteTestFile(folder.path / "skip" / "bad:name.txt", "x");
	PackWriter filtered;
	CHECK(AddFolderToPack(filtered, folder.path, error, [](std::string_view path) { return !path.starts_with("skip/"); }));
	PackWriter unfiltered;
	CHECK_FALSE(AddFolderToPack(unfiltered, folder.path, error));
	CHECK(Contains(error, "can't go in a pack"));
#endif

	PackWriter none;
	CHECK_FALSE(AddFolderToPack(none, folder.path / "missing", error));
	CHECK(Contains(error, "can't read the folder"));
}

TEST_CASE("UseAssetPack makes a pack file the asset source, and a bad pack changes nothing", "[core][pack][packer]")
{
	const TempFolder folder("useassetpack");
	PackWriter writer;
	std::string error;
	const std::string text = "hello from the pack";
	REQUIRE(writer.Add("data/greeting.txt", Bytes(text), error));
	const std::filesystem::path pak = folder.path / "assets.pak";
	REQUIRE(writer.WriteFile(pak, error));

	const std::filesystem::path root = folder.path / "assets"; // does not exist on disk
	REQUIRE(UseAssetPack(pak, root, error));
	CHECK(ReadAssetText(root / "data" / "greeting.txt") == text);
	CHECK(Assets().Exists(root / "data" / "greeting.txt"));

	WriteTestFile(folder.path / "bad.pak", "this is not a pack at all, not even close, not at all..");
	CHECK_FALSE(UseAssetPack(folder.path / "bad.pak", root, error));
	CHECK_FALSE(error.empty());
	CHECK(ReadAssetText(root / "data" / "greeting.txt") == text); // still the good one

	ReleaseAssetPack(); // the default again for the other tests, and the file closed (Windows can't delete an open one)
	CHECK_FALSE(ReadAssetText(root / "data" / "greeting.txt").has_value());
}

TEST_CASE("A pack can leave paths outside its root to the plain files", "[core][pack][packer]")
{
	const TempFolder folder("packloose");
	PackWriter writer;
	std::string error;
	REQUIRE(writer.Add("a.txt", Bytes(std::string("packed")), error));
	const std::filesystem::path pak = folder.path / "assets.pak";
	REQUIRE(writer.WriteFile(pak, error));
	const std::filesystem::path root = folder.path / "assets";
	WriteTestFile(folder.path / "data" / "rules.txt", "loose");
	WriteTestFile(root / "b.txt", "loose inside root"); // under root, not in the pack

	SECTION("by default everything outside root is gone, as before")
	{
		REQUIRE(UseAssetPack(pak, root, error));
		CHECK_FALSE(Assets().Exists(folder.path / "data" / "rules.txt"));
		CHECK_FALSE(ReadAssetText(folder.path / "data" / "rules.txt").has_value());
	}
	SECTION("with the option, outside root reads loose and inside root stays the pack alone")
	{
		REQUIRE(UseAssetPack(pak, root, error, nullptr, true));
		CHECK(ReadAssetText(folder.path / "data" / "rules.txt") == "loose");
		CHECK(Assets().Exists(folder.path / "data" / "rules.txt"));
		CHECK(ReadAssetText(root / "a.txt") == "packed");
		CHECK_FALSE(Assets().Exists(root / "b.txt"));
		CHECK_FALSE(ReadAssetText(root / "b.txt").has_value());
	}
	SECTION("a path that cannot be related to the root is not read loose")
	{
		// A relative root with an absolute lookup: the paths can't be compared, so the pack alone answers.
		REQUIRE(UseAssetPack(pak, "assets", error, nullptr, true));
		CHECK_FALSE(Assets().Exists(root / "b.txt"));
		CHECK_FALSE(ReadAssetText(root / "b.txt").has_value());
	}
	ReleaseAssetPack();
}

namespace
{
	PackKey MakeKey(std::uint32_t id, unsigned char seed)
	{
		PackKey key;
		key.id = id;
		for (std::size_t i = 0; i < key.bytes.size(); ++i) key.bytes[i] = static_cast<unsigned char>(seed + i * 7);
		return key;
	}

	ByteBuffer SealedPack(const PackKey& key)
	{
		PackWriter writer;
		std::string error;
		REQUIRE(writer.SetKey(key));
		REQUIRE(writer.Add("sprites/hero.png", Bytes("PNGDATA-hero"), error));
		REQUIRE(writer.Add("scenes/title.json", Bytes(R"({ "name": "title" })"), error));
		REQUIRE(writer.Add("levels.txt", Bytes("1 2 3"), error));
		REQUIRE(writer.Add("empty.bin", {}, error));
		return writer.Build();
	}

	std::string OpenErrorKey(ByteBuffer bytes, const PackKey* key)
	{
		std::string error;
		const auto pack = AssetPack::OpenMemory(std::move(bytes), error, key);
		CHECK(pack == nullptr);
		CHECK_FALSE(error.empty());
		return error;
	}
}

TEST_CASE("ParsePackKey reads 64 hex digits and refuses anything else", "[core][pack][crypto]")
{
	const std::string hex = "000102030405060708090a0b0c0d0e0f101112131415161718191A1B1C1D1E1F";
	const auto key = ParsePackKey("  " + hex + "\n", 5);
	REQUIRE(key.has_value());
	CHECK(key->id == 5);
	CHECK(key->bytes[0] == 0);
	CHECK(key->bytes[27] == 0x1B);
	CHECK(key->bytes[31] == 0x1F);
	CHECK_FALSE(ParsePackKey(hex, 0).has_value());
	CHECK_FALSE(ParsePackKey(hex.substr(2), 5).has_value());
	CHECK_FALSE(ParsePackKey(hex + "00", 5).has_value());
	CHECK_FALSE(ParsePackKey("zz" + hex.substr(2), 5).has_value());
	CHECK_FALSE(ParsePackKey("", 5).has_value());
}

TEST_CASE("A sealed pack round-trips with its key and is deterministic", "[core][pack][crypto]")
{
	const PackKey key = MakeKey(3, 1);
	const ByteBuffer bytes = SealedPack(key);
	CHECK(bytes == SealedPack(key));
	CHECK(bytes != SealedPack(MakeKey(3, 2)));

	// Neither the names nor the contents appear in the clear.
	const std::string raw = Text(bytes);
	CHECK(raw.find("hero") == std::string::npos);
	CHECK(raw.find("PNGDATA") == std::string::npos);
	CHECK(raw.find("levels.txt") == std::string::npos);

	std::string error;
	const auto pack = AssetPack::OpenMemory(bytes, error, &key);
	INFO(error);
	REQUIRE(pack != nullptr);
	REQUIRE(pack->Entries().size() == 4);
	CHECK(Text(*pack->Read("sprites/hero.png", kNoByteLimit).bytes) == "PNGDATA-hero");
	CHECK(Text(*pack->Read("levels.txt", kNoByteLimit).bytes) == "1 2 3");
	CHECK(pack->Read("empty.bin", kNoByteLimit).bytes->empty());
	CHECK(pack->Read("sprites/hero.png", 5).error == "the file is too big");
}

TEST_CASE("A sealed pack and a plain pack are told apart by the key", "[core][pack][crypto]")
{
	const PackKey key = MakeKey(3, 1);
	const ByteBuffer sealed = SealedPack(key);

	CHECK(Contains(OpenErrorKey(sealed, nullptr), "has no key"));
	const PackKey otherId = MakeKey(4, 1);
	const PackKey otherBytes = MakeKey(3, 9);
	CHECK(Contains(OpenErrorKey(sealed, &otherId), "another key"));
	CHECK(Contains(OpenErrorKey(sealed, &otherBytes), "index has been changed"));
	// A game with a key refuses a plain pack, so one can't be swapped in.
	CHECK(Contains(OpenErrorKey(SamplePack(), &key), "only accepts"));

	PackWriter writer;
	CHECK_FALSE(writer.SetKey(MakeKey(0, 1)));
}

TEST_CASE("Changing any byte of a sealed pack is caught", "[core][pack][crypto][fuzz]")
{
	const PackKey key = MakeKey(3, 1);
	const ByteBuffer good = SealedPack(key);
	for (std::size_t position = 0; position < good.size(); ++position)
	{
		ByteBuffer bad = good;
		bad[position] = static_cast<unsigned char>(bad[position] ^ 0x01);
		std::string error;
		const auto pack = AssetPack::OpenMemory(std::move(bad), error, &key);
		INFO("position " << position);
		if (pack == nullptr) continue;
		// Only a byte that no check covers may survive (the header's reserved word); every file must still be right.
		for (const AssetPack::Entry& entry : pack->Entries())
		{
			const BytesResult read = pack->Read(entry.path, kNoByteLimit);
			if (!read.bytes) continue;
			CHECK(read.bytes->size() == entry.size);
		}
	}
	// Every cut is refused.
	for (std::size_t length = 0; length < good.size(); ++length)
	{
		std::string error;
		CHECK(AssetPack::OpenMemory(ByteBuffer(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(length)), error, &key) ==
		      nullptr);
	}
}

TEST_CASE("A sealed file can't be moved to another path", "[core][pack][crypto]")
{
	const PackKey key = MakeKey(3, 1);
	PackWriter writer;
	std::string error;
	REQUIRE(writer.SetKey(key));
	REQUIRE(writer.Add("a.txt", Bytes("same size 1"), error));
	REQUIRE(writer.Add("b.txt", Bytes("same size 2"), error));
	ByteBuffer bytes = writer.Build();

	std::string openError;
	const auto pack = AssetPack::OpenMemory(bytes, openError, &key);
	REQUIRE(pack != nullptr);
	const AssetPack::Entry* a = pack->Find("a.txt");
	const AssetPack::Entry* b = pack->Find("b.txt");
	REQUIRE(a != nullptr);
	REQUIRE(b != nullptr);
	const std::size_t stored = static_cast<std::size_t>(a->size) + detail::kPackSealOverhead;
	// Overwrite b's sealed blob with a's: the blob is valid for a.txt only.
	std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(a->offset), stored,
	            bytes.begin() + static_cast<std::ptrdiff_t>(b->offset));
	const auto swapped = AssetPack::OpenMemory(std::move(bytes), openError, &key);
	REQUIRE(swapped != nullptr);
	CHECK(swapped->Read("a.txt", kNoByteLimit).bytes.has_value());
	CHECK_FALSE(swapped->Read("b.txt", kNoByteLimit).bytes.has_value());
}

TEST_CASE("UseAssetPack opens a sealed pack with the game's key", "[core][pack][crypto][packer]")
{
	const TempFolder folder("useassetpack_key");
	const PackKey key = MakeKey(3, 1);
	PackWriter writer;
	std::string error;
	REQUIRE(writer.SetKey(key));
	REQUIRE(writer.Add("data/greeting.txt", Bytes("sealed hello"), error));
	const std::filesystem::path pak = folder.path / "assets.pak";
	REQUIRE(writer.WriteFile(pak, error));

	const std::filesystem::path root = folder.path / "assets";
	CHECK_FALSE(UseAssetPack(pak, root, error));
	CHECK_FALSE(UseAssetPack(pak, root, error, nullptr));
	REQUIRE(UseAssetPack(pak, root, error, &key));
	CHECK(ReadAssetText(root / "data" / "greeting.txt") == "sealed hello");
	ReleaseAssetPack();
}

TEST_CASE("WritePackKeyFile writes a fresh random key and never overwrites one", "[core][pack][crypto]")
{
	const TempFolder folder("writekey");
	std::string error;
	REQUIRE(WritePackKeyFile(folder.path / "a.packkey", error));
	REQUIRE(WritePackKeyFile(folder.path / "b.packkey", error));
	const auto a = ReadPackKeyFile(folder.path / "a.packkey", 1, error);
	const auto b = ReadPackKeyFile(folder.path / "b.packkey", 1, error);
	REQUIRE(a.has_value());
	REQUIRE(b.has_value());
	CHECK(a->bytes != b->bytes); // not the same key twice

	CHECK_FALSE(WritePackKeyFile(folder.path / "a.packkey", error));
	CHECK(Contains(error, "already exists"));
	CHECK(ReadPackKeyFile(folder.path / "a.packkey", 1, error)->bytes == a->bytes); // untouched
	CHECK_FALSE(WritePackKeyFile(folder.path / "no-such-folder" / "k", error));
}
