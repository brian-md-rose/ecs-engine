#include "audio/music.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

#include "audio/mixing.hpp"
#include "audio/soundfile.hpp"
#include "core/assetsource.hpp"
#include "vorbis.hpp"

namespace engine::audio
{
	namespace
	{
		constexpr int kChunkFrames = 2048; // frames decoded at a time on the audio thread

		std::string LowerExtension(const std::filesystem::path& path)
		{
			std::string extension = path.extension().string();
			std::ranges::transform(extension, extension.begin(), [](unsigned char c)
			{
				return static_cast<char>(std::tolower(c));
			});
			return extension;
		}
	} // namespace

	std::unique_ptr<MusicTrack> MusicTrack::Open(std::uint32_t device, const std::filesystem::path& path,
	                                             std::string& error)
	{
		// The format comes from the extension, and anything else is an error that says what is allowed (a .mp3 used to
		// fail with only "not a readable Ogg Vorbis file").
		const std::string extension = LowerExtension(path);
		if (extension != ".ogg" && extension != ".wav")
		{
			error = path.string() + ": unsupported music format " +
			        (extension.empty() ? std::string("(no file extension)") : "\"" + extension + "\"") +
			        " (use .ogg or .wav)";
			return nullptr;
		}

		core::BytesResult read = core::ReadAssetBytes(path, kMaxSoundFileBytes);
		if (!read.bytes || read.bytes->empty() ||
		    read.bytes->size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
		{
			error = path.string() + ": can't read the music file" + (read.bytes ? "" : " (" + read.error + ")");
			return nullptr;
		}

		std::unique_ptr<MusicTrack> track(new MusicTrack());
		if (extension == ".wav")
		{
			// A WAV has nothing to stream from: it is decoded once, here, to float samples that Fill copies from. That
			// takes memory in proportion to the length (about 10 MB a minute for 44.1 kHz stereo), so long tracks are
			// better as Ogg.
			SoundResult decoded = LoadSoundFromMemory(path, *read.bytes);
			if (!decoded.Ok())
			{
				error = decoded.error;
				return nullptr;
			}
			if (decoded.sound.channels < 1 || decoded.sound.samples.empty())
			{
				error = path.string() + ": the music file has no sound in it";
				return nullptr;
			}
			track->channels = decoded.sound.channels;
			track->sampleRate = decoded.sound.sampleRate;
			track->pcm = std::move(decoded.sound.samples);
			track->pcmFrames = track->pcm.size() / static_cast<std::size_t>(track->channels);
		}
		else
		{
			track->file = std::move(*read.bytes);
			int vorbisError = 0;
			track->decoder =
			    stb_vorbis_open_memory(track->file.data(), static_cast<int>(track->file.size()), &vorbisError, nullptr);
			if (track->decoder == nullptr)
			{
				error = path.string() + ": not a readable Ogg Vorbis file";
				return nullptr;
			}
			const stb_vorbis_info info = stb_vorbis_get_info(track->decoder);
			track->channels = info.channels;
			track->sampleRate = static_cast<int>(info.sample_rate);
		}
		if (track->channels < 1 || track->channels > 8 || track->sampleRate < 1)
		{
			error = path.string() + ": the music file has an unsupported format";
			return nullptr; // ~MusicTrack closes the decoder
		}
		track->chunk.resize(static_cast<std::size_t>(kChunkFrames) * static_cast<std::size_t>(track->channels));

		SDL_AudioSpec output{};
		if (!SDL_GetAudioDeviceFormat(device, &output, nullptr))
		{
			error = std::string("no audio device format: ") + SDL_GetError();
			return nullptr;
		}
		const SDL_AudioSpec input{SDL_AUDIO_F32, track->channels, track->sampleRate};
		track->stream = SDL_CreateAudioStream(&input, &output);
		if (track->stream == nullptr)
		{
			error = std::string("SDL_CreateAudioStream failed: ") + SDL_GetError();
			return nullptr;
		}
		// The level starts at 0 and only a fade raises it, so a new track never starts at full volume for a moment.
		if (!SDL_SetAudioStreamGetCallback(track->stream, &MusicTrack::OnStreamNeedsData, track.get()) ||
		    !SDL_BindAudioStream(device, track->stream))
		{
			error = std::string("can't start the music stream: ") + SDL_GetError();
			return nullptr;
		}
		return track;
	}

	MusicTrack::~MusicTrack()
	{
		// The stream first: destroying it waits for the audio thread to leave the callback, which uses the decoder.
		if (stream != nullptr) SDL_DestroyAudioStream(stream);
		if (decoder != nullptr) stb_vorbis_close(decoder);
	}

	void MusicTrack::FadeTo(float target, double seconds)
	{
		const double frames = std::min(std::max(0.0, std::isfinite(seconds) ? seconds : 0.0) * sampleRate,
		                               static_cast<double>(std::numeric_limits<std::uint32_t>::max()));
		const auto level =
		    static_cast<std::uint64_t>(std::lround(static_cast<double>(detail::ClampVolume(target)) * 65535.0));
		++requestSerial;
		request.store((static_cast<std::uint64_t>(requestSerial) << 48) | (level << 32) |
		                  static_cast<std::uint64_t>(frames),
		              std::memory_order_release);
	}

	void MusicTrack::SetVolume(float volume)
	{
		if (stream != nullptr) SDL_SetAudioStreamGain(stream, detail::ClampVolume(volume));
	}

	void MusicTrack::OnStreamNeedsData(void* userdata, SDL_AudioStream*, int additional, int) noexcept
	{
		static_cast<MusicTrack*>(userdata)->Fill(additional);
	}

	// Audio thread: up to `frames` frames from the source into `out`; 0 at the end of it.
	int MusicTrack::Decode(float* out, int frames) noexcept
	{
		if (decoder != nullptr)
			return stb_vorbis_get_samples_float_interleaved(decoder, channels, out, frames * channels);
		const std::size_t left = pcmFrames - pcmPos;
		const auto count = static_cast<int>(std::min<std::size_t>(left, static_cast<std::size_t>(frames)));
		const auto perFrame = static_cast<std::size_t>(channels);
		std::copy_n(pcm.data() + pcmPos * perFrame, static_cast<std::size_t>(count) * perFrame, out);
		pcmPos += static_cast<std::size_t>(count);
		return count;
	}

	// Audio thread: back to the start of the source. False if it can't (or has nothing in it).
	bool MusicTrack::Rewind() noexcept
	{
		if (decoder != nullptr) return stb_vorbis_seek_start(decoder) != 0;
		pcmPos = 0;
		return pcmFrames > 0;
	}

	// Runs on SDL's audio thread. It touches only the audio thread's own members and the atomics.
	void MusicTrack::Fill(int additionalBytes) noexcept
	{
		if (silent.load(std::memory_order_relaxed) || additionalBytes <= 0) return;

		const auto frameBytes = static_cast<int>(sizeof(float)) * channels;
		int framesWanted = additionalBytes / frameBytes;
		while (framesWanted > 0)
		{
			// A new fade request starts from wherever the level is now.
			const std::uint64_t latest = request.load(std::memory_order_acquire);
			const auto serial = static_cast<std::uint16_t>(latest >> 48);
			if (serial != seenSerial)
			{
				seenSerial = serial;
				hasFade = true;
				fadeFrom = gain;
				fadeTo = static_cast<float>((latest >> 32) & 0xffffu) / 65535.0f;
				fadeTotal = latest & 0xffffffffu;
				fadeElapsed = 0;
			}

			// Decode, going back to the start when the file ends, so a loop has no gap.
			const int want = std::min(framesWanted, kChunkFrames);
			int filled = 0;
			int restarts = 0;
			while (filled < want)
			{
				const int got =
				    Decode(chunk.data() + static_cast<std::size_t>(filled) * static_cast<std::size_t>(channels),
				           want - filled);
				if (got > 0)
				{
					filled += got;
					restarts = 0;
					continue;
				}
				if (++restarts > 1 || !Rewind())
				{
					// A file that gives nothing even from its start: stop rather than spin.
					std::fill(chunk.begin() + static_cast<std::ptrdiff_t>(filled) * channels, chunk.end(), 0.0f);
					silent.store(true, std::memory_order_relaxed);
					filled = want;
				}
			}

			for (int f = 0; f < want; ++f)
			{
				gain = EqualPowerFade(fadeFrom, fadeTo, fadeElapsed, fadeTotal);
				if (fadeElapsed < fadeTotal) ++fadeElapsed;
				for (int c = 0; c < channels; ++c)
				{
					chunk[static_cast<std::size_t>(f) * static_cast<std::size_t>(channels) +
					      static_cast<std::size_t>(c)] *= gain;
				}
			}
			SDL_PutAudioStreamData(stream, chunk.data(), want * frameBytes);
			framesWanted -= want;

			if (fadeTo == 0.0f && fadeElapsed >= fadeTotal && gain == 0.0f && hasFade)
			{
				silent.store(true, std::memory_order_relaxed); // faded out: nothing more to play
				return;
			}
			if (silent.load(std::memory_order_relaxed)) return;
		}
	}
} // namespace engine::audio
