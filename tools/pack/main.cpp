// engine_pack: packs a folder of game assets into one pack file (core/assetpack.hpp).
//
//   engine_pack [--key <key file> --key-id <n> | --no-encrypt] <assets folder> <output.pak>
//   engine_pack --make-key <key file>
//
// Every file below the folder goes in, under its path relative to the folder. The same folder (and key) always gives
// the same bytes. The file names and contents are encrypted and tamper-proofed: with the key from --key, or else with
// the engine's built-in key (not a secret, but the pack isn't readable in a text editor). --no-encrypt writes a plain
// pack. The game needs the same key (docs/asset-packs.md). --make-key writes a new random key file (64 hexadecimal digits) and
// refuses to overwrite one. Exit code 0 on success, 1 if the folder can't be packed or a file can't be written, 2 for a
// wrong command line.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#include "core/assetpack.hpp"

namespace
{
	int Usage()
	{
		std::fputs("usage: engine_pack [--key <key file> --key-id <n> | --no-encrypt] <assets folder> <output.pak>\n"
		           "       engine_pack --make-key <key file>\n",
		           stderr);
		return 2;
	}

	int MakeKey(const std::filesystem::path& file)
	{
		std::error_code code;
		if (std::filesystem::exists(file, code))
		{
			std::fprintf(stderr, "engine_pack: %s already exists; not overwriting a key\n", file.string().c_str());
			return 1;
		}
		std::random_device random;
		std::string hex;
		for (int i = 0; i < 32; ++i)
		{
			static constexpr char digits[] = "0123456789abcdef";
			const unsigned byte = random() & 0xFFU;
			hex += digits[byte >> 4];
			hex += digits[byte & 0xFU];
		}
		{
			std::ofstream create(file, std::ios::binary); // made empty first so it can be limited to the owner before the key goes in
		}
		std::filesystem::permissions(file, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
		                             std::filesystem::perm_options::replace, code);
		std::ofstream out(file, std::ios::binary | std::ios::trunc);
		out << hex << '\n';
		out.flush();
		if (!out)
		{
			std::fprintf(stderr, "engine_pack: can't write %s\n", file.string().c_str());
			return 1;
		}
		std::printf("engine_pack: wrote a new key to %s (keep it secret; don't commit it)\n", file.string().c_str());
		return 0;
	}
} // namespace

int main(int argc, char** argv)
{
	std::vector<std::string> positional;
	std::optional<std::filesystem::path> keyFile;
	std::optional<std::filesystem::path> makeKey;
	std::uint32_t keyId = 0;
	bool noEncrypt = false;
	for (int i = 1; i < argc; ++i)
	{
		const std::string arg = argv[i];
		if (arg == "--no-encrypt")
		{
			noEncrypt = true;
			continue;
		}
		if (arg == "--key" || arg == "--key-id" || arg == "--make-key")
		{
			if (i + 1 >= argc) return Usage();
			const std::string value = argv[++i];
			if (arg == "--key") keyFile = std::filesystem::path(value);
			else if (arg == "--make-key") makeKey = std::filesystem::path(value);
			else
			{
				char* end = nullptr;
				const unsigned long long parsed = std::strtoull(value.c_str(), &end, 10);
				if (value.empty() || *end != '\0' || parsed == 0 || parsed >= engine::core::kDefaultPackKeyId || value[0] == '-')
				{
					std::fputs("engine_pack: --key-id must be a whole number from 1 to 4294967294\n", stderr);
					return 2;
				}
				keyId = static_cast<std::uint32_t>(parsed);
			}
		}
		else if (arg.rfind("--", 0) == 0) return Usage();
		else positional.push_back(arg);
	}
	if (makeKey)
	{
		if (!positional.empty() || keyFile || keyId != 0) return Usage();
		return MakeKey(*makeKey);
	}
	if (noEncrypt && keyFile)
	{
		std::fputs("engine_pack: --no-encrypt and --key don't go together\n", stderr);
		return 2;
	}
	if (positional.size() != 2 || keyFile.has_value() != (keyId != 0))
	{
		if (positional.size() == 2) std::fputs("engine_pack: --key and --key-id go together\n", stderr);
		return Usage();
	}
	const std::filesystem::path folder = std::filesystem::path(positional[0]); // argv is in the system code page on Windows, which is what path wants
	const std::filesystem::path output = std::filesystem::path(positional[1]);

	std::error_code code;
	if (!std::filesystem::is_directory(folder, code))
	{
		std::fprintf(stderr, "engine_pack: %s is not a folder\n", positional[0].c_str());
		return 1;
	}

	engine::core::PackWriter writer;
	std::string error;
	if (keyFile)
	{
		const std::optional<engine::core::PackKey> key = engine::core::ReadPackKeyFile(*keyFile, keyId, error);
		if (!key)
		{
			std::fprintf(stderr, "engine_pack: %s\n", error.c_str());
			return 1;
		}
		writer.SetKey(*key);
	}
	else if (!noEncrypt)
	{
		writer.SetKey(engine::core::DefaultPackKey());
	}
	if (!engine::core::AddFolderToPack(writer, folder, error))
	{
		std::fprintf(stderr, "engine_pack: %s\n", error.c_str());
		return 1;
	}
	if (!writer.WriteFile(output, error))
	{
		std::fprintf(stderr, "engine_pack: %s: %s\n", positional[1].c_str(), error.c_str());
		return 1;
	}
	std::printf("engine_pack: %zu files into %s%s\n", writer.Count(), positional[1].c_str(), noEncrypt ? "" : keyFile ? " (encrypted)" : " (encrypted, built-in key)");
	return 0;
}
