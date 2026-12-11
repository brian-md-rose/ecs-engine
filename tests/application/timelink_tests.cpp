#include <catch2/catch_test_macros.hpp>

#include "application/scheduledgame.hpp"
#include "core/timecontrol.hpp"

namespace
{
	using engine::application::ScheduledGame;
	using engine::core::TimeInfo;
	using engine::core::TimeRequest;

	class PlainGame final : public ScheduledGame
	{
	};
} // namespace

TEST_CASE("A scheduled game without time resources gives an empty link", "[timecontrol]")
{
	PlainGame game;
	const auto link = game.Time();
	CHECK(link.request == nullptr);
	CHECK(link.info == nullptr);
}

TEST_CASE("A scheduled game hands out the time resources of its world", "[timecontrol]")
{
	PlainGame game;
	auto& request = game.world.resources.Emplace<TimeRequest>();
	auto& info = game.world.resources.Emplace<TimeInfo>();
	const auto link = game.Time();
	CHECK(link.request == &request);
	CHECK(link.info == &info);
}
