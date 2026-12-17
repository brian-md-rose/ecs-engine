#include "audio/mixing.hpp"

#include <algorithm>
#include <cmath>

namespace engine::audio
{
	std::size_t ChooseVoice(std::span<const VoiceState> voices, int priority) noexcept
	{
		std::size_t best = voices.size();
		for (std::size_t i = 0; i < voices.size(); ++i)
		{
			if (!voices[i].usable) continue;
			if (!voices[i].busy) return i;
			const bool lower = best == voices.size() || voices[i].priority < voices[best].priority ||
			                   (voices[i].priority == voices[best].priority && voices[i].serial < voices[best].serial);
			if (lower) best = i;
		}
		if (best == voices.size() || voices[best].priority > priority) return voices.size();
		return best;
	}

	std::size_t LoopCopiesToQueue(std::size_t queuedBytes, std::size_t soundBytes, std::size_t lowWaterBytes,
	                              std::size_t targetBytes) noexcept
	{
		if (soundBytes == 0 || queuedBytes >= lowWaterBytes) return 0;
		const std::size_t missing = targetBytes > queuedBytes ? targetBytes - queuedBytes : 0;
		const std::size_t copies = (missing + soundBytes - 1) / soundBytes;
		return std::clamp<std::size_t>(copies, 1, kMaxLoopCopies);
	}

	float detail::ClampVolume(float volume) noexcept
	{
		if (!(volume > 0.0f)) return 0.0f; // also NaN
		return std::min(volume, 1.0f);
	}

	float VoiceGain(float volume, float busVolume, float masterVolume) noexcept
	{
		return detail::ClampVolume(volume) * detail::ClampVolume(busVolume) * detail::ClampVolume(masterVolume);
	}

	float detail::PitchRatio(float pitchVariance, float random) noexcept
	{
		const float variance = std::clamp(std::isfinite(pitchVariance) ? pitchVariance : 0.0f, 0.0f, 0.9f);
		const float r = std::clamp(std::isfinite(random) ? random : 0.5f, 0.0f, 1.0f);
		return 1.0f + variance * (2.0f * r - 1.0f);
	}

	float StepDuck(float current, bool active, const DuckSettings& settings, float seconds) noexcept
	{
		const float level = detail::ClampVolume(settings.level);
		const float now = std::clamp(std::isfinite(current) ? current : 1.0f, level, 1.0f);
		const float target = active ? level : 1.0f;
		const float time = active ? settings.attackSeconds : settings.releaseSeconds;
		if (!(time > 0.0f)) return target;
		const float step = std::isfinite(seconds) && seconds > 0.0f ? (1.0f - level) * seconds / time : 0.0f;
		return target < now ? std::max(target, now - step) : std::min(target, now + step);
	}

	detail::CrossfadeGains detail::Crossfade(float t) noexcept
	{
		constexpr float kHalfPi = 1.5707963267948966f;
		const float x = std::clamp(std::isfinite(t) ? t : 0.0f, 0.0f, 1.0f);
		return {.out = std::cos(x * kHalfPi), .in = std::sin(x * kHalfPi)};
	}

	float detail::FadeGain(float from, float to, std::uint64_t elapsed, std::uint64_t total) noexcept
	{
		if (total == 0 || elapsed >= total) return to;
		const float t = static_cast<float>(elapsed) / static_cast<float>(total);
		return from + (to - from) * t;
	}

	float EqualPowerFade(float from, float to, std::uint64_t elapsed, std::uint64_t total) noexcept
	{
		if (total == 0 || elapsed >= total) return to;
		const detail::CrossfadeGains g = detail::Crossfade(static_cast<float>(elapsed) / static_cast<float>(total));
		return to >= from ? from + (to - from) * g.in : to + (from - to) * g.out;
	}

	bool CooldownTracker::TryStart(std::uint64_t key, double now, double cooldown)
	{
		std::erase_if(entries, [now](const Entry& e)
		{
			return e.until <= now;
		});
		if (!(cooldown > 0.0)) return true;
		for (const Entry& e : entries)
		{
			if (e.key == key) return false;
		}
		if (entries.size() >= kMax)
		{
			entries.erase(std::min_element(entries.begin(), entries.end(), [](const Entry& a, const Entry& b)
			{
				return a.until < b.until;
			}));
		}
		entries.push_back({key, now + cooldown});
		return true;
	}

	float StepToward(float current, float target, float maxDelta) noexcept
	{
		if (!(maxDelta > 0.0f)) return current;
		return target < current ? std::max(target, current - maxDelta) : std::min(target, current + maxDelta);
	}

	void PlayCounters::Record(std::span<const VoiceState> voices, std::size_t voice) noexcept
	{
		if (voice >= voices.size())
		{
			++dropped;
			return;
		}
		++played;
		if (voices[voice].busy) ++stolen;
	}
} // namespace engine::audio
