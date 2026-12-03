#include <catch2/catch_test_macros.hpp>

#include <string>

#include "graphics/textmarkup.hpp"
#include "ui/choicemenu.hpp"
#include "ui/dialogue.hpp"

namespace
{
	using engine::input::PadDirection;
	using engine::ui::ChoiceMenu;
	using engine::ui::Dialogue;
	using engine::ui::DialogueOptions;

	[[nodiscard]] engine::graphics::BitmapFont Font()
	{
		engine::graphics::BitmapFont font;
		font.advance = 6;
		font.lineHeight = 8;
		return font;
	}
} // namespace

TEST_CASE("Pagination fills pages with the most lines they hold", "[ui][dialogue]")
{
	// 6 characters wide: "aaaa bbbb cccc dddd eeee" is one word per line, five lines.
	const auto markup = engine::graphics::ParseMarkup("aaaa bbbb cccc dddd eeee");
	const auto pages = engine::ui::PaginateMarkup(Font(), markup, 36, 2);
	REQUIRE(pages.size() == 3);
	CHECK(markup.text.substr(pages[0].begin, pages[0].end - pages[0].begin) == "aaaa bbbb");
	CHECK(markup.text.substr(pages[1].begin, pages[1].end - pages[1].begin) == "cccc dddd");
	CHECK(markup.text.substr(pages[2].begin, pages[2].end - pages[2].begin) == "eeee");
}

TEST_CASE("Pages break at {pg} and at explicit newlines count as lines", "[ui][dialogue]")
{
	const auto markup = engine::graphics::ParseMarkup("one{pg}two\nthree\nfour");
	const auto pages = engine::ui::PaginateMarkup(Font(), markup, 0, 2);
	REQUIRE(pages.size() == 3);
	CHECK(markup.text.substr(pages[0].begin, pages[0].end - pages[0].begin) == "one");
	CHECK(markup.text.substr(pages[1].begin, pages[1].end - pages[1].begin) == "two\nthree");
	CHECK(markup.text.substr(pages[2].begin, pages[2].end - pages[2].begin) == "four");
}

TEST_CASE("Empty text is one empty page", "[ui][dialogue]")
{
	const auto pages = engine::ui::PaginateMarkup(Font(), engine::graphics::ParseMarkup(""), 36, 3);
	REQUIRE(pages.size() == 1);
	CHECK(pages[0].begin == pages[0].end);
}

TEST_CASE("The typewriter reveals at its rate and spaces are free", "[ui][dialogue]")
{
	Dialogue dialogue;
	dialogue.Start(Font(), "ab cd", {.boxWidth = 0, .charsPerSecond = 10.0f});
	CHECK(dialogue.VisibleBytes() == 0);
	dialogue.Update(0.05f);
	CHECK(dialogue.VisibleBytes() == 0);
	dialogue.Update(0.06f); // 0.11 s: one character
	CHECK(dialogue.VisibleBytes() == 1);
	dialogue.Update(0.1f); // the second, and the space comes with it
	CHECK(dialogue.VisibleBytes() == 3);
	dialogue.Update(0.2f);
	CHECK(dialogue.VisibleBytes() == 5);
	CHECK(dialogue.PageRevealed());
}

TEST_CASE("The reveal does not depend on how the time is cut up", "[ui][dialogue]")
{
	Dialogue whole;
	Dialogue slices;
	const DialogueOptions options{.boxWidth = 0, .charsPerSecond = 20.0f};
	whole.Start(Font(), "abcdefghij{p:0.3}klmnop", options);
	slices.Start(Font(), "abcdefghij{p:0.3}klmnop", options);
	whole.Update(0.75f);
	for (int i = 0; i < 75; ++i)
		slices.Update(0.01f);
	CHECK(whole.VisibleBytes() == slices.VisibleBytes());
}

