// engine_pack: packs a folder of game assets into one pack file (core/assetpack.hpp).
//
//   engine_pack <assets folder> <output.pak>
//
// Every file below the folder goes in, under its path relative to the folder. The same folder always gives the same
// bytes. Exit code 0 on success, 1 if the folder can't be packed or the pack can't be written, 2 for a wrong command line.
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

#include "core/assetpack.hpp"

int main(int argc, char** argv)
{
	if (argc != 3)
	{
		std::fputs("usage: engine_pack <assets folder> <output.pak>\n", stderr);
		return 2;
	}
	const std::filesystem::path folder = std::filesystem::path(argv[1]); // argv is in the system code page on Windows, which is what path wants;
	const std::filesystem::path output = std::filesystem::path(argv[2]);

	std::error_code code;
	if (!std::filesystem::is_directory(folder, code))
	{
		std::fprintf(stderr, "engine_pack: %s is not a folder\n", argv[1]);
		return 1;
	}

	engine::core::PackWriter writer;
	std::string error;
	if (!engine::core::AddFolderToPack(writer, folder, error))
	{
		std::fprintf(stderr, "engine_pack: %s\n", error.c_str());
		return 1;
	}
	if (!writer.WriteFile(output, error))
	{
		std::fprintf(stderr, "engine_pack: %s: %s\n", argv[2], error.c_str());
		return 1;
	}
	std::printf("engine_pack: %zu files into %s\n", writer.Count(), argv[2]);
	return 0;
}
