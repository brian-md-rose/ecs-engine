#include "graphics/camerashake.hpp"

#include <algorithm>
#include <cmath>

namespace engine::graphics
{
	void CameraShake::Add(float amount) noexcept
	{
		if (amount > 0.0f) trauma = std::min(1.0f, trauma + amount);
	}

	void CameraShake::Update(double dt) noexcept
	{
		if (trauma <= 0.0f) return;
		trauma = std::max(0.0f, trauma - options.decayPerSecond * static_cast<float>(dt));
	}

	void CameraShake::Apply(Camera& camera)
	{
		if (trauma <= 0.0f)
		{
			camera.offset = {};
			return;
		}
		const float reach = options.maxOffset * trauma * trauma;
		const float x = (random.Unit() * 2.0f - 1.0f) * reach;
		const float y = (random.Unit() * 2.0f - 1.0f) * reach;
		camera.offset = {std::round(x), std::round(y)};
	}
} // namespace engine::graphics
