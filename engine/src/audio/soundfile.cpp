#include "audio/soundfile.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "core/assetsource.hpp"
#include "vorbis.hpp"

namespace engine::audio
{
	namespace
	{
		// stb_vorbis hands back malloc'd memory.
		struct FreeDeleter
		{
			// NOLINTNEXTLINE(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
			void operator()(short* memory) const noexcept { std::free(memory); }
		};

		SoundResult Failure(const std::filesystem::path& path, const std::string& why)
		{
			SoundResult result;
			result.error = path.string() + ": " + why;
			return result;
		}

		std::string LowerExtension(const std::filesystem::path& path)
		{
			std::string extension = path.extension().string();
			std::ranges::transform(extension, extension.begin(), [](unsigned char c)
			{
				return static_cast<char>(std::tolower(c));
			});
			return extension;
		}

		SoundResult LoadWav(const std::filesystem::path& path, std::span<const unsigned char> bytes)
		{
			SDL_IOStream* stream = SDL_IOFromConstMem(bytes.data(), bytes.size());
			if (stream == nullptr) return Failure(path, std::string("can't read the WAV data: ") + SDL_GetError());
			SDL_AudioSpec spec{};
			Uint8* data = nullptr;
			Uint32 length = 0;
			// Closes the stream whether or not it works.
			if (!SDL_LoadWAV_IO(stream, true, &spec, &data, &length))
			{
				return Failure(path, std::string("not a readable WAV file: ") + SDL_GetError());
			}

			// To float, keeping the file's rate and channels.
			if (length == 0 || length > static_cast<Uint32>(std::numeric_limits<int>::max() / 2))
			{
				SDL_free(data);
				return Failure(path, length == 0 ? "the WAV file has no sound in it" : "the WAV file is too big");
			}
			SDL_AudioSpec wanted = spec;
			wanted.format = SDL_AUDIO_F32;
			Uint8* converted = nullptr;
			int convertedLength = 0;
			const bool ok =
			    SDL_ConvertAudioSamples(&spec, data, static_cast<int>(length), &wanted, &converted, &convertedLength);
			SDL_free(data);
			if (!ok || converted == nullptr)
			{
				return Failure(path, std::string("can't convert the WAV samples: ") + SDL_GetError());
			}

			SoundResult result;
			result.sound.sampleRate = spec.freq;
			result.sound.channels = spec.channels;
			result.sound.samples.resize(static_cast<std::size_t>(convertedLength) / sizeof(float));
			SDL_memcpy(result.sound.samples.data(), converted, result.sound.samples.size() * sizeof(float));
			SDL_free(converted);
			if (result.sound.samples.empty() || result.sound.channels < 1 || result.sound.sampleRate < 1)
			{
				return Failure(path, "the WAV file has no sound in it");
			}
			return result;
		}

		SoundResult LoadOgg(const std::filesystem::path& path, std::span<const unsigned char> bytes)
		{
			// How long it will be, before unpacking it: a small file can hold hours of silence.
			{
				int openError = 0;
				stb_vorbis* probe =
				    stb_vorbis_open_memory(bytes.data(), static_cast<int>(bytes.size()), &openError, nullptr);
				if (probe == nullptr) return Failure(path, "not a readable Ogg Vorbis file");
				const int probeChannels = stb_vorbis_get_info(probe).channels;
				const unsigned int length = stb_vorbis_stream_length_in_samples(probe);
				stb_vorbis_close(probe);
				if (!DecodedSizeAllowed(length, probeChannels))
					return Failure(path, "the Ogg file is too long to load");
			}

			int channels = 0;
			int rate = 0;
			short* rawDecoded = nullptr; // malloc'd by stb_vorbis
			const int frames =
			    stb_vorbis_decode_memory(bytes.data(), static_cast<int>(bytes.size()), &channels, &rate, &rawDecoded);
			const std::unique_ptr<short, FreeDeleter> decoded(rawDecoded);
			if (frames <= 0 || decoded == nullptr || channels < 1 || rate < 1)
			{
				return Failure(path, "not a readable Ogg Vorbis file");
			}

			SoundResult result;
			result.sound.sampleRate = rate;
			result.sound.channels = channels;
			const std::size_t count = static_cast<std::size_t>(frames) * static_cast<std::size_t>(channels);
			result.sound.samples.resize(count);
			for (std::size_t i = 0; i < count; ++i)
			{
				result.sound.samples[i] = static_cast<float>(decoded.get()[i]) / 32768.0f;
			}
			return result;
		}
	} // namespace

	bool DecodedSizeAllowed(std::uint64_t frames, int channels) noexcept
	{
		if (channels < 1) return false;
		const std::uint64_t perFrame = static_cast<std::uint64_t>(channels) * sizeof(float);
		return frames <= kMaxDecodedSoundBytes / perFrame;
	}

	SoundResult LoadSound(const std::filesystem::path& path)
	{
		const std::string extension = LowerExtension(path);
		if (extension != ".wav" && extension != ".ogg")
			return Failure(path, "unsupported sound file type (use .wav or .ogg)");

		core::BytesResult read = core::ReadAssetBytes(path, kMaxSoundFileBytes);
		if (!read.bytes) return Failure(path, read.error);
		return LoadSoundFromMemory(path, *read.bytes);
	}

	SoundResult LoadSoundFromMemory(const std::filesystem::path& name, std::span<const unsigned char> bytes)
	{
		const std::string extension = LowerExtension(name);
		if (extension != ".wav" && extension != ".ogg")
			return Failure(name, "unsupported sound file type (use .wav or .ogg)");
		if (bytes.empty()) return Failure(name, "the file is empty");
		if (bytes.size() > kMaxSoundFileBytes || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
			return Failure(name, "the file is too big");
		return extension == ".wav" ? LoadWav(name, bytes) : LoadOgg(name, bytes);
	}
} // namespace engine::audio
