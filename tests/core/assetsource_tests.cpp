#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "core/assetsource.hpp"
#include "core/json.hpp"
#include "memorysource.hpp"

namespace
{
	using namespace engine;
	using core::LooseFolderSource;

	struct TempFolder
	{
		std::filesystem::path path;
		explicit TempFolder(const std::string& name)
		    : path(std::filesystem::temp_directory_path() / ("ecs_engine_assetsource_" + name))
		{
			std::filesystem::remove_all(path);
			std::filesystem::create_directories(path);
		}
		~TempFolder() { std::filesystem::remove_all(path); }
		TempFolder(const TempFolder&) = delete;
		TempFolder& operator=(const TempFolder&) = delete;

		void Write(const std::string& file, const std::string& text) const
		{
			std::ofstream out(path / file, std::ios::binary);
			out << text;
		}
	};
} // namespace

TEST_CASE("A loose folder source reads a file's bytes", "[core][assets]")
{
	const TempFolder folder("read");
	folder.Write("a.bin", std::string("ab\0cd", 5));
	const LooseFolderSource source;

	const core::BytesResult result = source.ReadBytes(folder.path / "a.bin", core::kNoByteLimit);
	REQUIRE(result.bytes.has_value());
	CHECK(result.bytes->size() == 5);
	CHECK((*result.bytes)[2] == 0);
	CHECK((*result.bytes)[4] == 'd');
}

TEST_CASE("A loose folder source refuses a missing, an oversized or an empty-limit read", "[core][assets]")
{
	const TempFolder folder("limits");
	folder.Write("a.txt", "12345");
	folder.Write("empty.txt", "");
	const LooseFolderSource source;

	const core::BytesResult missing = source.ReadBytes(folder.path / "nope.txt", core::kNoByteLimit);
	CHECK_FALSE(missing.bytes.has_value());
	CHECK_FALSE(missing.error.empty());

	const core::BytesResult big = source.ReadBytes(folder.path / "a.txt", 4);
	CHECK_FALSE(big.bytes.has_value());
	CHECK(big.error == "the file is too big");

	CHECK(source.ReadBytes(folder.path / "a.txt", 5).bytes.has_value()); // exactly at the limit is fine

	const core::BytesResult empty = source.ReadBytes(folder.path / "empty.txt", core::kNoByteLimit);
	REQUIRE(empty.bytes.has_value()); // an empty file is not an error here; callers decide
	CHECK(empty.bytes->empty());
}

TEST_CASE("A loose folder source lists the files in a folder, sorted, without sub-folders", "[core][assets]")
{
	const TempFolder folder("list");
	folder.Write("b.json", "{}");
	folder.Write("a.json", "{}");
	folder.Write("c.txt", "");
	std::filesystem::create_directories(folder.path / "sub");
	const LooseFolderSource source;

	std::string error;
	const auto files = source.ListFiles(folder.path, error);
	REQUIRE(files.has_value());
	REQUIRE(files->size() == 3);
	CHECK((*files)[0].filename() == "a.json");
	CHECK((*files)[1].filename() == "b.json");
	CHECK((*files)[2].filename() == "c.txt");

	CHECK_FALSE(source.ListFiles(folder.path / "missing", error).has_value());
	CHECK_FALSE(error.empty());
}

TEST_CASE("A loose folder source's stamp moves when a file is written and is empty for a missing file", "[core][assets]")
{
	const TempFolder folder("stamp");
	folder.Write("a.txt", "one");
	const LooseFolderSource source;

	CHECK(source.Exists(folder.path / "a.txt"));
	CHECK_FALSE(source.Exists(folder.path / "b.txt"));
	CHECK_FALSE(source.Stamp(folder.path / "b.txt").has_value());

	const auto first = source.Stamp(folder.path / "a.txt");
	REQUIRE(first.has_value());
	CHECK(source.Stamp(folder.path / "a.txt") == first); // unchanged file, unchanged stamp

	std::filesystem::last_write_time(folder.path / "a.txt",
	                                 std::filesystem::file_time_type::clock::now() + std::chrono::seconds(5));
	CHECK(source.Stamp(folder.path / "a.txt") != first);
}

TEST_CASE("The loaders use whatever source is set, and the old one comes back", "[core][assets]")
{
	const TempFolder folder("scoped");
	folder.Write("scene.json", R"({ "from": "disk" })");
	const std::filesystem::path file = folder.path / "scene.json";

	test::MemorySource memory;
	memory.Put(file, R"({ "from": "memory" })");
	{
		const core::ScopedAssetSource scope(memory);
		const std::optional<std::string> text = core::ReadAssetText(file);
		REQUIRE(text.has_value());
		CHECK(text->find("memory") != std::string::npos);

		const core::JsonResult json = core::LoadAssetJson(file);
		REQUIRE(json.value.has_value());
		CHECK(json.value->Find("from")->AsString() == "memory");

		// LoadJson is for files that are not assets (settings, saves) and keeps reading the disk.
		const core::JsonResult plain = core::LoadJson(file);
		REQUIRE(plain.value.has_value());
		CHECK(plain.value->Find("from")->AsString() == "disk");
	}
	const core::JsonResult after = core::LoadAssetJson(file);
	REQUIRE(after.value.has_value());
	CHECK(after.value->Find("from")->AsString() == "disk");
}

TEST_CASE("A file the source doesn't have is a read error, not a crash", "[core][assets]")
{
	test::MemorySource memory;
	const core::ScopedAssetSource scope(memory);
	CHECK_FALSE(core::ReadAssetText("nowhere/x.json").has_value());
	const core::JsonResult json = core::LoadAssetJson("nowhere/x.json");
	CHECK_FALSE(json.value.has_value());
	CHECK(json.error.message == "can't read the file");
}
