#include <catch2/catch_test_macros.hpp>

#include "graphics/screenfade.hpp"

namespace
{
	using engine::graphics::ScreenFade;
	using Phase = ScreenFade::Phase;
} // namespace

TEST_CASE("A new fade shows nothing", "[graphics][screenfade]")
{
	const ScreenFade fade;
	CHECK(fade.IsClear());
	CHECK(fade.Alpha() == 0);
}

TEST_CASE("FadeOut covers the screen over the given time", "[graphics][screenfade]")
{
	ScreenFade fade;
	fade.FadeOut(1.0f);
	CHECK(fade.GetPhase() == Phase::FadingOut);
	fade.Update(0.5);
	CHECK(fade.GetPhase() == Phase::FadingOut);
	CHECK(fade.Opacity() == 0.5f);
	CHECK(fade.Alpha() == 128);
	fade.Update(0.5);
	CHECK(fade.IsCovered());
	CHECK(fade.Alpha() == 255);
}

TEST_CASE("FadeIn uncovers the screen again", "[graphics][screenfade]")
{
	ScreenFade fade;
	fade.Cover();
	REQUIRE(fade.IsCovered());
	fade.FadeIn(0.5f);
	CHECK(fade.GetPhase() == Phase::FadingIn);
	fade.Update(0.25);
	CHECK(fade.Opacity() == 0.5f);
	fade.Update(0.25);
	CHECK(fade.IsClear());
	CHECK(fade.Alpha() == 0);
}

TEST_CASE("A zero-length fade happens at once", "[graphics][screenfade]")
{
	ScreenFade fade;
	fade.FadeOut(0.0f);
	CHECK(fade.IsCovered());
	fade.FadeIn(0.0f);
	CHECK(fade.IsClear());
}

TEST_CASE("Fading the way it already goes changes nothing", "[graphics][screenfade]")
{
	ScreenFade fade;
	fade.FadeIn(1.0f); // already clear
	CHECK(fade.IsClear());
	fade.FadeOut(1.0f);
	fade.Update(0.5);
	fade.FadeOut(10.0f); // does not slow or restart it
	fade.Update(0.5);
	CHECK(fade.IsCovered());
}

TEST_CASE("Reversing a fade starts from where it is", "[graphics][screenfade]")
{
	ScreenFade fade;
	fade.FadeOut(1.0f);
	fade.Update(0.5);
	// the picture goes back from half covered
	fade.FadeIn(1.0f);
	CHECK(fade.GetPhase() == Phase::FadingIn);
	CHECK(fade.Opacity() == 0.5f);
	fade.Update(0.5);
	CHECK(fade.IsClear());
}

TEST_CASE("Updating a settled fade does nothing", "[graphics][screenfade]")
{
	ScreenFade fade;
	fade.Update(10.0);
	CHECK(fade.IsClear());
	fade.Cover();
	fade.Update(10.0);
	CHECK(fade.IsCovered());
}