TEST_CASE("A pause holds the reveal", "[ui][dialogue]")
{
	Dialogue dialogue;
	dialogue.Start(Font(), "ab{p:1}cd", {.boxWidth = 0, .charsPerSecond = 10.0f});
	dialogue.Update(0.25f);
	CHECK(dialogue.VisibleBytes() == 2);
	dialogue.Update(0.9f); // inside the pause
	CHECK(dialogue.VisibleBytes() == 2);
	dialogue.Update(0.2f); // out of it, and a character in
	CHECK(dialogue.VisibleBytes() == 3);
}

TEST_CASE("Characters are revealed whole, never a byte of a multi-byte one", "[ui][dialogue][utf8]")
{
	Dialogue dialogue;
	dialogue.Start(Font(), "\xD0\x96\xD0\x96", {.boxWidth = 0, .charsPerSecond = 10.0f});
	dialogue.Update(0.11f);
	CHECK(dialogue.VisibleBytes() == 2);
	dialogue.Update(0.1f);
	CHECK(dialogue.VisibleBytes() == 4);
}

TEST_CASE("Confirm skips the reveal, then turns pages, then finishes", "[ui][dialogue]")
{
	Dialogue dialogue;
	dialogue.Start(Font(), "one{pg}two", {.boxWidth = 0, .charsPerSecond = 10.0f});
	CHECK(dialogue.PageCount() == 2);
	CHECK_FALSE(dialogue.Confirm()); // skips the reveal
	CHECK(dialogue.PageRevealed());
	CHECK(dialogue.PageNumber() == 0);
	CHECK_FALSE(dialogue.Confirm()); // next page
	CHECK(dialogue.PageNumber() == 1);
	CHECK(dialogue.PageText() == "two");
	CHECK(dialogue.VisibleBytes() == 0);
	CHECK(dialogue.OnLastPage());
	CHECK_FALSE(dialogue.Confirm());
	CHECK(dialogue.Confirm()); // done
	CHECK(dialogue.Finished());
	CHECK_FALSE(dialogue.Confirm());
}

TEST_CASE("A speed of zero shows each page at once, and empty text is already finished", "[ui][dialogue]")
{
	Dialogue dialogue;
	dialogue.Start(Font(), "hello", {.boxWidth = 0, .charsPerSecond = 0});
	CHECK(dialogue.PageRevealed());
	CHECK(dialogue.VisibleBytes() == 5);

	dialogue.Start(Font(), "", {});
	CHECK(dialogue.Finished());
}

TEST_CASE("PageSource keeps the page's colours for a Text to draw", "[ui][dialogue]")
{
	Dialogue dialogue;
	dialogue.Start(Font(), "ab {c:FF0000}cd{/c}{pg}x{{y", {.boxWidth = 0, .charsPerSecond = 0});
	CHECK(dialogue.PageSource() == "ab {c:FF0000}cd{/c}");
	dialogue.Confirm();
	CHECK(dialogue.PageText() == "x{y");
	CHECK(dialogue.PageSource() == "x{{y");
}

TEST_CASE("A choice menu moves, wraps and confirms", "[ui][menu]")
{
	ChoiceMenu menu({"Yes", "No", "Maybe"});
	CHECK(menu.Cursor() == 0);
	CHECK(menu.Move(PadDirection::Down));
	CHECK(menu.Cursor() == 1);
	CHECK(menu.Move(PadDirection::Down));
	CHECK(menu.Move(PadDirection::Down)); // wraps
	CHECK(menu.Cursor() == 0);
	CHECK(menu.Move(PadDirection::Up)); // and back
	CHECK(menu.Cursor() == 2);
	CHECK_FALSE(menu.Move(PadDirection::Left));

	CHECK_FALSE(menu.Chosen().has_value());
	CHECK(menu.Confirm());
	CHECK(menu.Chosen() == 2);
	menu.Reset();
	CHECK_FALSE(menu.Chosen().has_value());
	menu.Cancel();
	CHECK(menu.Cancelled());
}

TEST_CASE("Without wrapping a move off the end does nothing", "[ui][menu]")
{
	ChoiceMenu menu({"a", "b"}, 1, false);
	CHECK_FALSE(menu.Move(PadDirection::Up));
	CHECK(menu.Move(PadDirection::Down));
	CHECK_FALSE(menu.Move(PadDirection::Down));
	CHECK(menu.Cursor() == 1);
}

