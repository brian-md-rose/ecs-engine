// The deprecated names that forward to engine::<module>::detail keep compiling and keep giving the same answers for
// one release (CHANGELOG, "Deprecated"). Delete this file together with the forwarders.
#include <cstdio>

#include "audio/mixing.hpp"
#include "core/assetpack.hpp"
#include "graphics/display.hpp"

#if defined(__GNUC__) || defined(__clang__)
	#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#elif defined(_MSC_VER)
	#pragma warning(disable : 4996)
#endif

int main()
{
	bool ok = true;
	ok = ok && engine::audio::ClampVolume(2.0f) == engine::audio::detail::ClampVolume(2.0f);
	ok = ok && engine::audio::ClampVolume(2.0f) == 1.0f;
	ok = ok && engine::audio::FadeGain(0.0f, 1.0f, 5, 10) == engine::audio::detail::FadeGain(0.0f, 1.0f, 5, 10);
	const unsigned char bytes[] = {'a', 'b', 'c'};
	ok = ok && engine::core::Crc32(bytes) == engine::core::detail::Crc32(bytes);
	ok = ok && engine::core::Crc32(bytes) == 0x352441C2U; // the standard CRC-32 of "abc"
	ok = ok && engine::core::IsValidPackPath("a/b.txt") && !engine::core::IsValidPackPath("../a");
	ok = ok && engine::graphics::FrameDelaySeconds(0.0, 0.0, 0) == 0.0;
	std::printf("forwarders %s\n", ok ? "ok" : "BROKEN");
	return ok ? 0 : 1;
}