TEST_CASE("A two column menu steers by position", "[ui][menu]")
{
	// a b
	// c d
	// e
	ChoiceMenu menu({"a", "b", "c", "d", "e"}, 2);
	CHECK(menu.Move(PadDirection::Right));
	CHECK(menu.Cursor() == 1);
	CHECK(menu.Move(PadDirection::Down));
	CHECK(menu.Cursor() == 3);
	CHECK(menu.Move(PadDirection::Left));
	CHECK(menu.Cursor() == 2);
	CHECK(menu.Move(PadDirection::Down));
	CHECK(menu.Cursor() == 4);
	CHECK(menu.Move(PadDirection::Down)); // wraps to the top of the column
	CHECK(menu.Cursor() == 0);
	CHECK(menu.Move(PadDirection::Right));
	CHECK(menu.Move(PadDirection::Right)); // wraps along the row
	CHECK(menu.Cursor() == 0);
}

TEST_CASE("A disabled choice is skipped and can't be confirmed", "[ui][menu]")
{
	ChoiceMenu menu({"a", "b", "c"});
	menu.SetEnabled(1, false);
	CHECK(menu.Move(PadDirection::Down));
	CHECK(menu.Cursor() == 2);
	menu.SetCursor(1);
	CHECK(menu.Cursor() == 2);

	menu.SetEnabled(2, false);
	CHECK(menu.Cursor() == 0); // moved off the greyed-out one
	menu.SetEnabled(0, false);
	CHECK_FALSE(menu.Confirm());
	CHECK_FALSE(menu.Move(PadDirection::Down));
}

TEST_CASE("An empty menu does nothing", "[ui][menu]")
{
	ChoiceMenu menu;
	CHECK_FALSE(menu.Move(PadDirection::Down));
	CHECK_FALSE(menu.Confirm());
}

TEST_CASE("A pause before a page break plays at the end of its page", "[ui][dialogue]")
{
	Dialogue dialogue;
	dialogue.Start(Font(), "ab{p:1}{pg}cd", {.boxWidth = 0, .charsPerSecond = 10.0f});
	dialogue.Update(0.25f);
	CHECK(dialogue.VisibleBytes() == 2);
	CHECK_FALSE(dialogue.PageRevealed()); // still holding
	dialogue.Update(0.9f);
	CHECK_FALSE(dialogue.PageRevealed());
	dialogue.Update(0.2f);
	CHECK(dialogue.PageRevealed());
	CHECK_FALSE(dialogue.Confirm());
	CHECK(dialogue.PageText() == "cd");
}

TEST_CASE("Confirm skips a pause at the end of a page", "[ui][dialogue]")
{
	Dialogue dialogue;
	dialogue.Start(Font(), "ab{p:5}{pg}cd", {.boxWidth = 0, .charsPerSecond = 10.0f});
	dialogue.Update(0.25f);
	CHECK_FALSE(dialogue.PageRevealed());
	CHECK_FALSE(dialogue.Confirm());
	CHECK(dialogue.PageRevealed());
}

TEST_CASE("A pause before the first text, a final pause and doubled page breaks all behave", "[ui][dialogue]")
{
	Dialogue first;
	first.Start(Font(), "{p:1}ab", {.boxWidth = 0, .charsPerSecond = 10.0f});
	first.Update(0.9f);
	CHECK(first.VisibleBytes() == 0);
	first.Update(0.3f);
	CHECK(first.VisibleBytes() == 1);

	Dialogue last;
	last.Start(Font(), "ab{p:1}", {.boxWidth = 0, .charsPerSecond = 10.0f});
	last.Update(0.5f);
	CHECK_FALSE(last.PageRevealed());
	last.Update(0.8f);
	CHECK(last.PageRevealed());

	Dialogue doubled;
	doubled.Start(Font(), "a{pg}{pg}b", {.boxWidth = 0, .charsPerSecond = 0});
	CHECK(doubled.PageCount() == 2);
	CHECK_FALSE(doubled.Confirm());
	CHECK(doubled.PageText() == "b");
}
